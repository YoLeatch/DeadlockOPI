#include "opi/KillSwitchGuard.hpp"
#include "opi/OpiSharedState.hpp"
#include "opi/SamplerBiasClassifier.hpp"
#include "opi/SpirvShaderProfiler.hpp"

#include <vulkan/vk_layer.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
// Exported via opi_vk_layer.def to avoid MSVC C2375 against vulkan_core.h / vk_layer.h declarations.
#define OPI_VK_EXPORT
#else
#define OPI_VK_EXPORT __attribute__((visibility("default")))
#endif

namespace {

constexpr const char* kLayerName = "VK_LAYER_DEADLOCK_OPI";
constexpr const char* kLayerDescription = "DeadlockOPI isolated Tier 3 Vulkan layer (MIT - zero-injection into win64)";
constexpr uint32_t kLayerSpecVersion = VK_MAKE_API_VERSION(0, 1, 3, 275);
constexpr uint32_t kLayerImplVersion = 1;

void* DispatchKey(void* dispatchable_object) {
    return *reinterpret_cast<void**>(dispatchable_object);
}

struct InstanceData {
    VkInstance instance = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr next_gipa = nullptr;
    PFN_vkDestroyInstance destroy_instance = nullptr;
    PFN_vkEnumeratePhysicalDevices enum_phys_devs = nullptr;
    PFN_vkEnumeratePhysicalDeviceGroups enum_phys_dev_groups = nullptr;
    PFN_vkEnumerateDeviceExtensionProperties enum_dev_exts = nullptr;
    PFN_vkGetPhysicalDeviceProperties get_phys_dev_props = nullptr;
};

struct DeviceStats {
    std::atomic<uint64_t> samplers_total{0};
    std::atomic<uint64_t> samplers_biased{0};
    std::atomic<uint64_t> samplers_vetoed{0};
    std::atomic<uint64_t> shaders_inspected{0};
    std::atomic<uint64_t> last_shader_hash{0};
    std::atomic<uint64_t> device_lost_events{0};
    std::atomic<bool> kill_switch_tripped{false};
};

struct DeviceData {
    VkDevice device = VK_NULL_HANDLE;
    VkInstance instance = VK_NULL_HANDLE;
    PFN_vkGetDeviceProcAddr next_gdpa = nullptr;
    PFN_vkDestroyDevice destroy_device = nullptr;
    PFN_vkCreateSampler create_sampler = nullptr;
    PFN_vkDestroySampler destroy_sampler = nullptr;
    PFN_vkCreateShaderModule create_shader_module = nullptr;
    PFN_vkDestroyShaderModule destroy_shader_module = nullptr;
    PFN_vkQueueSubmit queue_submit = nullptr;
    PFN_vkQueueSubmit2 queue_submit2 = nullptr;
    PFN_vkQueuePresentKHR queue_present = nullptr;

    float max_sampler_lod_bias = 0.0f;
    float timestamp_period = 0.0f;
    opi::OpiSharedMemoryRegion shm;
    DeviceStats stats;
    std::mutex shader_mutex;
    std::unordered_map<uint64_t, uint64_t> shader_hashes;
};

std::mutex g_state_mutex;
std::unordered_map<void*, InstanceData*> g_instance_map;
std::unordered_map<void*, InstanceData*> g_physdev_map;
std::unordered_map<void*, DeviceData*> g_device_map;
std::unordered_map<void*, DeviceData*> g_queue_map;

const char* GetEnvNonEmpty(const char* name) {
    const char* val = std::getenv(name);
    return (val && val[0] != '\0') ? val : nullptr;
}

bool EnvFlagTrue(const char* name) {
    const char* val = GetEnvNonEmpty(name);
    if (!val) return false;
    return std::strcmp(val, "1") == 0 || std::strcmp(val, "true") == 0;
}

float GetActiveGovernorBias(DeviceData* dev) {
    if (EnvFlagTrue("OPI_VK_PASSTHROUGH") || dev->stats.kill_switch_tripped.load(std::memory_order_acquire)) {
        return 0.0f;
    }
    if (dev->shm.IsOpen()) {
        opi::OpiSharedStatePayloadV1 payload{};
        if (opi::ReadSeqlock(dev->shm.Get(), &payload)) {
            if (payload.killSwitchTripped != 0u) {
                dev->stats.kill_switch_tripped.store(true, std::memory_order_release);
                return 0.0f;
            }
            if (payload.targetMipLodBias > 0.0f) {
                return payload.targetMipLodBias;
            }
        }
    }
    if (const char* forced = GetEnvNonEmpty("OPI_VK_FORCE_MIP_BIAS")) {
        char* end = nullptr;
        const float val = std::strtof(forced, &end);
        if (end != forced && val > 0.0f) {
            return val;
        }
    }
    return 0.0f;
}

void TripDeviceKillSwitch(DeviceData* dev, opi::RuntimeKillReason reason) {
    dev->stats.kill_switch_tripped.store(true, std::memory_order_release);
    dev->stats.device_lost_events.fetch_add(1, std::memory_order_relaxed);
    if (dev->shm.IsOpen()) {
        opi::KillSwitchGuard::TripRuntimeKillSwitch(dev->shm.Get(), reason, nullptr);
    }
}

void WriteStatsFileIfConfigured(DeviceData* dev) {
    const char* stats_path = GetEnvNonEmpty("OPI_VK_STATS_FILE");
    if (!stats_path) {
        return;
    }
    std::ofstream ofs(stats_path, std::ios::trunc);
    if (!ofs) {
        return;
    }
    const uint64_t last_hash = dev->stats.last_shader_hash.load(std::memory_order_relaxed);
    ofs << "{\n"
        << "  \"layer\": \"" << kLayerName << "\",\n"
        << "  \"samplers_total\": " << dev->stats.samplers_total.load(std::memory_order_relaxed) << ",\n"
        << "  \"samplers_biased\": " << dev->stats.samplers_biased.load(std::memory_order_relaxed) << ",\n"
        << "  \"samplers_vetoed\": " << dev->stats.samplers_vetoed.load(std::memory_order_relaxed) << ",\n"
        << "  \"shaders_inspected\": " << dev->stats.shaders_inspected.load(std::memory_order_relaxed) << ",\n"
        << "  \"last_shader_hash\": \"" << opi::SpirvShaderProfiler::FormatHashHex(last_hash) << "\",\n"
        << "  \"device_lost_events\": " << dev->stats.device_lost_events.load(std::memory_order_relaxed) << ",\n"
        << "  \"kill_switch_tripped\": " << (dev->stats.kill_switch_tripped.load(std::memory_order_acquire) ? "true" : "false") << ",\n"
        << "  \"max_sampler_lod_bias\": " << std::fixed << std::setprecision(3) << dev->max_sampler_lod_bias << ",\n"
        << "  \"timestamp_period\": " << std::fixed << std::setprecision(3) << dev->timestamp_period << "\n"
        << "}\n";
}

VkLayerInstanceCreateInfo* FindInstanceChainInfo(const VkInstanceCreateInfo* pCreateInfo) {
    auto* info = const_cast<VkLayerInstanceCreateInfo*>(
        reinterpret_cast<const VkLayerInstanceCreateInfo*>(pCreateInfo->pNext));
    while (info && (info->sType != VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO || info->function != VK_LAYER_LINK_INFO)) {
        info = const_cast<VkLayerInstanceCreateInfo*>(
            reinterpret_cast<const VkLayerInstanceCreateInfo*>(info->pNext));
    }
    return info;
}

VkLayerDeviceCreateInfo* FindDeviceChainInfo(const VkDeviceCreateInfo* pCreateInfo) {
    auto* info = const_cast<VkLayerDeviceCreateInfo*>(
        reinterpret_cast<const VkLayerDeviceCreateInfo*>(pCreateInfo->pNext));
    while (info && (info->sType != VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO || info->function != VK_LAYER_LINK_INFO)) {
        info = const_cast<VkLayerDeviceCreateInfo*>(
            reinterpret_cast<const VkLayerDeviceCreateInfo*>(info->pNext));
    }
    return info;
}

InstanceData* LookupInstance(VkInstance instance) {
    if (!instance) return nullptr;
    std::lock_guard<std::mutex> lock(g_state_mutex);
    const auto it = g_instance_map.find(DispatchKey(instance));
    return it != g_instance_map.end() ? it->second : nullptr;
}

InstanceData* LookupPhysicalDeviceInstance(VkPhysicalDevice phys) {
    if (!phys) return nullptr;
    std::lock_guard<std::mutex> lock(g_state_mutex);
    void* key = DispatchKey(phys);
    if (const auto it = g_physdev_map.find(key); it != g_physdev_map.end()) {
        return it->second;
    }
    if (const auto it = g_instance_map.find(key); it != g_instance_map.end()) {
        return it->second;
    }
    return nullptr;
}

DeviceData* LookupDevice(VkDevice device) {
    if (!device) return nullptr;
    std::lock_guard<std::mutex> lock(g_state_mutex);
    const auto it = g_device_map.find(DispatchKey(device));
    return it != g_device_map.end() ? it->second : nullptr;
}

DeviceData* LookupQueueDevice(VkQueue queue) {
    if (!queue) return nullptr;
    std::lock_guard<std::mutex> lock(g_state_mutex);
    void* key = DispatchKey(queue);
    if (const auto it = g_queue_map.find(key); it != g_queue_map.end()) {
        return it->second;
    }
    if (const auto it = g_device_map.find(key); it != g_device_map.end()) {
        return it->second;
    }
    return nullptr;
}

VkResult VKAPI_CALL OpiCreateInstance(
    const VkInstanceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkInstance* pInstance) {
    VkLayerInstanceCreateInfo* chain_info = FindInstanceChainInfo(pCreateInfo);
    if (!chain_info || !chain_info->u.pLayerInfo) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    PFN_vkGetInstanceProcAddr next_gipa = chain_info->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    chain_info->u.pLayerInfo = chain_info->u.pLayerInfo->pNext;

    auto fpCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(next_gipa(VK_NULL_HANDLE, "vkCreateInstance"));
    if (!fpCreateInstance) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    const VkResult res = fpCreateInstance(pCreateInfo, pAllocator, pInstance);
    if (res != VK_SUCCESS || !pInstance || !*pInstance) {
        return res;
    }

    auto* data = new InstanceData();
    data->instance = *pInstance;
    data->next_gipa = next_gipa;
    data->destroy_instance = reinterpret_cast<PFN_vkDestroyInstance>(next_gipa(*pInstance, "vkDestroyInstance"));
    data->enum_phys_devs = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(next_gipa(*pInstance, "vkEnumeratePhysicalDevices"));
    data->enum_phys_dev_groups = reinterpret_cast<PFN_vkEnumeratePhysicalDeviceGroups>(next_gipa(*pInstance, "vkEnumeratePhysicalDeviceGroups"));
    data->enum_dev_exts = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(next_gipa(*pInstance, "vkEnumerateDeviceExtensionProperties"));
    data->get_phys_dev_props = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(next_gipa(*pInstance, "vkGetPhysicalDeviceProperties"));

    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_instance_map[DispatchKey(*pInstance)] = data;
    return res;
}

void VKAPI_CALL OpiDestroyInstance(
    VkInstance instance,
    const VkAllocationCallbacks* pAllocator) {
    InstanceData* data = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        const void* key = instance ? DispatchKey(instance) : nullptr;
        if (const auto it = g_instance_map.find(const_cast<void*>(key)); it != g_instance_map.end()) {
            data = it->second;
            g_instance_map.erase(it);
            for (auto pit = g_physdev_map.begin(); pit != g_physdev_map.end(); ) {
                if (pit->second == data) {
                    pit = g_physdev_map.erase(pit);
                } else {
                    ++pit;
                }
            }
        }
    }
    if (data && data->destroy_instance) {
        data->destroy_instance(instance, pAllocator);
    }
    delete data;
}

VkResult VKAPI_CALL OpiEnumeratePhysicalDevices(
    VkInstance instance,
    uint32_t* pPhysicalDeviceCount,
    VkPhysicalDevice* pPhysicalDevices) {
    InstanceData* data = LookupInstance(instance);
    if (!data || !data->enum_phys_devs) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    const VkResult res = data->enum_phys_devs(instance, pPhysicalDeviceCount, pPhysicalDevices);
    if ((res == VK_SUCCESS || res == VK_INCOMPLETE) && pPhysicalDevices && pPhysicalDeviceCount) {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        for (uint32_t i = 0; i < *pPhysicalDeviceCount; ++i) {
            if (pPhysicalDevices[i]) {
                g_physdev_map[DispatchKey(pPhysicalDevices[i])] = data;
            }
        }
    }
    return res;
}

VkResult VKAPI_CALL OpiEnumeratePhysicalDeviceGroups(
    VkInstance instance,
    uint32_t* pPhysicalDeviceGroupCount,
    VkPhysicalDeviceGroupProperties* pPhysicalDeviceGroupProperties) {
    InstanceData* data = LookupInstance(instance);
    if (!data || !data->enum_phys_dev_groups) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    const VkResult res = data->enum_phys_dev_groups(instance, pPhysicalDeviceGroupCount, pPhysicalDeviceGroupProperties);
    if ((res == VK_SUCCESS || res == VK_INCOMPLETE) && pPhysicalDeviceGroupProperties && pPhysicalDeviceGroupCount) {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        for (uint32_t g = 0; g < *pPhysicalDeviceGroupCount; ++g) {
            const auto& grp = pPhysicalDeviceGroupProperties[g];
            for (uint32_t i = 0; i < grp.physicalDeviceCount; ++i) {
                if (grp.physicalDevices[i]) {
                    g_physdev_map[DispatchKey(grp.physicalDevices[i])] = data;
                }
            }
        }
    }
    return res;
}

VkResult VKAPI_CALL OpiEnumerateDeviceExtensionProperties(
    VkPhysicalDevice physicalDevice,
    const char* pLayerName,
    uint32_t* pPropertyCount,
    VkExtensionProperties* pProperties) {
    if (pLayerName && std::strcmp(pLayerName, kLayerName) == 0) {
        if (pPropertyCount) {
            *pPropertyCount = 0;
        }
        return VK_SUCCESS;
    }
    (void)pProperties;
    InstanceData* data = LookupPhysicalDeviceInstance(physicalDevice);
    if (!data || !data->enum_dev_exts) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    return data->enum_dev_exts(physicalDevice, pLayerName, pPropertyCount, pProperties);
}

VkResult VKAPI_CALL OpiCreateDevice(
    VkPhysicalDevice physicalDevice,
    const VkDeviceCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkDevice* pDevice) {
    VkLayerDeviceCreateInfo* chain_info = FindDeviceChainInfo(pCreateInfo);
    if (!chain_info || !chain_info->u.pLayerInfo) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    PFN_vkGetInstanceProcAddr next_gipa = chain_info->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr next_gdpa = chain_info->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    chain_info->u.pLayerInfo = chain_info->u.pLayerInfo->pNext;

    InstanceData* inst_data = LookupPhysicalDeviceInstance(physicalDevice);
    const VkInstance inst = inst_data ? inst_data->instance : VK_NULL_HANDLE;
    auto fpCreateDevice = reinterpret_cast<PFN_vkCreateDevice>(next_gipa(inst, "vkCreateDevice"));
    if (!fpCreateDevice) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    const VkResult res = fpCreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);
    if (res != VK_SUCCESS || !pDevice || !*pDevice) {
        return res;
    }

    auto* dev = new DeviceData();
    dev->device = *pDevice;
    dev->instance = inst;
    dev->next_gdpa = next_gdpa;
    dev->destroy_device = reinterpret_cast<PFN_vkDestroyDevice>(next_gdpa(*pDevice, "vkDestroyDevice"));
    dev->create_sampler = reinterpret_cast<PFN_vkCreateSampler>(next_gdpa(*pDevice, "vkCreateSampler"));
    dev->destroy_sampler = reinterpret_cast<PFN_vkDestroySampler>(next_gdpa(*pDevice, "vkDestroySampler"));
    dev->create_shader_module = reinterpret_cast<PFN_vkCreateShaderModule>(next_gdpa(*pDevice, "vkCreateShaderModule"));
    dev->destroy_shader_module = reinterpret_cast<PFN_vkDestroyShaderModule>(next_gdpa(*pDevice, "vkDestroyShaderModule"));
    dev->queue_submit = reinterpret_cast<PFN_vkQueueSubmit>(next_gdpa(*pDevice, "vkQueueSubmit"));
    dev->queue_submit2 = reinterpret_cast<PFN_vkQueueSubmit2>(next_gdpa(*pDevice, "vkQueueSubmit2"));
    dev->queue_present = reinterpret_cast<PFN_vkQueuePresentKHR>(next_gdpa(*pDevice, "vkQueuePresentKHR"));

    if (inst_data && inst_data->get_phys_dev_props) {
        VkPhysicalDeviceProperties props{};
        inst_data->get_phys_dev_props(physicalDevice, &props);
        dev->max_sampler_lod_bias = props.limits.maxSamplerLodBias;
        dev->timestamp_period = props.limits.timestampPeriod;
    }

    if (const char* shm_file = GetEnvNonEmpty("OPI_VK_SHM_FILE")) {
        (void)dev->shm.OpenFileBacked(shm_file, false, nullptr);
    }

    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_device_map[DispatchKey(*pDevice)] = dev;
    return res;
}

void VKAPI_CALL OpiDestroyDevice(
    VkDevice device,
    const VkAllocationCallbacks* pAllocator) {
    DeviceData* dev = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        const void* key = device ? DispatchKey(device) : nullptr;
        if (const auto it = g_device_map.find(const_cast<void*>(key)); it != g_device_map.end()) {
            dev = it->second;
            g_device_map.erase(it);
            for (auto qit = g_queue_map.begin(); qit != g_queue_map.end(); ) {
                if (qit->second == dev) {
                    qit = g_queue_map.erase(qit);
                } else {
                    ++qit;
                }
            }
        }
    }
    if (dev) {
        WriteStatsFileIfConfigured(dev);
        if (dev->destroy_device) {
            dev->destroy_device(device, pAllocator);
        }
        dev->shm.Close();
        delete dev;
    }
}

VkResult VKAPI_CALL OpiCreateSampler(
    VkDevice device,
    const VkSamplerCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkSampler* pSampler) {
    DeviceData* dev = LookupDevice(device);
    if (!dev || !dev->create_sampler) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    dev->stats.samplers_total.fetch_add(1, std::memory_order_relaxed);
    if (!pCreateInfo || EnvFlagTrue("OPI_VK_PASSTHROUGH") ||
        dev->stats.kill_switch_tripped.load(std::memory_order_acquire)) {
        return dev->create_sampler(device, pCreateInfo, pAllocator, pSampler);
    }

    opi::SamplerDescriptor desc;
    desc.compare_enable = (pCreateInfo->compareEnable == VK_TRUE);
    desc.unnormalized_coordinates = (pCreateInfo->unnormalizedCoordinates == VK_TRUE);
    desc.min_filter_nearest = (pCreateInfo->minFilter == VK_FILTER_NEAREST);
    desc.mag_filter_nearest = (pCreateInfo->magFilter == VK_FILTER_NEAREST);
    desc.mipmap_mode_linear = (pCreateInfo->mipmapMode == VK_SAMPLER_MIPMAP_MODE_LINEAR);
    desc.anisotropy_enable = (pCreateInfo->anisotropyEnable == VK_TRUE);
    desc.max_anisotropy = pCreateInfo->maxAnisotropy;
    desc.address_u_repeat = (pCreateInfo->addressModeU == VK_SAMPLER_ADDRESS_MODE_REPEAT);
    desc.address_v_repeat = (pCreateInfo->addressModeV == VK_SAMPLER_ADDRESS_MODE_REPEAT);
    desc.min_lod = pCreateInfo->minLod;
    desc.max_lod = pCreateInfo->maxLod;
    desc.orig_mip_lod_bias = pCreateInfo->mipLodBias;

    const auto cls = opi::SamplerBiasClassifier::Classify(desc);
    if (cls.vetoed || !cls.eligible_3d) {
        if (cls.vetoed) {
            dev->stats.samplers_vetoed.fetch_add(1, std::memory_order_relaxed);
        }
        return dev->create_sampler(device, pCreateInfo, pAllocator, pSampler);
    }

    const float gov_bias = GetActiveGovernorBias(dev);
    if (gov_bias <= 0.0f) {
        return dev->create_sampler(device, pCreateInfo, pAllocator, pSampler);
    }

    VkSamplerCreateInfo modified = *pCreateInfo;
    modified.mipLodBias = opi::SamplerBiasClassifier::ComputeEffectiveMipLodBias(
        pCreateInfo->mipLodBias, gov_bias, dev->max_sampler_lod_bias, 0, 0);
    if (modified.mipLodBias != pCreateInfo->mipLodBias) {
        dev->stats.samplers_biased.fetch_add(1, std::memory_order_relaxed);
    }
    return dev->create_sampler(device, &modified, pAllocator, pSampler);
}

void VKAPI_CALL OpiDestroySampler(
    VkDevice device,
    VkSampler sampler,
    const VkAllocationCallbacks* pAllocator) {
    DeviceData* dev = LookupDevice(device);
    if (dev && dev->destroy_sampler) {
        dev->destroy_sampler(device, sampler, pAllocator);
    }
}

VkResult VKAPI_CALL OpiCreateShaderModule(
    VkDevice device,
    const VkShaderModuleCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkShaderModule* pShaderModule) {
    DeviceData* dev = LookupDevice(device);
    if (!dev || !dev->create_shader_module) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    const VkResult res = dev->create_shader_module(device, pCreateInfo, pAllocator, pShaderModule);
    if (res == VK_SUCCESS && pCreateInfo && pCreateInfo->pCode && pCreateInfo->codeSize >= 20 && pShaderModule) {
        const auto insp = opi::SpirvShaderProfiler::InspectSpirv(
            pCreateInfo->pCode, pCreateInfo->codeSize / sizeof(uint32_t));
        if (insp.valid) {
            dev->stats.shaders_inspected.fetch_add(1, std::memory_order_relaxed);
            dev->stats.last_shader_hash.store(insp.hash_xxh3_64, std::memory_order_relaxed);
            std::lock_guard<std::mutex> lock(dev->shader_mutex);
            dev->shader_hashes[reinterpret_cast<uint64_t>(*pShaderModule)] = insp.hash_xxh3_64;
        }
    }
    return res;
}

void VKAPI_CALL OpiDestroyShaderModule(
    VkDevice device,
    VkShaderModule shaderModule,
    const VkAllocationCallbacks* pAllocator) {
    DeviceData* dev = LookupDevice(device);
    if (dev) {
        {
            std::lock_guard<std::mutex> lock(dev->shader_mutex);
            dev->shader_hashes.erase(reinterpret_cast<uint64_t>(shaderModule));
        }
        if (dev->destroy_shader_module) {
            dev->destroy_shader_module(device, shaderModule, pAllocator);
        }
    }
}

VkResult VKAPI_CALL OpiQueueSubmit(
    VkQueue queue,
    uint32_t submitCount,
    const VkSubmitInfo* pSubmits,
    VkFence fence) {
    DeviceData* dev = LookupQueueDevice(queue);
    if (!dev || !dev->queue_submit) {
        return VK_ERROR_DEVICE_LOST;
    }
    const VkResult res = dev->queue_submit(queue, submitCount, pSubmits, fence);
    if (res == VK_ERROR_DEVICE_LOST) {
        TripDeviceKillSwitch(dev, opi::RuntimeKillReason::DeviceLost);
    }
    return res;
}

VkResult VKAPI_CALL OpiQueueSubmit2(
    VkQueue queue,
    uint32_t submitCount,
    const VkSubmitInfo2* pSubmits,
    VkFence fence) {
    DeviceData* dev = LookupQueueDevice(queue);
    if (!dev || !dev->queue_submit2) {
        return VK_ERROR_DEVICE_LOST;
    }
    const VkResult res = dev->queue_submit2(queue, submitCount, pSubmits, fence);
    if (res == VK_ERROR_DEVICE_LOST) {
        TripDeviceKillSwitch(dev, opi::RuntimeKillReason::DeviceLost);
    }
    return res;
}

VkResult VKAPI_CALL OpiQueuePresentKHR(
    VkQueue queue,
    const VkPresentInfoKHR* pPresentInfo) {
    DeviceData* dev = LookupQueueDevice(queue);
    if (!dev || !dev->queue_present) {
        return VK_ERROR_DEVICE_LOST;
    }
    const VkResult res = dev->queue_present(queue, pPresentInfo);
    if (res == VK_ERROR_DEVICE_LOST) {
        TripDeviceKillSwitch(dev, opi::RuntimeKillReason::DeviceLost);
    }
    return res;
}

VkLayerProperties MakeLayerProperties() {
    VkLayerProperties props{};
    std::strncpy(props.layerName, kLayerName, VK_MAX_EXTENSION_NAME_SIZE - 1);
    props.specVersion = kLayerSpecVersion;
    props.implementationVersion = kLayerImplVersion;
    std::strncpy(props.description, kLayerDescription, VK_MAX_DESCRIPTION_SIZE - 1);
    return props;
}

} // namespace

PFN_vkVoidFunction VKAPI_CALL OpiGetDeviceProcAddr(VkDevice device, const char* pName);
PFN_vkVoidFunction VKAPI_CALL OpiGetInstanceProcAddr(VkInstance instance, const char* pName);

VkResult VKAPI_CALL OpiEnumInstanceLayerProperties(uint32_t* pPropertyCount, VkLayerProperties* pProperties) {
    if (!pPropertyCount) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (!pProperties) {
        *pPropertyCount = 1;
        return VK_SUCCESS;
    }
    if (*pPropertyCount < 1) {
        *pPropertyCount = 0;
        return VK_INCOMPLETE;
    }
    *pPropertyCount = 1;
    pProperties[0] = MakeLayerProperties();
    return VK_SUCCESS;
}

VkResult VKAPI_CALL OpiEnumInstanceExtensionProperties(const char* pLayerName, uint32_t* pPropertyCount, VkExtensionProperties* pProperties) {
    (void)pProperties;
    if (pLayerName && std::strcmp(pLayerName, kLayerName) == 0) {
        if (pPropertyCount) {
            *pPropertyCount = 0;
        }
        return VK_SUCCESS;
    }
    return VK_ERROR_LAYER_NOT_PRESENT;
}

VkResult VKAPI_CALL OpiEnumDeviceLayerProperties(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkLayerProperties* pProperties) {
    (void)physicalDevice;
    return OpiEnumInstanceLayerProperties(pPropertyCount, pProperties);
}

PFN_vkVoidFunction VKAPI_CALL OpiGetDeviceProcAddr(VkDevice device, const char* pName) {
    if (!pName) return nullptr;
    if (std::strcmp(pName, "vkGetDeviceProcAddr") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiGetDeviceProcAddr);
    if (std::strcmp(pName, "vkDestroyDevice") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiDestroyDevice);
    if (std::strcmp(pName, "vkCreateSampler") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiCreateSampler);
    if (std::strcmp(pName, "vkDestroySampler") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiDestroySampler);
    if (std::strcmp(pName, "vkCreateShaderModule") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiCreateShaderModule);
    if (std::strcmp(pName, "vkDestroyShaderModule") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiDestroyShaderModule);
    if (std::strcmp(pName, "vkQueueSubmit") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiQueueSubmit);
    if (std::strcmp(pName, "vkQueueSubmit2") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiQueueSubmit2);
    if (std::strcmp(pName, "vkQueuePresentKHR") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiQueuePresentKHR);

    DeviceData* dev = LookupDevice(device);
    if (dev && dev->next_gdpa) {
        return dev->next_gdpa(device, pName);
    }
    return nullptr;
}

PFN_vkVoidFunction VKAPI_CALL OpiGetInstanceProcAddr(VkInstance instance, const char* pName) {
    if (!pName) return nullptr;
    if (std::strcmp(pName, "vkGetInstanceProcAddr") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiGetInstanceProcAddr);
    if (std::strcmp(pName, "vkGetDeviceProcAddr") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiGetDeviceProcAddr);
    if (std::strcmp(pName, "vkCreateInstance") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiCreateInstance);
    if (std::strcmp(pName, "vkDestroyInstance") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiDestroyInstance);
    if (std::strcmp(pName, "vkEnumerateInstanceLayerProperties") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiEnumInstanceLayerProperties);
    if (std::strcmp(pName, "vkEnumerateInstanceExtensionProperties") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiEnumInstanceExtensionProperties);
    if (std::strcmp(pName, "vkEnumerateDeviceLayerProperties") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiEnumDeviceLayerProperties);
    if (std::strcmp(pName, "vkEnumerateDeviceExtensionProperties") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiEnumerateDeviceExtensionProperties);
    if (std::strcmp(pName, "vkEnumeratePhysicalDevices") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiEnumeratePhysicalDevices);
    if (std::strcmp(pName, "vkEnumeratePhysicalDeviceGroups") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiEnumeratePhysicalDeviceGroups);
    if (std::strcmp(pName, "vkCreateDevice") == 0) return reinterpret_cast<PFN_vkVoidFunction>(OpiCreateDevice);

    InstanceData* inst = LookupInstance(instance);
    if (inst && inst->next_gipa) {
        return inst->next_gipa(instance, pName);
    }
    return nullptr;
}

extern "C" {

OPI_VK_EXPORT VkResult VKAPI_CALL vkEnumerateInstanceLayerProperties(
    uint32_t* pPropertyCount,
    VkLayerProperties* pProperties) {
    return OpiEnumInstanceLayerProperties(pPropertyCount, pProperties);
}

OPI_VK_EXPORT VkResult VKAPI_CALL vkEnumerateInstanceExtensionProperties(
    const char* pLayerName,
    uint32_t* pPropertyCount,
    VkExtensionProperties* pProperties) {
    return OpiEnumInstanceExtensionProperties(pLayerName, pPropertyCount, pProperties);
}

OPI_VK_EXPORT VkResult VKAPI_CALL vkEnumerateDeviceLayerProperties(
    VkPhysicalDevice physicalDevice,
    uint32_t* pPropertyCount,
    VkLayerProperties* pProperties) {
    return OpiEnumDeviceLayerProperties(physicalDevice, pPropertyCount, pProperties);
}

OPI_VK_EXPORT VkResult VKAPI_CALL vkEnumerateDeviceExtensionProperties(
    VkPhysicalDevice physicalDevice,
    const char* pLayerName,
    uint32_t* pPropertyCount,
    VkExtensionProperties* pProperties) {
    return OpiEnumerateDeviceExtensionProperties(physicalDevice, pLayerName, pPropertyCount, pProperties);
}

OPI_VK_EXPORT PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(
    VkDevice device,
    const char* pName) {
    return OpiGetDeviceProcAddr(device, pName);
}

OPI_VK_EXPORT PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(
    VkInstance instance,
    const char* pName) {
    return OpiGetInstanceProcAddr(instance, pName);
}

OPI_VK_EXPORT VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(
    VkNegotiateLayerInterface* pVersionStruct) {
    if (!pVersionStruct || pVersionStruct->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (pVersionStruct->loaderLayerInterfaceVersion >= 2) {
        pVersionStruct->pfnGetInstanceProcAddr = OpiGetInstanceProcAddr;
        pVersionStruct->pfnGetDeviceProcAddr = OpiGetDeviceProcAddr;
        pVersionStruct->pfnGetPhysicalDeviceProcAddr = nullptr;
        pVersionStruct->loaderLayerInterfaceVersion = CURRENT_LOADER_LAYER_INTERFACE_VERSION;
    }
    return VK_SUCCESS;
}

} // extern "C"

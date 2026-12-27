#include "opi/OpiSharedState.hpp"
#include "opi/SpirvShaderProfiler.hpp"

#include <vulkan/vulkan.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::atomic<int> g_validation_errors{0};

VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT /*type*/,
    const VkDebugUtilsMessengerCallbackDataEXT* data,
    void* /*user*/) {
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        g_validation_errors.fetch_add(1, std::memory_order_relaxed);
        std::cerr << "[VVL ERROR] " << (data && data->pMessage ? data->pMessage : "(null)") << "\n";
    }
    return VK_FALSE;
}

void Expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

std::vector<uint32_t> MakeMinimalFragmentSpirv() {
    return {
        0x07230203u, 0x00010000u, 0u, 5u, 0u,
        (2u << 16u) | 17u, 1u,                              // OpCapability Shader
        (3u << 16u) | 14u, 0u, 1u,                          // OpMemoryModel Logical GLSL450
        (5u << 16u) | 15u, 4u, 1u, 0x6E69616Du, 0u,         // OpEntryPoint Fragment %1 "main"
        (3u << 16u) | 16u, 1u, 7u,                          // OpExecutionMode %1 OriginUpperLeft
        (2u << 16u) | 19u, 2u,                              // %2 = OpTypeVoid
        (3u << 16u) | 33u, 3u, 2u,                          // %3 = OpTypeFunction %2
        (5u << 16u) | 54u, 2u, 1u, 0u, 3u,                  // %1 = OpFunction %2 None %3
        (2u << 16u) | 248u, 4u,                             // %4 = OpLabel
        (1u << 16u) | 253u,                                 // OpReturn
        (1u << 16u) | 56u                                   // OpFunctionEnd
    };
}

} // namespace

int main() {
    const std::string stats_path = (std::filesystem::temp_directory_path() / "opi_vk_lavapipe_stats.json").string();
    const std::string shm_path = (std::filesystem::temp_directory_path() / "opi_vk_lavapipe.shm").string();
    std::filesystem::remove(stats_path);
    std::filesystem::remove(shm_path);

    opi::OpiSharedMemoryRegion shm;
    std::string err;
    Expect(shm.OpenFileBacked(shm_path, true, &err), err.c_str());
    opi::OpiSharedStatePayloadV1 payload{};
    payload.governorLevel = 2;
    payload.targetMipLodBias = 1.0f;
    opi::WriteSeqlock(shm.Get(), payload);

    setenv("VK_ADD_LAYER_PATH", OPI_VK_LAYER_DIR, 1);
    setenv("OPI_VK_SHM_FILE", shm_path.c_str(), 1);
    setenv("OPI_VK_STATS_FILE", stats_path.c_str(), 1);

    uint32_t layer_count = 0;
    Expect(vkEnumerateInstanceLayerProperties(&layer_count, nullptr) == VK_SUCCESS, "enum layers count failed");
    std::vector<VkLayerProperties> layers(layer_count);
    Expect(vkEnumerateInstanceLayerProperties(&layer_count, layers.data()) == VK_SUCCESS, "enum layers failed");

    bool found_opi = false;
    bool found_vvl = false;
    for (const auto& l : layers) {
        if (std::string(l.layerName) == "VK_LAYER_DEADLOCK_OPI") found_opi = true;
        if (std::string(l.layerName) == "VK_LAYER_KHRONOS_validation") found_vvl = true;
    }
    Expect(found_opi, "VK_LAYER_DEADLOCK_OPI not discovered by Khronos loader");
    Expect(found_vvl, "VK_LAYER_KHRONOS_validation not installed");

    const char* enabled_layers[] = {"VK_LAYER_KHRONOS_validation", "VK_LAYER_DEADLOCK_OPI"};
    const char* enabled_exts[] = {VK_EXT_DEBUG_UTILS_EXTENSION_NAME};

    VkDebugUtilsMessengerCreateInfoEXT dbg_ci{};
    dbg_ci.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    dbg_ci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT |
                             VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
    dbg_ci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                         VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
    dbg_ci.pfnUserCallback = DebugCallback;

    VkApplicationInfo app_info{};
    app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app_info.pApplicationName = "DeadlockOPI_LavapipeTest";
    app_info.apiVersion = VK_API_VERSION_1_3;

    VkInstanceCreateInfo ici{};
    ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pNext = &dbg_ci;
    ici.pApplicationInfo = &app_info;
    ici.enabledLayerCount = 2;
    ici.ppEnabledLayerNames = enabled_layers;
    ici.enabledExtensionCount = 1;
    ici.ppEnabledExtensionNames = enabled_exts;

    VkInstance instance = VK_NULL_HANDLE;
    Expect(vkCreateInstance(&ici, nullptr, &instance) == VK_SUCCESS, "vkCreateInstance failed");

    uint32_t phys_count = 0;
    Expect(vkEnumeratePhysicalDevices(instance, &phys_count, nullptr) == VK_SUCCESS && phys_count > 0,
           "no Vulkan physical devices (is Lavapipe installed?)");
    std::vector<VkPhysicalDevice> phys_devs(phys_count);
    Expect(vkEnumeratePhysicalDevices(instance, &phys_count, phys_devs.data()) == VK_SUCCESS, "enum phys failed");
    VkPhysicalDevice phys = phys_devs[0];

    VkPhysicalDeviceFeatures supported{};
    vkGetPhysicalDeviceFeatures(phys, &supported);

    VkPhysicalDeviceFeatures enabled_features{};
    enabled_features.samplerAnisotropy = supported.samplerAnisotropy;

    uint32_t qf_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &qf_count, nullptr);
    std::vector<VkQueueFamilyProperties> qfs(qf_count);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &qf_count, qfs.data());
    uint32_t gfx_family = 0;
    for (uint32_t i = 0; i < qf_count; ++i) {
        if (qfs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            gfx_family = i;
            break;
        }
    }

    const float prio = 1.0f;
    VkDeviceQueueCreateInfo qci{};
    qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = gfx_family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;

    VkDeviceCreateInfo dci{};
    dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.pEnabledFeatures = &enabled_features;

    VkDevice device = VK_NULL_HANDLE;
    Expect(vkCreateDevice(phys, &dci, nullptr, &device) == VK_SUCCESS, "vkCreateDevice failed");

    // 1. Create 3D PBR sampler (should be biased when anisotropy supported)
    VkSamplerCreateInfo s3d{};
    s3d.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    s3d.magFilter = VK_FILTER_LINEAR;
    s3d.minFilter = VK_FILTER_LINEAR;
    s3d.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    s3d.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    s3d.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    s3d.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    s3d.anisotropyEnable = supported.samplerAnisotropy;
    s3d.maxAnisotropy = supported.samplerAnisotropy ? 8.0f : 1.0f;
    s3d.minLod = 0.0f;
    s3d.maxLod = 10.0f;
    VkSampler samp_3d = VK_NULL_HANDLE;
    Expect(vkCreateSampler(device, &s3d, nullptr, &samp_3d) == VK_SUCCESS, "create 3D sampler failed");

    // 2. Create shadow PCF sampler (NEVER_BIAS veto)
    VkSamplerCreateInfo s_shadow = s3d;
    s_shadow.anisotropyEnable = VK_FALSE;
    s_shadow.maxAnisotropy = 1.0f;
    s_shadow.compareEnable = VK_TRUE;
    s_shadow.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkSampler samp_shadow = VK_NULL_HANDLE;
    Expect(vkCreateSampler(device, &s_shadow, nullptr, &samp_shadow) == VK_SUCCESS, "create shadow sampler failed");

    // 3. Create font/LUT nearest sampler (NEVER_BIAS veto)
    VkSamplerCreateInfo s_lut = s3d;
    s_lut.anisotropyEnable = VK_FALSE;
    s_lut.maxAnisotropy = 1.0f;
    s_lut.magFilter = VK_FILTER_NEAREST;
    s_lut.minFilter = VK_FILTER_NEAREST;
    s_lut.maxLod = 0.0f;
    VkSampler samp_lut = VK_NULL_HANDLE;
    Expect(vkCreateSampler(device, &s_lut, nullptr, &samp_lut) == VK_SUCCESS, "create LUT sampler failed");

    // 4. Create minimal SPIR-V shader module
    const auto spv = MakeMinimalFragmentSpirv();
    const uint64_t expected_hash = opi::SpirvShaderProfiler::HashBytecodeXxh3_64(
        spv.data(), spv.size() * sizeof(uint32_t));
    VkShaderModuleCreateInfo smci{};
    smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    smci.codeSize = spv.size() * sizeof(uint32_t);
    smci.pCode = spv.data();
    VkShaderModule mod = VK_NULL_HANDLE;
    Expect(vkCreateShaderModule(device, &smci, nullptr, &mod) == VK_SUCCESS, "vkCreateShaderModule failed");

    // 5. Submit timestamp query on queue (smoke-test vkQueueSubmit passthrough)
    VkQueryPoolCreateInfo qpci{};
    qpci.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    qpci.queryType = VK_QUERY_TYPE_TIMESTAMP;
    qpci.queryCount = 2;
    VkQueryPool qpool = VK_NULL_HANDLE;
    Expect(vkCreateQueryPool(device, &qpci, nullptr, &qpool) == VK_SUCCESS, "vkCreateQueryPool failed");

    VkCommandPoolCreateInfo cpci{};
    cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.queueFamilyIndex = gfx_family;
    VkCommandPool cpool = VK_NULL_HANDLE;
    Expect(vkCreateCommandPool(device, &cpci, nullptr, &cpool) == VK_SUCCESS, "vkCreateCommandPool failed");

    VkCommandBufferAllocateInfo cbai{};
    cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool = cpool;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = 1;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    Expect(vkAllocateCommandBuffers(device, &cbai, &cb) == VK_SUCCESS, "vkAllocateCommandBuffers failed");

    VkCommandBufferBeginInfo cbbi{};
    cbbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    Expect(vkBeginCommandBuffer(cb, &cbbi) == VK_SUCCESS, "vkBeginCommandBuffer failed");
    vkCmdResetQueryPool(cb, qpool, 0, 2);
    vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, qpool, 0);
    vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qpool, 1);
    Expect(vkEndCommandBuffer(cb) == VK_SUCCESS, "vkEndCommandBuffer failed");

    VkQueue queue = VK_NULL_HANDLE;
    vkGetDeviceQueue(device, gfx_family, 0, &queue);
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    Expect(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE) == VK_SUCCESS, "vkQueueSubmit failed");
    Expect(vkQueueWaitIdle(queue) == VK_SUCCESS, "vkQueueWaitIdle failed");

    vkDestroyCommandPool(device, cpool, nullptr);
    vkDestroyQueryPool(device, qpool, nullptr);
    vkDestroyShaderModule(device, mod, nullptr);
    vkDestroySampler(device, samp_lut, nullptr);
    vkDestroySampler(device, samp_shadow, nullptr);
    vkDestroySampler(device, samp_3d, nullptr);
    vkDestroyDevice(device, nullptr);
    vkDestroyInstance(instance, nullptr);

    Expect(g_validation_errors.load() == 0, "VK_LAYER_KHRONOS_validation reported errors!");

    std::ifstream ifs(stats_path);
    Expect(ifs.good(), "layer stats JSON file was not written on vkDestroyDevice");
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string stats = oss.str();
    std::cout << stats;

    Expect(stats.find("\"samplers_total\": 3") != std::string::npos, "expected samplers_total == 3");
    Expect(stats.find("\"samplers_vetoed\": 2") != std::string::npos, "expected samplers_vetoed == 2");
    if (supported.samplerAnisotropy) {
        Expect(stats.find("\"samplers_biased\": 1") != std::string::npos, "expected samplers_biased == 1");
    }
    Expect(stats.find("\"shaders_inspected\": 1") != std::string::npos, "expected shaders_inspected == 1");
    const std::string expected_hex = opi::SpirvShaderProfiler::FormatHashHex(expected_hash);
    Expect(stats.find(expected_hex) != std::string::npos, "shader XXH3-64 hash mismatch in layer stats");

    std::filesystem::remove(stats_path);
    std::filesystem::remove(shm_path);
    shm.Close();

    std::cout << "vk_layer_lavapipe_test: PASS (0 VUID errors)\n";
    return 0;
}

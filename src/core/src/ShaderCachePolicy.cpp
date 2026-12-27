#include "opi/ShaderCachePolicy.hpp"

namespace opi {

ShaderCacheAction ShaderCachePolicy::Evaluate(
    const HardwareProfile& hw,
    const ShaderCacheTrigger& trigger) {
    ShaderCacheAction action;
    if (!trigger.game_build_changed &&
        !trigger.driver_version_changed &&
        !trigger.corruption_suspected &&
        !trigger.user_manual_request) {
        action.should_clear = false;
        action.reason = "Cache de shaders saudável; limpeza não recomendada para evitar shader stutter.";
        return action;
    }

    action.should_clear = true;
    action.target_cache_groups.push_back("steam_fossilize");
    if (hw.gpu_vendor == GpuVendor::Nvidia) {
        action.target_cache_groups.push_back("nvidia_dx_vk_cache");
    } else if (hw.gpu_vendor == GpuVendor::Amd) {
        action.target_cache_groups.push_back("amd_dx_vk_cache");
    } else if (hw.gpu_vendor == GpuVendor::Intel) {
        action.target_cache_groups.push_back("intel_shader_cache");
    } else {
        action.target_cache_groups.push_back("dx_cache");
        action.target_cache_groups.push_back("vulkan_pipeline");
    }

    if (trigger.corruption_suspected) {
        action.reason = "Suspeita de corrupção de cache detectada; limpeza seletiva recomendada.";
    } else if (trigger.driver_version_changed) {
        action.reason = "Driver de GPU atualizado; limpar shaders obsoletos evita stutters de versão.";
    } else if (trigger.game_build_changed) {
        action.reason = "Novo build do Deadlock detectado; invalidar cache obsoleto de forma seletiva.";
    } else {
        action.reason = "Solicitação manual do usuário.";
    }
    return action;
}

} // namespace opi

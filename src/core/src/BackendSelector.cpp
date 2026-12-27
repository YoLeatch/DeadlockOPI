#include "opi/BackendSelector.hpp"

#include <algorithm>
#include <cctype>

namespace opi {
namespace {

std::string ToLower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

bool ContainsLower(std::string_view haystack, std::string_view needle) {
    return ToLower(haystack).find(ToLower(needle)) != std::string::npos;
}

} // namespace

bool BackendSelector::IsToolDisallowed(
    std::string_view tool_id,
    const std::set<std::string>& disallowed_tools) {
    const std::string lower = ToLower(tool_id);
    if (lower == "dxvk" || lower == "optiscaler" || lower == "anr" ||
        lower == "lsfg" || lower == "special_k") {
        return true;
    }
    for (const auto& d : disallowed_tools) {
        if (ToLower(d) == lower) {
            return true;
        }
    }
    return false;
}

BackendDecision BackendSelector::Select(
    const HardwareProfile& hw,
    const CrashHints& hints,
    const std::set<std::string>& disallowed_tools) {
    BackendDecision decision;
    decision.backend_flag = "-dx11";
    decision.vulkan_allowed = true;
    decision.recommend_vulkan_ab = false;

    for (const auto& tool : {"dxvk", "optiscaler", "anr", "lsfg", "special_k"}) {
        if (IsToolDisallowed(tool, disallowed_tools)) {
            decision.rejected_tools.emplace_back(tool);
        }
    }

    bool amdvlk_detected = hints.saw_amdvlk64_crash;
    for (const auto& mod : hints.minidump_modules) {
        if (ContainsLower(mod, "amdvlk64")) {
            amdvlk_detected = true;
        }
    }

    const bool is_intel_arc = hw.is_intel_arc ||
                              (hw.gpu_vendor == GpuVendor::Intel &&
                               (ContainsLower(hw.gpu_name, "arc") ||
                                ContainsLower(hw.gpu_name, "alchemist") ||
                                ContainsLower(hw.gpu_name, "battlemage")));

    if (is_intel_arc) {
        decision.backend_flag = "-dx11";
        decision.vulkan_allowed = false;
        decision.recommend_vulkan_ab = false;
        decision.notes.push_back("Intel Arc detectada: -vulkan bloqueado por histórico de VK_ERROR_DEVICE_LOST; usando -dx11.");
        return decision;
    }

    if (amdvlk_detected) {
        decision.backend_flag = "-dx11";
        decision.vulkan_allowed = false;
        decision.recommend_vulkan_ab = false;
        decision.child_env_overrides["VK_ICD_FILENAMES"] = "none";
        decision.notes.push_back("Crash em amdvlk64.dll detectado: forçando -dx11 com VK_ICD_FILENAMES=none escopado ao processo.");
        return decision;
    }

    if (hints.saw_vulkan_device_lost) {
        decision.backend_flag = "-dx11";
        decision.vulkan_allowed = false;
        decision.notes.push_back("VK_ERROR_DEVICE_LOST prévio: mantendo -dx11 por estabilidade.");
        return decision;
    }

    // Default safe Windows backend is -dx11; modern NVIDIA/AMD may run A/B test with -vulkan (FSR 3.1.4 / XeSS).
    if ((hw.gpu_vendor == GpuVendor::Nvidia || hw.gpu_vendor == GpuVendor::Amd) &&
        !hints.saw_dx11_crash) {
        decision.recommend_vulkan_ab = true;
        decision.notes.push_back("Default Windows: -dx11. Recomendado teste A/B com -vulkan nativo (FSR 3.1.4 / XeSS) sem DXVK.");
    } else if (hints.saw_dx11_crash) {
        decision.backend_flag = "-vulkan";
        decision.recommend_vulkan_ab = false;
        decision.notes.push_back("Crash prévio em DX11: sugerindo -vulkan nativo.");
    } else {
        decision.notes.push_back("Default seguro: -dx11.");
    }

    return decision;
}

} // namespace opi

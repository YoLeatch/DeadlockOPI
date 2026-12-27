#include "opi/HardwareProfile.hpp"

namespace opi {

std::string ToString(GpuVendor vendor) {
    switch (vendor) {
        case GpuVendor::Nvidia: return "NVIDIA";
        case GpuVendor::Amd: return "AMD";
        case GpuVendor::Intel: return "Intel";
        default: return "Unknown";
    }
}

std::string ToString(ProfileClass profile) {
    switch (profile) {
        case ProfileClass::ProfileA_LowVramIgpu: return "A";
        case ProfileClass::ProfileB_OldCpu: return "B";
        case ProfileClass::ProfileC_MidTeamfight: return "C";
        case ProfileClass::ProfileAAndB: return "A_AND_B";
    }
    return "C";
}

HardwareRecommendation ClassifyAndRecommend(const HardwareProfile& hw) {
    HardwareRecommendation rec;

    const bool low_vram_or_igpu = hw.is_igpu || hw.dedicated_vram_mb <= 4096;
    const bool old_cpu = (hw.physical_cores <= 4 && hw.l3_cache_kb <= 8192) ||
                         (hw.physical_cores <= 4 && hw.total_ram_mb <= 8192);

    if (low_vram_or_igpu && old_cpu) {
        rec.profile_class = ProfileClass::ProfileAAndB;
    } else if (low_vram_or_igpu) {
        rec.profile_class = ProfileClass::ProfileA_LowVramIgpu;
    } else if (old_cpu) {
        rec.profile_class = ProfileClass::ProfileB_OldCpu;
    } else {
        rec.profile_class = ProfileClass::ProfileC_MidTeamfight;
    }
    rec.profile_code = ToString(rec.profile_class);

    // Deterministic Rules 1-4 from 06-benchmark-and-app-ux.md
    if (hw.is_igpu || hw.dedicated_vram_mb <= 2500) {
        rec.recommended_preset = "potato_igpu";
        rec.suggested_layers = {"tier0_configs", "tier2_vpk_mip_strip_optin"};
        rec.warnings.push_back("Fechar navegadores e overlays pesados para liberar VRAM compartilhada.");
    } else if (hw.dedicated_vram_mb <= 4096 || (hw.physical_cores <= 4 && hw.l3_cache_kb <= 8192)) {
        rec.recommended_preset = "ultra_leve";
        rec.suggested_layers = {"tier0_configs", "tier2_vpk_optin"};
    } else if (hw.physical_cores <= 6 ||
               hw.channel_topology == "single_channel_suspected" ||
               hw.total_ram_mb <= 8192) {
        rec.recommended_preset = "leve";
        rec.suggested_layers = {"tier0_configs", "tier1_os_ecoqos"};
    } else {
        rec.recommended_preset = "competitivo";
        rec.enable_decay_monitor = true;
        rec.suggested_layers = {"tier0_configs", "tier1_os_topology"};
        rec.warnings.push_back("Ativar monitor longitudinal (Min 5 -> Min 35) para detectar queda progressiva em partidas longas.");
    }

    if (hw.channel_topology == "single_channel_suspected") {
        rec.warnings.push_back("RAM em canal único detectada: provável impacto direto em 1% low.");
    }
    if (hw.game_on_hdd) {
        rec.warnings.push_back("Deadlock instalado em HDD: alto risco de stutter de streaming de assets.");
    }
    if (hw.total_ram_mb <= 8192) {
        rec.warnings.push_back("Memória RAM total <= 8 GB: recomendamos suspender o WebView2 durante o jogo.");
    }
    if (hw.is_multi_ccd || hw.is_hybrid_p_e) {
        rec.suggested_layers.push_back("tier1_soft_cpusets");
    }

    return rec;
}

} // namespace opi

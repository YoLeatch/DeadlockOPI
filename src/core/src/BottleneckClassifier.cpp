#include "opi/BottleneckClassifier.hpp"

#include <cmath>

namespace opi {

std::string ToString(BottleneckClass cls) {
    switch (cls) {
        case BottleneckClass::Balanced: return "BALANCED";
        case BottleneckClass::GpuBound: return "GPU_BOUND";
        case BottleneckClass::VramBound: return "VRAM_BOUND";
        case BottleneckClass::GpuAndVramBound: return "GPU_AND_VRAM_BOUND";
        case BottleneckClass::CpuBound: return "CPU_BOUND";
        case BottleneckClass::StutterShaderBound: return "STUTTER_SHADER_BOUND";
        case BottleneckClass::DisplayCapBound: return "DISPLAY_CAP_BOUND";
        case BottleneckClass::ProgressiveUiDecay: return "PROGRESSIVE_UI_DECAY";
        case BottleneckClass::ThermalPowerLimited: return "THERMAL_POWER_LIMITED";
    }
    return "BALANCED";
}

BottleneckDiagnosis BottleneckClassifier::Classify(
    const TelemetrySummary& summary,
    const HardwareProfile& hw,
    double active_fps_cap) {
    BottleneckDiagnosis diag;

    // 1. Invalidator first: thermal/power throttling overrides software tuning diagnosis.
    if (summary.thermal_limited) {
        diag.primary = BottleneckClass::ThermalPowerLimited;
        diag.code = ToString(diag.primary);
        diag.summary_pt_br = "Captura invalidada por throttling térmico ou de energia.";
        diag.recommended_actions = {
            "Aguardar resfriamento antes de repetir o benchmark.",
            "Verificar curva de ventoinha, pasta térmica ou limite de energia (laptop)."
        };
        return diag;
    }

    // 2. Longitudinal UI-Decay (Perfil C: Min 35 vs Min 5 >= 1.25x frametime without thermal limit).
    if (summary.ui_decay_ratio_min35_over_min5.has_value() &&
        *summary.ui_decay_ratio_min35_over_min5 >= 1.25) {
        diag.primary = BottleneckClass::ProgressiveUiDecay;
        diag.code = ToString(diag.primary);
        diag.summary_pt_br = "Degradação progressiva detectada entre o Minuto 5 e o Minuto 35 (sem throttling térmico).";
        diag.recommended_actions = {
            "Reiniciar o cliente entre partidas longas.",
            "Ativar r_vma_defrag_threshold_mb=256 e monitorar uso de VRAM/RAM.",
            "Planejar validação de Panorama CSS offline (Fase 2 Tier 2)."
        };
        return diag;
    }

    const double ft = summary.frametime_median_ms > 0.0 ? summary.frametime_median_ms : 16.67;
    const double cap_hz = (active_fps_cap > 0.0) ? active_fps_cap : static_cast<double>(hw.refresh_rate_hz);
    const double cap_ft_ms = (cap_hz > 0.0) ? (1000.0 / cap_hz) : 0.0;

    // 3. Stutter / Shader compilation bound.
    const bool high_spike_ratio = (summary.frametime_p99_ms / ft) >= 2.2;
    if (summary.pso_compile_count >= 5 || (high_spike_ratio && summary.micro_stutter_count >= 3)) {
        diag.secondary.push_back(BottleneckClass::StutterShaderBound);
    }

    const double vram_budget = static_cast<double>(hw.dedicated_vram_mb > 0 ? hw.dedicated_vram_mb : 4096);
    const bool vram_bound = summary.vram_peak_mb >= vram_budget * 0.90;
    const bool gpu_busy_high = (summary.gpu_busy_median_ms / ft) >= 0.85 &&
                               summary.gpu_busy_median_ms > summary.cpu_busy_median_ms * 1.15;
    const bool cpu_busy_high = (summary.cpu_busy_median_ms / ft) >= 0.80 ||
                               (summary.max_single_core_util_pct >= 92.0 &&
                                summary.gpu_busy_median_ms < ft * 0.75);

    // 4. Display / Cap bound (frame pacing near target while both CPU & GPU have headroom).
    if (cap_ft_ms > 0.0 &&
        std::abs(ft - cap_ft_ms) <= cap_ft_ms * 0.08 &&
        summary.cpu_busy_median_ms < cap_ft_ms * 0.72 &&
        summary.gpu_busy_median_ms < cap_ft_ms * 0.72) {
        diag.primary = BottleneckClass::DisplayCapBound;
        diag.code = ToString(diag.primary);
        diag.summary_pt_br = "Limitado pelo cap de FPS / VSync com folga tanto em CPU quanto em GPU.";
        diag.recommended_actions = {"Ajustar fps_max ou VSync caso deseje menor latência."};
        return diag;
    }

    if (gpu_busy_high && vram_bound) {
        diag.primary = BottleneckClass::GpuAndVramBound;
        diag.summary_pt_br = "Gargalo duplo de GPU e saturação de VRAM (>= 90% do orçamento).";
        diag.recommended_actions = {
            "Aplicar preset Ultra Leve ou Potato/iGPU.",
            "Manter r_texture_stream_mip_bias <= 4 (Tier 0) e planejar mip-stripping .vtex_c (Tier 2)."
        };
    } else if (vram_bound) {
        diag.primary = BottleneckClass::VramBound;
        diag.summary_pt_br = "Saturação de VRAM detectada — risco de eviction thrashing e quedas bruscas.";
        diag.recommended_actions = {
            "Reduzir r_texture_stream_max_resolution e ajustar r_texture_pool_size.",
            "Fechar navegadores/overlays pesados."
        };
    } else if (gpu_busy_high) {
        diag.primary = BottleneckClass::GpuBound;
        diag.summary_pt_br = "Limitado pela GPU (sombras, SSAO, fog, pós-processamento ou resolução).";
        diag.recommended_actions = {
            "Reduzir sombras, SSAO e fog em video.txt.",
            "Testar mat_viewportscale (0.85/0.75) ou FSR nativo."
        };
    } else if (cpu_busy_high) {
        diag.primary = BottleneckClass::CpuBound;
        diag.summary_pt_br = "Limitado pela CPU (ou saturação de 1 thread principal em teamfights).";
        diag.recommended_actions = {
            "Aplicar preset Leve/Competitivo para reduzir partículas, cloth e boneflex.",
            "Em CPUs multi-CCD/P+E, ativar Soft CpuSets (Tier 1)."
        };
    } else if (!diag.secondary.empty() && diag.secondary.front() == BottleneckClass::StutterShaderBound) {
        diag.primary = BottleneckClass::StutterShaderBound;
        diag.secondary.clear();
        diag.summary_pt_br = "Stutter / picos de compilação de shaders detectados.";
        diag.recommended_actions = {
            "Aquecer shader cache antes do benchmark.",
            "Se ocorreu pós-patch ou troca de driver, limpar cache seletivamente."
        };
    } else {
        diag.primary = BottleneckClass::Balanced;
        diag.summary_pt_br = "Carga equilibrada entre CPU e GPU sem saturação severa.";
        diag.recommended_actions = {"Executar captura durante teamfight 6v6 para diagnosticar 1% low."};
    }

    diag.code = ToString(diag.primary);
    return diag;
}

} // namespace opi

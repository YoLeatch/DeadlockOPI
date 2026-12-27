#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace opi {

struct FrameSample {
    double time_in_seconds = 0.0;
    double frame_time_ms = 0.0;
    double cpu_busy_ms = 0.0;
    double cpu_wait_ms = 0.0;
    double gpu_busy_ms = 0.0;
    double gpu_wait_ms = 0.0;
    std::string present_mode;
    bool alt_tab_or_unfocused = false;
    bool is_menu_transition = false;
    double vram_used_mb = 0.0;
    double single_core_util_pct = 0.0;
    bool thermal_or_power_throttled = false;
    std::uint32_t pso_compile_count = 0;
};

struct TelemetrySummary {
    std::uint64_t sample_frames = 0;
    std::uint64_t excluded_events_count = 0;
    double duration_sec = 0.0;
    double fps_avg = 0.0;
    double fps_1pct_low_avg = 0.0;
    double fps_1pct_low_integral = 0.0;
    double fps_01pct_low_avg = 0.0;
    double frametime_median_ms = 0.0;
    double frametime_p95_ms = 0.0;
    double frametime_p99_ms = 0.0;
    double cpu_busy_median_ms = 0.0;
    double gpu_busy_median_ms = 0.0;
    double vram_peak_mb = 0.0;
    double max_single_core_util_pct = 0.0;
    std::uint32_t pso_compile_count = 0;
    std::uint32_t micro_stutter_count = 0;
    std::string present_runtime = "DXGI";
    std::string present_mode_dominant = "UNKNOWN";
    bool thermal_limited = false;
    std::optional<double> ui_decay_ratio_min35_over_min5;
};

class TelemetryModel {
public:
    static std::vector<FrameSample> ParsePresentMonCsv(
        std::string_view csv_text,
        std::string* out_runtime = nullptr,
        std::string* out_error = nullptr);

    static TelemetrySummary Summarize(
        const std::vector<FrameSample>& samples,
        std::string_view runtime = "DXGI",
        std::optional<double> explicit_ui_decay_ratio = std::nullopt);
};

} // namespace opi

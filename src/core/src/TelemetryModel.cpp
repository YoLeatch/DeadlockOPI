#include "opi/TelemetryModel.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <sstream>

namespace opi {
namespace {

std::string Trim(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

std::string ToLower(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::vector<std::string> SplitCsvLine(std::string_view line) {
    std::vector<std::string> cols;
    std::string cur;
    bool in_quotes = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"') {
            if (in_quotes && i + 1 < line.size() && line[i + 1] == '"') {
                cur.push_back('"');
                ++i;
            } else {
                in_quotes = !in_quotes;
            }
        } else if (c == ',' && !in_quotes) {
            cols.push_back(Trim(cur));
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    cols.push_back(Trim(cur));
    return cols;
}

double ParseDoubleOrZero(const std::string& s) {
    if (s.empty() || s == "NA" || s == "N/A") {
        return 0.0;
    }
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || !std::isfinite(v)) {
        return 0.0;
    }
    return v;
}

double PercentileSorted(const std::vector<double>& sorted, double pct) {
    if (sorted.empty()) return 0.0;
    const double pos = (pct / 100.0) * static_cast<double>(sorted.size() - 1);
    const std::size_t lo = static_cast<std::size_t>(std::floor(pos));
    const std::size_t hi = std::min(lo + 1, sorted.size() - 1);
    const double frac = pos - static_cast<double>(lo);
    return sorted[lo] * (1.0 - frac) + sorted[hi] * frac;
}

double ComputeIntegralLowFps(const std::vector<double>& sorted_desc, double total_time_ms, double fraction) {
    if (sorted_desc.empty() || total_time_ms <= 0.0) return 0.0;
    const double target_ms = total_time_ms * fraction;
    double accum = 0.0;
    for (double ft : sorted_desc) {
        accum += ft;
        if (accum >= target_ms) {
            return (ft > 0.0) ? (1000.0 / ft) : 0.0;
        }
    }
    return (sorted_desc.back() > 0.0) ? (1000.0 / sorted_desc.back()) : 0.0;
}

} // namespace

std::vector<FrameSample> TelemetryModel::ParsePresentMonCsv(
    std::string_view csv_text,
    std::string* out_runtime,
    std::string* out_error) {
    std::vector<FrameSample> samples;
    std::istringstream iss{std::string(csv_text)};
    std::string line;
    if (!std::getline(iss, line)) {
        if (out_error) *out_error = "Empty CSV";
        return samples;
    }

    const auto headers = SplitCsvLine(line);
    std::map<std::string, std::size_t> idx;
    for (std::size_t i = 0; i < headers.size(); ++i) {
        idx[ToLower(headers[i])] = i;
    }

    auto find_col = [&](std::initializer_list<const char*> names) -> std::optional<std::size_t> {
        for (const char* n : names) {
            if (auto it = idx.find(ToLower(n)); it != idx.end()) {
                return it->second;
            }
        }
        return std::nullopt;
    };

    const auto col_ft = find_col({"FrameTime", "MsBetweenPresents"});
    if (!col_ft) {
        if (out_error) *out_error = "CSV missing FrameTime/MsBetweenPresents column";
        return samples;
    }
    const auto col_time = find_col({"TimeInSeconds", "CPUStartTime"});
    const auto col_cpu_busy = find_col({"CPUBusy", "MsCPUBusy"});
    const auto col_cpu_wait = find_col({"CPUWait", "MsCPUWait"});
    const auto col_gpu_busy = find_col({"GPUBusy", "MsGPUBusy"});
    const auto col_gpu_wait = find_col({"GPUWait", "MsGPUWait"});
    const auto col_pm = find_col({"PresentMode"});
    const auto col_rt = find_col({"PresentRuntime", "Runtime"});
    const auto col_vram = find_col({"VRAMUsedMB", "GPUMemoryUsedMB"});
    const auto col_cpu_util = find_col({"MaxCoreUtilPct", "CPUCoreUtility"});
    const auto col_alt = find_col({"AltTab", "Unfocused"});
    const auto col_menu = find_col({"MenuTransition"});
    const auto col_therm = find_col({"ThermalLimited", "PowerLimited"});
    const auto col_pso = find_col({"PSOCompileCount"});

    std::string detected_rt = "DXGI";
    while (std::getline(iss, line)) {
        if (Trim(line).empty()) continue;
        const auto cols = SplitCsvLine(line);
        if (*col_ft >= cols.size()) continue;

        FrameSample s;
        s.frame_time_ms = ParseDoubleOrZero(cols[*col_ft]);
        if (s.frame_time_ms <= 0.0) continue;

        if (col_time && *col_time < cols.size()) s.time_in_seconds = ParseDoubleOrZero(cols[*col_time]);
        if (col_cpu_busy && *col_cpu_busy < cols.size()) s.cpu_busy_ms = ParseDoubleOrZero(cols[*col_cpu_busy]);
        if (col_cpu_wait && *col_cpu_wait < cols.size()) s.cpu_wait_ms = ParseDoubleOrZero(cols[*col_cpu_wait]);
        if (col_gpu_busy && *col_gpu_busy < cols.size()) s.gpu_busy_ms = ParseDoubleOrZero(cols[*col_gpu_busy]);
        if (col_gpu_wait && *col_gpu_wait < cols.size()) s.gpu_wait_ms = ParseDoubleOrZero(cols[*col_gpu_wait]);
        if (col_pm && *col_pm < cols.size()) s.present_mode = cols[*col_pm];
        if (col_rt && *col_rt < cols.size() && !cols[*col_rt].empty()) detected_rt = cols[*col_rt];
        if (col_vram && *col_vram < cols.size()) s.vram_used_mb = ParseDoubleOrZero(cols[*col_vram]);
        if (col_cpu_util && *col_cpu_util < cols.size()) s.single_core_util_pct = ParseDoubleOrZero(cols[*col_cpu_util]);
        if (col_alt && *col_alt < cols.size()) {
            const auto v = ToLower(cols[*col_alt]);
            s.alt_tab_or_unfocused = (v == "1" || v == "true");
        }
        if (col_menu && *col_menu < cols.size()) {
            const auto v = ToLower(cols[*col_menu]);
            s.is_menu_transition = (v == "1" || v == "true");
        }
        if (col_therm && *col_therm < cols.size()) {
            const auto v = ToLower(cols[*col_therm]);
            s.thermal_or_power_throttled = (v == "1" || v == "true");
        }
        if (col_pso && *col_pso < cols.size()) {
            s.pso_compile_count = static_cast<std::uint32_t>(std::max(0.0, ParseDoubleOrZero(cols[*col_pso])));
        }
        samples.push_back(std::move(s));
    }

    if (out_runtime) *out_runtime = detected_rt;
    return samples;
}

TelemetrySummary TelemetryModel::Summarize(
    const std::vector<FrameSample>& samples,
    std::string_view runtime,
    std::optional<double> explicit_ui_decay_ratio) {
    TelemetrySummary sum;
    sum.present_runtime = std::string(runtime);

    std::vector<double> fts;
    std::vector<double> cpu_b;
    std::vector<double> gpu_b;
    std::map<std::string, std::uint64_t> pm_counts;

    double total_ft_ms = 0.0;
    double min5_sum = 0.0;
    std::uint64_t min5_cnt = 0;
    double min35_sum = 0.0;
    std::uint64_t min35_cnt = 0;

    for (const auto& s : samples) {
        if (s.frame_time_ms <= 0.0 || !std::isfinite(s.frame_time_ms)) {
            continue;
        }
        // Only exclude explicit Alt-Tab or flagged isolated menu transitions > 500 ms.
        if (s.alt_tab_or_unfocused || (s.is_menu_transition && s.frame_time_ms > 500.0)) {
            ++sum.excluded_events_count;
            continue;
        }

        fts.push_back(s.frame_time_ms);
        total_ft_ms += s.frame_time_ms;
        if (s.cpu_busy_ms > 0.0) cpu_b.push_back(s.cpu_busy_ms);
        if (s.gpu_busy_ms > 0.0) gpu_b.push_back(s.gpu_busy_ms);
        if (!s.present_mode.empty()) pm_counts[s.present_mode]++;
        sum.vram_peak_mb = std::max(sum.vram_peak_mb, s.vram_used_mb);
        sum.max_single_core_util_pct = std::max(sum.max_single_core_util_pct, s.single_core_util_pct);
        sum.pso_compile_count += s.pso_compile_count;
        if (s.thermal_or_power_throttled) sum.thermal_limited = true;

        // Track Min 5 (240..360s) vs Min 35 (2040..2160s) for longitudinal UI-Decay detection.
        if (s.time_in_seconds >= 240.0 && s.time_in_seconds <= 360.0) {
            min5_sum += s.frame_time_ms;
            ++min5_cnt;
        } else if (s.time_in_seconds >= 2040.0 && s.time_in_seconds <= 2160.0) {
            min35_sum += s.frame_time_ms;
            ++min35_cnt;
        }
    }

    if (fts.empty()) {
        return sum;
    }

    sum.sample_frames = static_cast<std::uint64_t>(fts.size());
    sum.duration_sec = total_ft_ms / 1000.0;
    sum.fps_avg = (total_ft_ms > 0.0) ? (static_cast<double>(fts.size()) * 1000.0 / total_ft_ms) : 0.0;

    std::vector<double> sorted_asc = fts;
    std::sort(sorted_asc.begin(), sorted_asc.end());
    sum.frametime_median_ms = PercentileSorted(sorted_asc, 50.0);
    sum.frametime_p95_ms = PercentileSorted(sorted_asc, 95.0);
    sum.frametime_p99_ms = PercentileSorted(sorted_asc, 99.0);

    for (double ft : fts) {
        if (sum.frametime_median_ms > 0.0 && ft > sum.frametime_median_ms * 2.5) {
            ++sum.micro_stutter_count;
        }
    }

    std::vector<double> sorted_desc = sorted_asc;
    std::reverse(sorted_desc.begin(), sorted_desc.end());

    // 1% low average (mean of slowest 1% frame counts)
    const std::size_t n1 = std::max<std::size_t>(1u, sorted_desc.size() / 100u);
    double sum1 = 0.0;
    for (std::size_t i = 0; i < n1; ++i) sum1 += sorted_desc[i];
    sum.fps_1pct_low_avg = (sum1 > 0.0) ? (static_cast<double>(n1) * 1000.0 / sum1) : 0.0;

    // 1% low integral (CapFrameX v1.7+ time-weighted slowest 1% of total capture time)
    sum.fps_1pct_low_integral = ComputeIntegralLowFps(sorted_desc, total_ft_ms, 0.01);

    // 0.1% low average
    const std::size_t n01 = std::max<std::size_t>(1u, sorted_desc.size() / 1000u);
    double sum01 = 0.0;
    for (std::size_t i = 0; i < n01; ++i) sum01 += sorted_desc[i];
    sum.fps_01pct_low_avg = (sum01 > 0.0) ? (static_cast<double>(n01) * 1000.0 / sum01) : 0.0;

    if (!cpu_b.empty()) {
        std::sort(cpu_b.begin(), cpu_b.end());
        sum.cpu_busy_median_ms = PercentileSorted(cpu_b, 50.0);
    }
    if (!gpu_b.empty()) {
        std::sort(gpu_b.begin(), gpu_b.end());
        sum.gpu_busy_median_ms = PercentileSorted(gpu_b, 50.0);
    }

    std::uint64_t best_pm = 0;
    for (const auto& [pm, cnt] : pm_counts) {
        if (cnt > best_pm) {
            best_pm = cnt;
            sum.present_mode_dominant = pm;
        }
    }

    if (explicit_ui_decay_ratio.has_value()) {
        sum.ui_decay_ratio_min35_over_min5 = explicit_ui_decay_ratio;
    } else if (min5_cnt >= 10 && min35_cnt >= 10 && min5_sum > 0.0) {
        const double avg5 = min5_sum / static_cast<double>(min5_cnt);
        const double avg35 = min35_sum / static_cast<double>(min35_cnt);
        sum.ui_decay_ratio_min35_over_min5 = avg35 / avg5;
    }

    return sum;
}

} // namespace opi

#pragma once

#include "opi/BottleneckClassifier.hpp"
#include "opi/HardwareProfile.hpp"
#include "opi/TelemetryModel.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace opi {

enum class BenchmarkMode {
    ReplayDemAuto,
    ReplayDemSemiAssisted,
    Botmatch6v6Fallback
};

enum class BenchmarkDecision {
    Keep,
    Discarded,
    InvalidThermal
};

struct BenchmarkDelta {
    double fps_avg_pct = 0.0;
    double fps_1pct_low_avg_pct = 0.0;
    double fps_1pct_low_integral_pct = 0.0;
    double fps_01pct_low_avg_pct = 0.0;
    double frametime_p99_ms_diff = 0.0;
    double vram_peak_mb_diff = 0.0;
    double noise_floor_1pct_low_pct = 0.0;
    double noise_floor_p99_ms = 0.0;
    double effect_size_cohens_d = 0.0;
};

struct BenchmarkScorecard {
    std::string run_id;
    std::string deadlock_buildid;
    BenchmarkMode mode = BenchmarkMode::ReplayDemSemiAssisted;
    std::string scenario_id;
    bool warmup_discarded = true;
    bool abba_verified = false;
    bool thermal_invalidated = false;
    std::vector<std::string> layers_tested;
    TelemetrySummary baseline;
    TelemetrySummary candidate;
    BenchmarkDelta delta;
    std::string bottleneck_before;
    std::string bottleneck_after;
    BenchmarkDecision decision = BenchmarkDecision::Discarded;
    std::string decision_reason;
};

struct BenchmarkLayerStep {
    std::string layer_id;
    bool critical_or_borderline = false;
    std::function<bool()> apply;
    std::function<bool()> rollback;
};

struct BenchmarkRunnerCallbacks {
    std::function<bool(BenchmarkMode)> try_prepare_mode;
    std::function<bool()> run_warmup;
    std::function<std::vector<FrameSample>()> capture_window;
};

std::string ToString(BenchmarkMode mode);
std::string ToString(BenchmarkDecision decision);

class BenchmarkHarness {
public:
    static BenchmarkMode SelectAvailableMode(
        const std::function<bool(BenchmarkMode)>& can_use_mode);

    static BenchmarkDelta ComputeDelta(
        const TelemetrySummary& baseline,
        const TelemetrySummary& candidate,
        const std::vector<double>& baseline_1pct_lows,
        const std::vector<double>& baseline_p99s);

    static BenchmarkDecision EvaluateGate(
        const TelemetrySummary& baseline,
        const TelemetrySummary& candidate,
        const BenchmarkDelta& delta,
        const HardwareProfile& hw,
        std::string* out_reason);

    static std::vector<BenchmarkScorecard> RunAutoTuning(
        const std::string& build_id,
        const std::string& scenario_id,
        const HardwareProfile& hw,
        const std::vector<BenchmarkLayerStep>& layers,
        const BenchmarkRunnerCallbacks& callbacks);

    static std::string ScorecardToJson(const BenchmarkScorecard& sc);
};

} // namespace opi

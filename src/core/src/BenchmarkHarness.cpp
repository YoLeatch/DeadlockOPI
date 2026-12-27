#include "opi/BenchmarkHarness.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace opi {
namespace {

using json = nlohmann::json;

double Mean(const std::vector<double>& v) {
    if (v.empty()) return 0.0;
    return std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
}

double StdDev(const std::vector<double>& v) {
    if (v.size() < 2) return 0.0;
    const double m = Mean(v);
    double acc = 0.0;
    for (double x : v) {
        acc += (x - m) * (x - m);
    }
    return std::sqrt(acc / static_cast<double>(v.size() - 1));
}

double PctChange(double before, double after) {
    if (before <= 0.0) return 0.0;
    return ((after - before) / before) * 100.0;
}

json SummaryToJson(const TelemetrySummary& s) {
    json j;
    j["sample_frames"] = s.sample_frames;
    j["excluded_events_count"] = s.excluded_events_count;
    j["duration_sec"] = s.duration_sec;
    j["fps_avg"] = s.fps_avg;
    j["fps_1pct_low_avg"] = s.fps_1pct_low_avg;
    j["fps_1pct_low_integral"] = s.fps_1pct_low_integral;
    j["fps_01pct_low_avg"] = s.fps_01pct_low_avg;
    j["frametime_p99_ms"] = s.frametime_p99_ms;
    j["cpu_busy_median_ms"] = s.cpu_busy_median_ms;
    j["gpu_busy_median_ms"] = s.gpu_busy_median_ms;
    j["vram_peak_mb"] = s.vram_peak_mb;
    j["pso_compile_count"] = s.pso_compile_count;
    if (s.ui_decay_ratio_min35_over_min5.has_value()) {
        j["ui_decay_ratio_min35_over_min5"] = *s.ui_decay_ratio_min35_over_min5;
    } else {
        j["ui_decay_ratio_min35_over_min5"] = nullptr;
    }
    return j;
}

} // namespace

std::string ToString(BenchmarkMode mode) {
    switch (mode) {
        case BenchmarkMode::ReplayDemAuto: return "replay_dem_auto";
        case BenchmarkMode::ReplayDemSemiAssisted: return "replay_dem_semi_assisted";
        case BenchmarkMode::Botmatch6v6Fallback: return "botmatch_6v6_fallback";
    }
    return "botmatch_6v6_fallback";
}

std::string ToString(BenchmarkDecision decision) {
    switch (decision) {
        case BenchmarkDecision::Keep: return "KEEP";
        case BenchmarkDecision::Discarded: return "DISCARDED";
        case BenchmarkDecision::InvalidThermal: return "INVALID_THERMAL";
    }
    return "DISCARDED";
}

BenchmarkMode BenchmarkHarness::SelectAvailableMode(
    const std::function<bool(BenchmarkMode)>& can_use_mode) {
    if (can_use_mode && can_use_mode(BenchmarkMode::ReplayDemAuto)) {
        return BenchmarkMode::ReplayDemAuto;
    }
    if (can_use_mode && can_use_mode(BenchmarkMode::ReplayDemSemiAssisted)) {
        return BenchmarkMode::ReplayDemSemiAssisted;
    }
    return BenchmarkMode::Botmatch6v6Fallback;
}

BenchmarkDelta BenchmarkHarness::ComputeDelta(
    const TelemetrySummary& baseline,
    const TelemetrySummary& candidate,
    const std::vector<double>& baseline_1pct_lows,
    const std::vector<double>& baseline_p99s) {
    BenchmarkDelta d;
    d.fps_avg_pct = PctChange(baseline.fps_avg, candidate.fps_avg);
    d.fps_1pct_low_avg_pct = PctChange(baseline.fps_1pct_low_avg, candidate.fps_1pct_low_avg);
    d.fps_1pct_low_integral_pct = PctChange(baseline.fps_1pct_low_integral, candidate.fps_1pct_low_integral);
    d.fps_01pct_low_avg_pct = PctChange(baseline.fps_01pct_low_avg, candidate.fps_01pct_low_avg);
    d.frametime_p99_ms_diff = candidate.frametime_p99_ms - baseline.frametime_p99_ms;
    d.vram_peak_mb_diff = candidate.vram_peak_mb - baseline.vram_peak_mb;

    if (baseline_1pct_lows.size() >= 2) {
        const double mean = Mean(baseline_1pct_lows);
        const double sd = StdDev(baseline_1pct_lows);
        d.noise_floor_1pct_low_pct = (mean > 0.0) ? ((sd / mean) * 100.0) : 3.5;
        d.effect_size_cohens_d = (sd > 0.0) ? ((candidate.fps_1pct_low_avg - mean) / sd) : 0.0;
    } else {
        d.noise_floor_1pct_low_pct = 3.5;
    }

    if (baseline_p99s.size() >= 2) {
        d.noise_floor_p99_ms = StdDev(baseline_p99s);
    } else {
        d.noise_floor_p99_ms = 1.0;
    }
    return d;
}

BenchmarkDecision BenchmarkHarness::EvaluateGate(
    const TelemetrySummary& baseline,
    const TelemetrySummary& candidate,
    const BenchmarkDelta& delta,
    const HardwareProfile& hw,
    std::string* out_reason) {
    if (baseline.thermal_limited || candidate.thermal_limited) {
        if (out_reason) *out_reason = "Run invalidada por throttling térmico/energia.";
        return BenchmarkDecision::InvalidThermal;
    }
    if (delta.fps_avg_pct < -3.0) {
        if (out_reason) *out_reason = "Descartada: regressão > 3% no FPS médio.";
        return BenchmarkDecision::Discarded;
    }
    const double vram_budget = static_cast<double>(hw.dedicated_vram_mb > 0 ? hw.dedicated_vram_mb : 4096);
    if (candidate.vram_peak_mb > vram_budget * 0.95 && candidate.vram_peak_mb > baseline.vram_peak_mb + 16.0) {
        if (out_reason) *out_reason = "Descartada: aumentou saturação de VRAM acima de 95%.";
        return BenchmarkDecision::Discarded;
    }

    const double low_threshold = std::max(5.0, 2.0 * delta.noise_floor_1pct_low_pct);
    const double p99_threshold = std::max(2.0, 2.0 * delta.noise_floor_p99_ms);

    if (delta.fps_1pct_low_avg_pct >= low_threshold ||
        delta.frametime_p99_ms_diff <= -p99_threshold) {
        if (out_reason) {
            *out_reason = "Aprovada: ganho superou limiar estatístico de 2x ruído sem throttling.";
        }
        return BenchmarkDecision::Keep;
    }

    if (out_reason) {
        *out_reason = "Descartada: variação dentro da margem de ruído estatístico.";
    }
    return BenchmarkDecision::Discarded;
}

std::vector<BenchmarkScorecard> BenchmarkHarness::RunAutoTuning(
    const std::string& build_id,
    const std::string& scenario_id,
    const HardwareProfile& hw,
    const std::vector<BenchmarkLayerStep>& layers,
    const BenchmarkRunnerCallbacks& callbacks) {
    std::vector<BenchmarkScorecard> results;
    const BenchmarkMode mode = SelectAvailableMode(callbacks.try_prepare_mode);

    if (callbacks.run_warmup) {
        callbacks.run_warmup();
    }
    const auto base_frames = callbacks.capture_window ? callbacks.capture_window() : std::vector<FrameSample>{};
    TelemetrySummary current_baseline = TelemetryModel::Summarize(base_frames);
    std::vector<double> base_lows = {current_baseline.fps_1pct_low_avg};
    std::vector<double> base_p99s = {current_baseline.frametime_p99_ms};

    std::vector<std::string> kept_layers;
    for (const auto& step : layers) {
        BenchmarkScorecard sc;
        sc.run_id = build_id + "_" + step.layer_id;
        sc.deadlock_buildid = build_id;
        sc.mode = mode;
        sc.scenario_id = scenario_id;
        sc.warmup_discarded = true;
        sc.layers_tested = kept_layers;
        sc.layers_tested.push_back(step.layer_id);
        sc.baseline = current_baseline;
        sc.bottleneck_before = BottleneckClassifier::Classify(current_baseline, hw).code;

        if (!step.apply || !step.apply()) {
            sc.decision = BenchmarkDecision::Discarded;
            sc.decision_reason = "Falha ao aplicar camada; revertida por segurança.";
            results.push_back(std::move(sc));
            continue;
        }
        if (callbacks.run_warmup) {
            callbacks.run_warmup();
        }
        const auto cand_frames = callbacks.capture_window ? callbacks.capture_window() : std::vector<FrameSample>{};
        sc.candidate = TelemetryModel::Summarize(cand_frames);
        sc.thermal_invalidated = sc.baseline.thermal_limited || sc.candidate.thermal_limited;
        sc.delta = ComputeDelta(sc.baseline, sc.candidate, base_lows, base_p99s);
        sc.bottleneck_after = BottleneckClassifier::Classify(sc.candidate, hw).code;
        sc.decision = EvaluateGate(sc.baseline, sc.candidate, sc.delta, hw, &sc.decision_reason);

        // ABBA confirmation against thermal drift on critical/borderline layers that passed gate 1.
        if (sc.decision == BenchmarkDecision::Keep && step.critical_or_borderline && step.rollback) {
            step.rollback();
            const auto b2 = TelemetryModel::Summarize(callbacks.capture_window ? callbacks.capture_window() : std::vector<FrameSample>{});
            base_lows.push_back(b2.fps_1pct_low_avg);
            base_p99s.push_back(b2.frametime_p99_ms);
            step.apply();
            const auto a2 = TelemetryModel::Summarize(callbacks.capture_window ? callbacks.capture_window() : std::vector<FrameSample>{});
            const auto delta2 = ComputeDelta(b2, a2, base_lows, base_p99s);
            std::string reason2;
            const auto dec2 = EvaluateGate(b2, a2, delta2, hw, &reason2);
            sc.abba_verified = true;
            if (dec2 != BenchmarkDecision::Keep) {
                sc.decision = dec2;
                sc.decision_reason = "Confirmação ABBA reprovou camada: " + reason2;
            }
        }

        if (sc.decision == BenchmarkDecision::Keep) {
            kept_layers.push_back(step.layer_id);
            current_baseline = sc.candidate;
        } else if (step.rollback) {
            step.rollback();
        }

        results.push_back(std::move(sc));
    }

    return results;
}

std::string BenchmarkHarness::ScorecardToJson(const BenchmarkScorecard& sc) {
    json j;
    j["schema_version"] = 1;
    j["run_id"] = sc.run_id;
    j["deadlock_buildid"] = sc.deadlock_buildid;
    j["benchmark_mode"] = ToString(sc.mode);
    j["scenario_id"] = sc.scenario_id;
    j["warmup_discarded"] = sc.warmup_discarded;
    j["abba_verified"] = sc.abba_verified;
    j["thermal_invalidated"] = sc.thermal_invalidated;
    j["layers_tested"] = sc.layers_tested;
    j["baseline"] = SummaryToJson(sc.baseline);
    j["candidate"] = SummaryToJson(sc.candidate);
    j["delta"] = {
        {"fps_avg_pct", sc.delta.fps_avg_pct},
        {"fps_1pct_low_avg_pct", sc.delta.fps_1pct_low_avg_pct},
        {"fps_1pct_low_integral_pct", sc.delta.fps_1pct_low_integral_pct},
        {"fps_01pct_low_avg_pct", sc.delta.fps_01pct_low_avg_pct},
        {"frametime_p99_ms_diff", sc.delta.frametime_p99_ms_diff},
        {"vram_peak_mb_diff", sc.delta.vram_peak_mb_diff},
        {"noise_floor_1pct_low_pct", sc.delta.noise_floor_1pct_low_pct},
        {"effect_size_cohens_d", sc.delta.effect_size_cohens_d}
    };
    j["bottleneck_before"] = sc.bottleneck_before;
    j["bottleneck_after"] = sc.bottleneck_after;
    j["decision"] = ToString(sc.decision);
    j["decision_reason"] = sc.decision_reason;
    return j.dump(2) + "\n";
}

} // namespace opi

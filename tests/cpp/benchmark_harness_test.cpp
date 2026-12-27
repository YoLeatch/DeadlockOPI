#include "test_framework.hpp"
#include "opi/BenchmarkHarness.hpp"

namespace {
std::vector<opi::FrameSample> MakeSeries(double base_ms, double tail_ms, int count, bool thermal = false) {
    std::vector<opi::FrameSample> out;
    out.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        opi::FrameSample s;
        s.time_in_seconds = i * 0.02;
        s.frame_time_ms = (i % 50 == 0) ? tail_ms : base_ms;
        s.cpu_busy_ms = base_ms * 0.6;
        s.gpu_busy_ms = base_ms * 0.9;
        s.vram_used_mb = 2000.0;
        s.thermal_or_power_throttled = thermal;
        out.push_back(s);
    }
    return out;
}
} // namespace

TEST_CASE(FallbackSelectsModesInOrder) {
    REQUIRE_EQ(
        opi::ToString(opi::BenchmarkHarness::SelectAvailableMode([](opi::BenchmarkMode) { return true; })),
        std::string("replay_dem_auto"));
    REQUIRE_EQ(
        opi::ToString(opi::BenchmarkHarness::SelectAvailableMode([](opi::BenchmarkMode m) {
            return m != opi::BenchmarkMode::ReplayDemAuto;
        })),
        std::string("replay_dem_semi_assisted"));
    REQUIRE_EQ(
        opi::ToString(opi::BenchmarkHarness::SelectAvailableMode([](opi::BenchmarkMode) { return false; })),
        std::string("botmatch_6v6_fallback"));
}

TEST_CASE(AutoTuningKeepsRealGainWithAbbaAndRollsBackNoise) {
    opi::HardwareProfile hw;
    hw.dedicated_vram_mb = 4096;

    bool l1_active = false;
    bool l2_active = false;
    int l2_rollbacks = 0;
    int warmups = 0;

    std::vector<opi::BenchmarkLayerStep> steps = {
        {
            "L1_good", true,
            [&]() { l1_active = true; return true; },
            [&]() { l1_active = false; return true; }
        },
        {
            "L2_noise", false,
            [&]() { l2_active = true; return true; },
            [&]() { l2_active = false; ++l2_rollbacks; return true; }
        }
    };

    opi::BenchmarkRunnerCallbacks cbs;
    cbs.try_prepare_mode = [](opi::BenchmarkMode m) { return m == opi::BenchmarkMode::ReplayDemSemiAssisted; };
    cbs.run_warmup = [&]() { ++warmups; return true; };
    cbs.capture_window = [&]() {
        if (l1_active && !l2_active) {
            return MakeSeries(12.0, 22.0, 200);
        }
        if (l1_active && l2_active) {
            return MakeSeries(12.0, 21.8, 200); // tiny noise change
        }
        return MakeSeries(16.0, 38.0, 200); // baseline
    };

    const auto cards = opi::BenchmarkHarness::RunAutoTuning("26147187", "tf_6v6", hw, steps, cbs);
    REQUIRE_EQ(cards.size(), 2u);
    REQUIRE(warmups >= 3);
    REQUIRE_EQ(opi::ToString(cards[0].decision), std::string("KEEP"));
    REQUIRE(cards[0].abba_verified);
    REQUIRE_EQ(opi::ToString(cards[1].decision), std::string("DISCARDED"));
    REQUIRE_EQ(l2_rollbacks, 1);
    REQUIRE(l1_active);
    REQUIRE(!l2_active);
}

TEST_CASE(ThermalThrottlingInvalidatesRun) {
    opi::HardwareProfile hw;
    const auto base = opi::TelemetryModel::Summarize(MakeSeries(15.0, 30.0, 100, false));
    const auto hot = opi::TelemetryModel::Summarize(MakeSeries(11.0, 20.0, 100, true));
    const auto delta = opi::BenchmarkHarness::ComputeDelta(base, hot, {base.fps_1pct_low_avg}, {base.frametime_p99_ms});
    std::string reason;
    REQUIRE_EQ(
        opi::ToString(opi::BenchmarkHarness::EvaluateGate(base, hot, delta, hw, &reason)),
        std::string("INVALID_THERMAL"));
}

OPI_TEST_MAIN()

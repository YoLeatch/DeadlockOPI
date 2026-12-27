#include "test_framework.hpp"
#include "opi/BottleneckClassifier.hpp"
#include "opi/TelemetryModel.hpp"

TEST_CASE(ParsePresentMonCsvAndExcludeAltTab) {
    std::string csv =
        "TimeInSeconds,FrameTime,CPUBusy,CPUWait,GPUBusy,GPUWait,PresentMode,PresentRuntime,VRAMUsedMB,AltTab,MenuTransition\n";
    for (int i = 0; i < 98; ++i) {
        csv += std::to_string(i * 0.01) + ",10.0,6.0,4.0,9.2,0.8,Hardware: Independent Flip,DXGI,1800,0,0\n";
    }
    csv += "0.98,40.0,10.0,30.0,38.0,2.0,Hardware: Independent Flip,DXGI,1950,0,0\n";
    csv += "0.99,50.0,12.0,38.0,47.0,3.0,Hardware: Independent Flip,DXGI,2000,0,0\n";
    csv += "1.00,900.0,1.0,899.0,1.0,899.0,Composed: Flip,DXGI,2000,1,0\n"; // Alt-Tab excluded
    csv += "1.01,700.0,1.0,699.0,1.0,699.0,Composed: Flip,DXGI,2000,0,1\n"; // Menu > 500ms excluded

    std::string rt, err;
    const auto frames = opi::TelemetryModel::ParsePresentMonCsv(csv, &rt, &err);
    REQUIRE(err.empty());
    REQUIRE_EQ(rt, std::string("DXGI"));
    const auto sum = opi::TelemetryModel::Summarize(frames, rt);
    REQUIRE_EQ(sum.sample_frames, 100u);
    REQUIRE_EQ(sum.excluded_events_count, 2u);
    REQUIRE_NEAR(sum.fps_1pct_low_avg, 20.0, 0.5);
    REQUIRE(sum.fps_1pct_low_integral > 0.0);
    REQUIRE_EQ(sum.vram_peak_mb, 2000.0);
}

TEST_CASE(ClassifiesAllSevenBottleneckClasses) {
    opi::HardwareProfile hw;
    hw.dedicated_vram_mb = 4096;
    hw.refresh_rate_hz = 144;

    // 1. Thermal invalidator takes priority
    opi::TelemetrySummary s_therm;
    s_therm.thermal_limited = true;
    s_therm.vram_peak_mb = 4090;
    REQUIRE_EQ(opi::BottleneckClassifier::Classify(s_therm, hw).code, std::string("THERMAL_POWER_LIMITED"));

    // 2. Progressive UI-Decay (Min 5 -> Min 35 >= 1.25x)
    opi::TelemetrySummary s_decay;
    s_decay.frametime_median_ms = 12.0;
    s_decay.ui_decay_ratio_min35_over_min5 = 1.38;
    REQUIRE_EQ(opi::BottleneckClassifier::Classify(s_decay, hw).code, std::string("PROGRESSIVE_UI_DECAY"));

    // 3. GPU & VRAM bound
    opi::TelemetrySummary s_gv;
    s_gv.frametime_median_ms = 16.0;
    s_gv.gpu_busy_median_ms = 15.0;
    s_gv.cpu_busy_median_ms = 8.0;
    s_gv.vram_peak_mb = 3900.0;
    REQUIRE_EQ(opi::BottleneckClassifier::Classify(s_gv, hw).code, std::string("GPU_AND_VRAM_BOUND"));

    // 4. VRAM only
    opi::TelemetrySummary s_v;
    s_v.frametime_median_ms = 16.0;
    s_v.gpu_busy_median_ms = 9.0;
    s_v.cpu_busy_median_ms = 9.0;
    s_v.vram_peak_mb = 3800.0;
    REQUIRE_EQ(opi::BottleneckClassifier::Classify(s_v, hw).code, std::string("VRAM_BOUND"));

    // 5. GPU only
    opi::TelemetrySummary s_g;
    s_g.frametime_median_ms = 16.0;
    s_g.gpu_busy_median_ms = 15.2;
    s_g.cpu_busy_median_ms = 7.0;
    s_g.vram_peak_mb = 1800.0;
    REQUIRE_EQ(opi::BottleneckClassifier::Classify(s_g, hw).code, std::string("GPU_BOUND"));

    // 6. CPU bound (single-core pinning)
    opi::TelemetrySummary s_c;
    s_c.frametime_median_ms = 16.0;
    s_c.gpu_busy_median_ms = 8.0;
    s_c.cpu_busy_median_ms = 10.0;
    s_c.max_single_core_util_pct = 97.0;
    s_c.vram_peak_mb = 1800.0;
    REQUIRE_EQ(opi::BottleneckClassifier::Classify(s_c, hw).code, std::string("CPU_BOUND"));

    // 7. Stutter / Shader bound
    opi::TelemetrySummary s_st;
    s_st.frametime_median_ms = 10.0;
    s_st.frametime_p99_ms = 32.0;
    s_st.micro_stutter_count = 8;
    s_st.pso_compile_count = 12;
    s_st.gpu_busy_median_ms = 7.0;
    s_st.cpu_busy_median_ms = 6.0;
    REQUIRE_EQ(opi::BottleneckClassifier::Classify(s_st, hw).code, std::string("STUTTER_SHADER_BOUND"));

    // 8. Display / Cap bound
    opi::TelemetrySummary s_cap;
    s_cap.frametime_median_ms = 6.94;
    s_cap.frametime_p99_ms = 7.5;
    s_cap.gpu_busy_median_ms = 3.5;
    s_cap.cpu_busy_median_ms = 3.2;
    REQUIRE_EQ(opi::BottleneckClassifier::Classify(s_cap, hw, 144.0).code, std::string("DISPLAY_CAP_BOUND"));
}

OPI_TEST_MAIN()

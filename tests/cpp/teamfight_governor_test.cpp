#include "opi/TeamfightGovernor.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void Expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

} // namespace

int main() {
    // 1. Load preset from data/governor_presets.json
    opi::GovernorConfig cfg;
    std::string err;
    const std::string preset_path = std::string(OPI_DATA_DIR) + "/governor_presets.json";
    Expect(opi::TeamfightGovernor::LoadPresetConfig(preset_path, "perfil_c_6v6", &cfg, &err), err.c_str());
    Expect(!cfg.allow_frame_generation, "frame generation must stay disabled");

    opi::TeamfightGovernor gov(cfg);

    // 2. Calm lane stays L0
    opi::GovernorInput lane;
    lane.dt_ms = 50.0f;
    lane.frametime_ema_ms = 6.0f;
    lane.frametime_p99_2s_ms = 6.8f;
    lane.vram_used_mb = 2000;
    lane.vram_budget_mb = 6000;
    lane.session_minutes = 5.0f;
    auto out = gov.Step(lane);
    Expect(out.level == 0 && !out.frame_generation_enabled, "calm lane must stay L0");

    // 3. Heavy 6v6 spike escalates through L1 -> L2 -> L3 via fast attack (>= 120 ms each step)
    opi::GovernorInput fight = lane;
    fight.frametime_ema_ms = 12.0f;
    fight.frametime_p99_2s_ms = 18.0f;
    for (int i = 0; i < 12; ++i) {
        fight.dt_ms = 50.0f;
        out = gov.Step(fight);
    }
    Expect(out.level >= 2, "sustained 6v6 overload must escalate to L2+");

    // 4. Hysteresis & dwell anti-pumping: brief drop (< 2500 ms) MUST NOT drop level yet
    opi::GovernorInput calm = lane;
    calm.dt_ms = 500.0f;
    const uint8_t peak_level = out.level;
    out = gov.Step(calm);
    Expect(out.level == peak_level, "dwell timer must prevent immediate drop");

    // Sustained calm (> 2500 ms per step) drops smoothly back to L0
    for (int i = 0; i < 30; ++i) {
        calm.dt_ms = 500.0f;
        out = gov.Step(calm);
    }
    Expect(out.level == 0, "sustained calm must return to L0");

    // 5. Pause forces L0 immediately (even from L3)
    opi::GovernorInput vram_crit = lane;
    vram_crit.vram_used_mb = 5800; // > 94%
    vram_crit.vram_budget_mb = 6000;
    out = gov.Step(vram_crit);
    Expect(out.level == 3, "VRAM > 94% must jump immediately to L3");

    opi::GovernorInput paused = vram_crit;
    paused.has_game_context = true;
    paused.is_paused = true;
    out = gov.Step(paused);
    Expect(out.level == 0, "pause must force L0 immediately");

    // 6. Kill-switch forces L0 immediately
    out = gov.Step(vram_crit);
    Expect(out.level == 3, "VRAM > 94% returns L3");
    auto killed = vram_crit;
    killed.kill_switch_tripped = true;
    out = gov.Step(killed);
    Expect(out.level == 0 && out.target_render_scale == 1.0f && out.target_mip_lod_bias == 0.0f,
           "kill switch must force passthrough L0");

    // 7. Profile C 40-minute session drift elevates floor L0 -> L1 and recommends restart after match
    gov.Reset();
    opi::GovernorInput min5 = lane;
    min5.session_minutes = 5.0f;
    min5.frametime_ema_ms = 6.0f;
    min5.frametime_p99_2s_ms = 6.5f;
    (void)gov.Step(min5);

    opi::GovernorInput min40 = min5;
    min40.session_minutes = 40.0f;
    min40.frametime_ema_ms = 7.8f; // +30% drift (>= +20%)
    min40.frametime_p99_2s_ms = 8.2f;
    out = gov.Step(min40);
    Expect(out.min_floor_level == 1 && out.level >= 1 && out.recommend_restart_after_match,
           "40-min drift must raise floor to L1 and recommend restart");

    std::cout << "teamfight_governor_test: PASS\n";
    return 0;
}

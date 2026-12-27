#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace opi {

struct GovernorConfig {
    std::string profile_id = "perfil_c_6v6";
    float target_frametime_ms = 16.67f;
    float kp = 1.0f;
    float kd = 0.25f;
    float w_vram = 2.0f;
    float w_ctx = 0.35f;
    std::array<float, 3> rise_thresholds = {0.25f, 0.50f, 0.75f};
    float hysteresis_band = 0.15f;
    float attack_ms = 120.0f;
    float dwell_ms = 2500.0f;
    float emergency_ema_mult = 1.8f;
    int emergency_frames = 4;
    float emergency_vram_ratio = 0.94f;
    float drift_frametime_pct = 0.20f;
    float drift_vram_pct = 0.35f;
    bool allow_frame_generation = false; // Always false in competitive DeadlockOPI
};

struct GovernorInput {
    float dt_ms = 16.67f;
    float frametime_ema_ms = 0.0f;
    float frametime_p99_2s_ms = 0.0f;
    std::uint32_t vram_used_mb = 0;
    std::uint32_t vram_budget_mb = 0;
    float session_minutes = 0.0f;

    // Optional aggregate context (0 = render-only mode)
    bool has_game_context = false;
    std::uint8_t game_state = 7; // >= 7 active match
    bool is_paused = false;
    std::uint8_t heroes_in_combat_rad = 0;
    std::uint8_t active_ultimates = 0;
    std::uint8_t damage_events_per_sec = 0;

    bool kill_switch_tripped = false;
};

struct GovernorOutput {
    std::uint8_t level = 0;           // 0=L0 .. 3=L3
    std::uint8_t min_floor_level = 0; // 0 or 1 (raised by Profile C drift)
    float pressure = 0.0f;            // [0..1]
    float target_render_scale = 1.0f; // 1.00 / 0.90 / 0.80 / 0.67
    float target_mip_lod_bias = 0.0f; // 0.00 / 0.50 / 1.00 / 1.50
    std::uint32_t postfx_skip_mask = 0;
    std::uint32_t particle_budget_tier = 0;
    bool panorama_lite_mode = false;
    float cas_sharpness = 0.0f;
    bool recommend_restart_after_match = false;
    bool frame_generation_enabled = false; // Always false
};

class TeamfightGovernor {
public:
    explicit TeamfightGovernor(GovernorConfig config = {});

    void Reset();
    GovernorOutput Step(const GovernorInput& input);

    const GovernorConfig& Config() const { return config_; }
    std::uint8_t CurrentLevel() const { return current_level_; }
    std::uint8_t MinFloorLevel() const { return min_floor_level_; }

    static bool LoadPresetConfig(
        const std::filesystem::path& presets_json_path,
        std::string_view profile_id,
        GovernorConfig* out,
        std::string* out_error = nullptr);

private:
    static GovernorOutput BuildLevelOutput(
        std::uint8_t level,
        std::uint8_t min_floor,
        float pressure,
        bool recommend_restart);

    GovernorConfig config_{};
    std::uint8_t current_level_ = 0;
    std::uint8_t min_floor_level_ = 0;
    float prev_error_ = 0.0f;
    bool has_prev_error_ = false;
    float attack_accum_ms_ = 0.0f;
    float dwell_accum_ms_ = 0.0f;
    int emergency_streak_ = 0;
    bool has_lane_baseline_ = false;
    float lane_baseline_ms_ = 0.0f;
    float lane_baseline_vram_ratio_ = 0.0f;
    float last_drift_check_min_ = 0.0f;
    bool recommend_restart_ = false;
};

} // namespace opi

#include "opi/TeamfightGovernor.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <exception>
#include <fstream>
#include <sstream>

namespace opi {
namespace {

using json = nlohmann::json;

} // namespace

TeamfightGovernor::TeamfightGovernor(GovernorConfig config) : config_(std::move(config)) {
    config_.allow_frame_generation = false; // Inviolable competitive rule
}

void TeamfightGovernor::Reset() {
    current_level_ = 0;
    min_floor_level_ = 0;
    prev_error_ = 0.0f;
    has_prev_error_ = false;
    attack_accum_ms_ = 0.0f;
    dwell_accum_ms_ = 0.0f;
    emergency_streak_ = 0;
    has_lane_baseline_ = false;
    lane_baseline_ms_ = 0.0f;
    lane_baseline_vram_ratio_ = 0.0f;
    last_drift_check_min_ = 0.0f;
    recommend_restart_ = false;
}

GovernorOutput TeamfightGovernor::BuildLevelOutput(
    std::uint8_t level,
    std::uint8_t min_floor,
    float pressure,
    bool recommend_restart) {
    GovernorOutput out;
    out.level = level;
    out.min_floor_level = min_floor;
    out.pressure = pressure;
    out.recommend_restart_after_match = recommend_restart;
    out.frame_generation_enabled = false;

    switch (level) {
        case 0:
            out.target_render_scale = 1.00f;
            out.target_mip_lod_bias = 0.00f;
            out.postfx_skip_mask = 0x0u;
            out.particle_budget_tier = 0u;
            out.panorama_lite_mode = false;
            out.cas_sharpness = 0.00f;
            break;
        case 1:
            out.target_render_scale = 0.90f;
            out.target_mip_lod_bias = 0.50f;
            out.postfx_skip_mask = 0x1u;
            out.particle_budget_tier = 1u;
            out.panorama_lite_mode = false;
            out.cas_sharpness = 0.25f;
            break;
        case 2:
            out.target_render_scale = 0.80f;
            out.target_mip_lod_bias = 1.00f;
            out.postfx_skip_mask = 0x3u;
            out.particle_budget_tier = 2u;
            out.panorama_lite_mode = true;
            out.cas_sharpness = 0.35f;
            break;
        default:
            out.level = 3;
            out.target_render_scale = 0.67f;
            out.target_mip_lod_bias = 1.50f;
            out.postfx_skip_mask = 0x7u;
            out.particle_budget_tier = 3u;
            out.panorama_lite_mode = true;
            out.cas_sharpness = 0.45f;
            break;
    }
    return out;
}

GovernorOutput TeamfightGovernor::Step(const GovernorInput& input) {
    // Immediate passthrough when kill-switch tripped or match is paused / menu / pre-game.
    if (input.kill_switch_tripped) {
        current_level_ = 0;
        attack_accum_ms_ = 0.0f;
        dwell_accum_ms_ = 0.0f;
        emergency_streak_ = 0;
        return BuildLevelOutput(0, min_floor_level_, 0.0f, recommend_restart_);
    }

    if (input.has_game_context && (input.is_paused || input.game_state < 7)) {
        current_level_ = 0;
        attack_accum_ms_ = 0.0f;
        dwell_accum_ms_ = 0.0f;
        emergency_streak_ = 0;
        return BuildLevelOutput(0, min_floor_level_, 0.0f, recommend_restart_);
    }

    const float dt_ms = std::max(0.1f, input.dt_ms);
    const float target_ms = std::max(1.0f, config_.target_frametime_ms);
    const float p99 = input.frametime_p99_2s_ms > 0.0f ? input.frametime_p99_2s_ms : input.frametime_ema_ms;
    const float t_eff = 0.65f * p99 + 0.35f * input.frametime_ema_ms;
    const float err = (t_eff - target_ms) / target_ms;

    float d_err = 0.0f;
    if (has_prev_error_) {
        const float dt_sec = std::max(0.001f, dt_ms / 1000.0f);
        d_err = std::max(0.0f, (err - prev_error_) / dt_sec);
    }
    prev_error_ = err;
    has_prev_error_ = true;

    const float vram_ratio = (input.vram_budget_mb > 0u)
        ? static_cast<float>(input.vram_used_mb) / static_cast<float>(input.vram_budget_mb)
        : 0.0f;

    float c_fight = 0.0f;
    if (input.has_game_context && input.game_state >= 7 && !input.is_paused) {
        const float hero_term = 0.15f * static_cast<float>(std::max(0, static_cast<int>(input.heroes_in_combat_rad) - 2));
        const float ult_term = 0.25f * static_cast<float>(input.active_ultimates);
        const float dmg_term = 0.02f * static_cast<float>(input.damage_events_per_sec);
        c_fight = std::clamp(hero_term + ult_term + dmg_term, 0.0f, 1.0f);
    }

    const float raw_pressure =
        config_.kp * err +
        config_.kd * d_err +
        config_.w_vram * std::max(0.0f, vram_ratio - 0.80f) +
        config_.w_ctx * c_fight;
    const float pressure = std::clamp(raw_pressure, 0.0f, 1.0f);

    // Profile C session drift monitor (checked every 5 minutes in low-intensity lane regime).
    const bool is_lane_regime = (!input.has_game_context || input.heroes_in_combat_rad <= 2);
    if (is_lane_regime && input.frametime_ema_ms > 0.0f) {
        if (!has_lane_baseline_ && input.session_minutes >= 5.0f) {
            has_lane_baseline_ = true;
            lane_baseline_ms_ = input.frametime_ema_ms;
            lane_baseline_vram_ratio_ = vram_ratio;
            last_drift_check_min_ = input.session_minutes;
        } else if (has_lane_baseline_ && input.session_minutes - last_drift_check_min_ >= 5.0f) {
            last_drift_check_min_ = input.session_minutes;
            const bool ft_drifted = lane_baseline_ms_ > 0.0f &&
                (input.frametime_ema_ms - lane_baseline_ms_) / lane_baseline_ms_ >= config_.drift_frametime_pct;
            const bool vram_drifted = lane_baseline_vram_ratio_ > 0.01f &&
                (vram_ratio - lane_baseline_vram_ratio_) / lane_baseline_vram_ratio_ >= config_.drift_vram_pct;
            if (ft_drifted || vram_drifted) {
                min_floor_level_ = 1;
                recommend_restart_ = true;
            }
        }
    }

    // Emergency jumps bypass attack/dwell timers.
    if (vram_ratio >= config_.emergency_vram_ratio) {
        current_level_ = 3;
        attack_accum_ms_ = 0.0f;
        dwell_accum_ms_ = 0.0f;
        emergency_streak_ = 0;
        return BuildLevelOutput(current_level_, min_floor_level_, pressure, recommend_restart_);
    }

    if (input.frametime_ema_ms > config_.emergency_ema_mult * target_ms) {
        emergency_streak_++;
        if (emergency_streak_ >= config_.emergency_frames) {
            current_level_ = std::max<std::uint8_t>(current_level_, 2);
            if (vram_ratio >= 0.88f || pressure >= config_.rise_thresholds[2]) {
                current_level_ = 3;
            }
            attack_accum_ms_ = 0.0f;
            dwell_accum_ms_ = 0.0f;
            emergency_streak_ = 0;
            return BuildLevelOutput(current_level_, min_floor_level_, pressure, recommend_restart_);
        }
    } else {
        emergency_streak_ = 0;
    }

    dwell_accum_ms_ += dt_ms;

    // Enforce floor elevated by drift monitor.
    if (current_level_ < min_floor_level_) {
        current_level_ = min_floor_level_;
        dwell_accum_ms_ = 0.0f;
    }

    // Fast attack upward (<= 120 ms sustained pressure above threshold).
    if (current_level_ < 3 && pressure > config_.rise_thresholds[current_level_]) {
        attack_accum_ms_ += dt_ms;
        if (attack_accum_ms_ >= config_.attack_ms) {
            current_level_++;
            attack_accum_ms_ = 0.0f;
            dwell_accum_ms_ = 0.0f;
        }
        return BuildLevelOutput(current_level_, min_floor_level_, pressure, recommend_restart_);
    }
    attack_accum_ms_ = 0.0f;

    // Slow release downward (hysteresis band + minimum dwell time).
    if (current_level_ > min_floor_level_) {
        const float drop_threshold = config_.rise_thresholds[current_level_ - 1] - config_.hysteresis_band;
        if (pressure < drop_threshold && dwell_accum_ms_ >= config_.dwell_ms) {
            current_level_--;
            dwell_accum_ms_ = 0.0f;
        }
    }

    return BuildLevelOutput(current_level_, min_floor_level_, pressure, recommend_restart_);
}

bool TeamfightGovernor::LoadPresetConfig(
    const std::filesystem::path& presets_json_path,
    std::string_view profile_id,
    GovernorConfig* out,
    std::string* out_error) {
    if (!out) {
        if (out_error) *out_error = "Output pointer is null";
        return false;
    }
    std::ifstream ifs(presets_json_path);
    if (!ifs) {
        if (out_error) *out_error = "Failed to open governor presets: " + presets_json_path.string();
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    json root;
    try {
        root = json::parse(oss.str());
    } catch (const std::exception& ex) {
        if (out_error) *out_error = std::string("Invalid governor presets JSON: ") + ex.what();
        return false;
    }
    if (!root.is_object() || !root.contains("profiles") || !root["profiles"].is_array()) {
        if (out_error) *out_error = "governor_presets.json missing profiles array";
        return false;
    }
    for (const auto& p : root["profiles"]) {
        if (!p.is_object()) continue;
        if (p.value("profile_id", std::string()) != profile_id) continue;
        GovernorConfig cfg;
        cfg.profile_id = std::string(profile_id);
        cfg.target_frametime_ms = p.value("target_frametime_ms", 16.67f);
        cfg.kp = p.value("kp", 1.0f);
        cfg.kd = p.value("kd", 0.25f);
        cfg.w_vram = p.value("w_vram", 2.0f);
        cfg.w_ctx = p.value("w_ctx", 0.35f);
        if (p.contains("rise_thresholds") && p["rise_thresholds"].is_array() && p["rise_thresholds"].size() == 3) {
            cfg.rise_thresholds[0] = p["rise_thresholds"][0].get<float>();
            cfg.rise_thresholds[1] = p["rise_thresholds"][1].get<float>();
            cfg.rise_thresholds[2] = p["rise_thresholds"][2].get<float>();
        }
        cfg.hysteresis_band = p.value("hysteresis_band", 0.15f);
        cfg.attack_ms = p.value("attack_ms", 120.0f);
        cfg.dwell_ms = p.value("dwell_ms", 2500.0f);
        cfg.emergency_ema_mult = p.value("emergency_ema_mult", 1.8f);
        cfg.emergency_frames = p.value("emergency_frames", 4);
        cfg.emergency_vram_ratio = p.value("emergency_vram_ratio", 0.94f);
        cfg.drift_frametime_pct = p.value("drift_frametime_pct", 0.20f);
        cfg.drift_vram_pct = p.value("drift_vram_pct", 0.35f);
        cfg.allow_frame_generation = false; // Always enforced off
        *out = std::move(cfg);
        return true;
    }
    if (out_error) *out_error = "Governor profile not found: " + std::string(profile_id);
    return false;
}

} // namespace opi

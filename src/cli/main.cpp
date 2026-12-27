#include "opi/BottleneckClassifier.hpp"
#include "opi/KillSwitchGuard.hpp"
#include "opi/Kv1AstPatcher.hpp"
#include "opi/OpiOrchestrator.hpp"
#include "opi/PlatformAdapter.hpp"
#include "opi/PrivacySanitizer.hpp"
#include "opi/TeamfightGovernor.hpp"
#include "opi/TelemetryModel.hpp"
#include "opi/VpkSidecarClient.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>

namespace {

using json = nlohmann::json;

std::string GetArg(int argc, char** argv, std::string_view flag, std::string_view fallback = "") {
    for (int i = 1; i + 1 < argc; ++i) {
        if (flag == argv[i]) {
            return argv[i + 1];
        }
    }
    return std::string(fallback);
}

bool HasFlag(int argc, char** argv, std::string_view flag) {
    for (int i = 1; i < argc; ++i) {
        if (flag == argv[i]) return true;
    }
    return false;
}

void PrintUsage() {
    std::cout << "DeadlockOPI CLI (MIT - Tier 0/1/2/3)\n"
              << "Usage:\n"
              << "  opi_cli presets [--data <dir>]\n"
              << "  opi_cli inspect --steam <dir> [--data <dir>] [--state <dir>]\n"
              << "  opi_cli dry-run --steam <dir> --preset <id> [--data <dir>] [--state <dir>] [--account <id>] [--vpk-mip-k <0..2>]\n"
              << "  opi_cli apply   --steam <dir> --preset <id> [--data <dir>] [--state <dir>] [--account <id>] [--opi-addons] [--vpk-mip-k <0..2>]\n"
              << "  opi_cli vpk-plan --steam <dir> --vpk-profile <path> [--tool <path>] [--cache-dir <dir>] [--data <dir>] [--state <dir>] [--dry-run]\n"
              << "  opi_cli vk-preflight --steam <dir> [--layer-dir <dir>] [--account <id>] [--data <dir>] [--state <dir>] [--opt-in]\n"
              << "  opi_cli governor-sim [--profile <perfil_a_igpu|perfil_b_cpu|perfil_c_6v6>] [--data <dir>]\n"
              << "  opi_cli restore [--tx <id>] [--data <dir>] [--state <dir>]\n"
              << "  opi_cli status  --steam <dir> [--data <dir>] [--state <dir>]\n"
              << "  opi_cli analyze-csv <path.csv>\n"
              << "  opi_cli export-sanitized <scorecard.json>\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        PrintUsage();
        return 2;
    }

    const std::string cmd = argv[1];
    const std::filesystem::path data_dir = GetArg(argc, argv, "--data", "data");
    const std::filesystem::path state_dir = GetArg(argc, argv, "--state", ".opi_state");

    opi::PosixPlatformAdapter platform;

    if (cmd == "analyze-csv") {
        if (argc < 3) {
            std::cerr << "Missing CSV path\n";
            return 2;
        }
        const auto text = platform.ReadTextFile(argv[2]);
        if (!text) {
            std::cerr << "Failed to read CSV: " << argv[2] << "\n";
            return 1;
        }
        std::string runtime;
        std::string err;
        const auto frames = opi::TelemetryModel::ParsePresentMonCsv(*text, &runtime, &err);
        if (!err.empty()) {
            std::cerr << "CSV parse error: " << err << "\n";
            return 1;
        }
        const auto summary = opi::TelemetryModel::Summarize(frames, runtime);
        const auto diag = opi::BottleneckClassifier::Classify(summary, platform.ProbeHardware());
        json out = {
            {"runtime", summary.present_runtime},
            {"sample_frames", summary.sample_frames},
            {"excluded_events_count", summary.excluded_events_count},
            {"fps_avg", summary.fps_avg},
            {"fps_1pct_low_avg", summary.fps_1pct_low_avg},
            {"fps_1pct_low_integral", summary.fps_1pct_low_integral},
            {"fps_01pct_low_avg", summary.fps_01pct_low_avg},
            {"frametime_p99_ms", summary.frametime_p99_ms},
            {"cpu_busy_median_ms", summary.cpu_busy_median_ms},
            {"gpu_busy_median_ms", summary.gpu_busy_median_ms},
            {"vram_peak_mb", summary.vram_peak_mb},
            {"bottleneck_code", diag.code},
            {"summary_pt_br", diag.summary_pt_br},
            {"recommended_actions", diag.recommended_actions}
        };
        std::cout << out.dump(2) << "\n";
        return 0;
    }

    if (cmd == "export-sanitized") {
        if (argc < 3) {
            std::cerr << "Missing scorecard JSON path\n";
            return 2;
        }
        const auto text = platform.ReadTextFile(argv[2]);
        if (!text) {
            std::cerr << "Failed to read file: " << argv[2] << "\n";
            return 1;
        }
        const auto res = opi::PrivacySanitizer::SanitizeScorecardJson(*text);
        if (!res.ok) {
            std::cerr << "Sanitize failed: " << res.error << "\n";
            return 1;
        }
        std::cout << res.sanitized_json;
        return 0;
    }

    opi::OpiOrchestrator orch(platform, data_dir, state_dir);
    std::string init_err;
    if (!orch.Initialize(&init_err)) {
        std::cerr << "Init failed: " << init_err << "\n";
        return 1;
    }

    if (cmd == "presets") {
        json arr = json::array();
        for (const auto& p : orch.Presets()) {
            arr.push_back({
                {"id", p.id},
                {"name", p.name},
                {"description", p.description},
                {"target_profiles", p.target_profiles},
                {"convar_count", p.convars.size()}
            });
        }
        std::cout << arr.dump(2) << "\n";
        return 0;
    }

    const std::string steam_dir = GetArg(argc, argv, "--steam");

    if (cmd == "inspect") {
        if (steam_dir.empty()) {
            std::cerr << "Missing --steam <dir>\n";
            return 2;
        }
        const auto disc = orch.InspectSteam(steam_dir);
        if (!disc.ok) {
            std::cerr << "Inspect failed: " << disc.error << "\n";
            return 1;
        }
        json out = {
            {"app_id", disc.info.manifest.app_id},
            {"build_id", disc.info.manifest.build_id},
            {"state_flags", disc.info.manifest.state_flags},
            {"fully_installed", disc.info.manifest.IsFullyInstalled()},
            {"gameinfo_path", disc.info.gameinfo_path.string()},
            {"accounts", disc.info.steam_account_ids},
            {"catalog_build", orch.Catalog().GetBuildInfo().client_version},
            {"catalog_convars", orch.Catalog().Size()}
        };
        std::cout << out.dump(2) << "\n";
        return 0;
    }

    if (cmd == "dry-run" || cmd == "apply") {
        if (steam_dir.empty()) {
            std::cerr << "Missing --steam <dir>\n";
            return 2;
        }
        int vpk_k = 0;
        const std::string k_arg = GetArg(argc, argv, "--vpk-mip-k");
        if (!k_arg.empty()) {
            vpk_k = std::clamp(std::atoi(k_arg.c_str()), 0, 2);
        }
        opi::ApplyOptions opts;
        opts.preset_id = GetArg(argc, argv, "--preset", "competitivo");
        opts.account_id = GetArg(argc, argv, "--account");
        opts.dry_run = (cmd == "dry-run");
        opts.vpk_mip_strip_k = vpk_k;
        opts.manage_opi_addons_path = HasFlag(argc, argv, "--opi-addons") || (vpk_k > 0);
        const auto rep = orch.ApplyPreset(steam_dir, opts);
        json out = {
            {"ok", rep.ok},
            {"dry_run", rep.dry_run},
            {"tx_id", rep.tx_id},
            {"summary", rep.gameinfo_diff_summary},
            {"backend_flag", rep.backend.backend_flag},
            {"vpk_mip_strip_k", opts.vpk_mip_strip_k},
            {"manage_opi_addons_path", opts.manage_opi_addons_path},
            {"files_planned", rep.files_planned},
            {"rejected_count", rep.plan.rejected_entries.size()},
            {"warnings", rep.warnings},
            {"error", rep.error}
        };
        std::cout << out.dump(2) << "\n";
        return rep.ok ? 0 : 1;
    }

    if (cmd == "vpk-plan") {
        if (steam_dir.empty()) {
            std::cerr << "Missing --steam <dir>\n";
            return 2;
        }
        const std::string profile_path = GetArg(argc, argv, "--vpk-profile");
        if (profile_path.empty()) {
            std::cerr << "Missing --vpk-profile <path>\n";
            return 2;
        }
        const auto disc = orch.InspectSteam(steam_dir);
        if (!disc.ok) {
            std::cerr << "Inspect failed: " << disc.error << "\n";
            return 1;
        }
        std::string pgi_version;
        if (const auto gi_text = platform.ReadTextFile(disc.info.gameinfo_path)) {
            if (const auto parsed = opi::Kv1AstPatcher::Parse(*gi_text); parsed.ok) {
                if (const auto* root = parsed.doc.FindFirstRoot("GameInfo")) {
                    if (const auto* pgi = root->FindFirstChild("PGIVersion")) {
                        pgi_version = pgi->value;
                    }
                }
            }
        }
        const auto citadel_dir = disc.info.gameinfo_path.parent_path();
        opi::VpkBuildRequest req;
        req.tool_executable = GetArg(argc, argv, "--tool", "opi-vpk-tool");
        req.source_vpk_path = citadel_dir / "pak01_dir.vpk";
        req.output_dir = citadel_dir / "opi_addons";
        req.profile_path = profile_path;
        req.engine_facts_path = data_dir / "engine-facts.json";
        req.cache_dir = GetArg(argc, argv, "--cache-dir", (state_dir / "vpk_cache").string());
        req.steam_build_id = disc.info.manifest.build_id;
        req.gameinfo_pgi_version = pgi_version;
        req.dry_run = HasFlag(argc, argv, "--dry-run");

        json out = {
            {"tool", req.tool_executable.string()},
            {"args", opi::VpkSidecarClient::BuildArguments(req)},
            {"source_vpk", req.source_vpk_path.string()},
            {"output_dir", req.output_dir.string()},
            {"build_id", req.steam_build_id},
            {"pgi_version", req.gameinfo_pgi_version}
        };
        std::cout << out.dump(2) << "\n";
        return 0;
    }

    if (cmd == "vk-preflight") {
        if (steam_dir.empty()) {
            std::cerr << "Missing --steam <dir>\n";
            return 2;
        }
        const auto disc = orch.InspectSteam(steam_dir);
        if (!disc.ok) {
            std::cerr << "Inspect failed: " << disc.error << "\n";
            return 1;
        }
        const auto hw = platform.ProbeHardware();
        opi::PreFlightInput in;
        in.current_build_id = disc.info.manifest.build_id;
        in.manifest_build_id = disc.info.manifest.build_id;
        in.user_opted_in_tier3 = HasFlag(argc, argv, "--opt-in");
        in.layer_dir = GetArg(argc, argv, "--layer-dir", (state_dir / "vulkan_layer").string());
        in.gpu_vendor_id = hw.gpu_vendor_id;
        in.gpu_is_intel_arc = hw.is_intel_arc;
        in.consecutive_crashes_10m = opi::KillSwitchGuard::CountRecentCrashes(state_dir, platform, 0, 600);
        const auto bin_dir = disc.info.gameinfo_path.parent_path().parent_path() / "bin" / "win64";
        if (std::filesystem::exists(bin_dir)) {
            for (const auto& entry : std::filesystem::directory_iterator(bin_dir)) {
                if (entry.is_regular_file()) {
                    in.win64_dll_names.push_back(entry.path().filename().string());
                }
            }
        }
        const auto dec = opi::KillSwitchGuard::EvaluatePreFlight(in);
        json envs = json::object();
        for (const auto& [k, v] : dec.env_vars) {
            envs[k] = v;
        }
        json out = {
            {"mode", dec.mode == opi::Tier3Mode::BalancedVulkan ? "BALANCED_VULKAN" : "SAFE_MODE"},
            {"allowed_tier3", dec.allowed_tier3},
            {"shader_profile_invalidated", dec.shader_profile_invalidated},
            {"reasons", dec.reasons},
            {"env_vars", envs}
        };
        std::cout << out.dump(2) << "\n";
        return 0;
    }

    if (cmd == "governor-sim") {
        const std::string prof = GetArg(argc, argv, "--profile", "perfil_c_6v6");
        opi::GovernorConfig cfg;
        std::string gerr;
        if (!opi::TeamfightGovernor::LoadPresetConfig(data_dir / "governor_presets.json", prof, &cfg, &gerr)) {
            std::cerr << "Governor preset error: " << gerr << "\n";
            return 1;
        }
        opi::TeamfightGovernor gov(cfg);
        json steps = json::array();
        auto run_phase = [&](const char* label, int ticks, float dt_ms, float ema_ms, float p99_ms, uint32_t vram_mb, uint32_t budget_mb, float session_min, bool paused) {
            opi::GovernorOutput last{};
            for (int i = 0; i < ticks; ++i) {
                opi::GovernorInput inp;
                inp.dt_ms = dt_ms;
                inp.frametime_ema_ms = ema_ms;
                inp.frametime_p99_2s_ms = p99_ms;
                inp.vram_used_mb = vram_mb;
                inp.vram_budget_mb = budget_mb;
                inp.session_minutes = session_min;
                inp.has_game_context = paused;
                inp.is_paused = paused;
                last = gov.Step(inp);
            }
            steps.push_back({
                {"phase", label},
                {"level", last.level},
                {"min_floor", last.min_floor_level},
                {"render_scale", last.target_render_scale},
                {"mip_lod_bias", last.target_mip_lod_bias},
                {"recommend_restart", last.recommend_restart_after_match},
                {"frame_generation_enabled", last.frame_generation_enabled}
            });
        };
        run_phase("lane_min5", 5, 50.0f, cfg.target_frametime_ms * 0.85f, cfg.target_frametime_ms * 0.95f, 2000, 6000, 5.0f, false);
        run_phase("teamfight_6v6", 12, 50.0f, cfg.target_frametime_ms * 1.75f, cfg.target_frametime_ms * 2.50f, 4900, 6000, 12.0f, false);
        run_phase("paused", 1, 50.0f, cfg.target_frametime_ms * 1.75f, cfg.target_frametime_ms * 2.50f, 4900, 6000, 13.0f, true);
        run_phase("lane_drift_min40", 5, 50.0f, cfg.target_frametime_ms * 1.10f, cfg.target_frametime_ms * 1.25f, 3800, 6000, 40.0f, false);
        std::cout << json({{"profile_id", prof}, {"phases", steps}}).dump(2) << "\n";
        return 0;
    }

    if (cmd == "restore") {
        const auto res = orch.RestoreVanilla(GetArg(argc, argv, "--tx"));
        json out = {
            {"ok", res.ok},
            {"tx_id", res.manifest.tx_id},
            {"state", opi::ToString(res.manifest.state)},
            {"error", res.error}
        };
        std::cout << out.dump(2) << "\n";
        return res.ok ? 0 : 1;
    }

    if (cmd == "status") {
        if (steam_dir.empty()) {
            std::cerr << "Missing --steam <dir>\n";
            return 2;
        }
        const auto st = orch.CheckStatus(steam_dir);
        if (!st) {
            std::cout << json({{"status", "NO_ACTIVE_SNAPSHOT"}}).dump(2) << "\n";
            return 0;
        }
        json out = {
            {"status", opi::ToString(st->status)},
            {"changed_roles", st->changed_roles},
            {"detail", st->detail}
        };
        std::cout << out.dump(2) << "\n";
        return 0;
    }

    PrintUsage();
    return 2;
}

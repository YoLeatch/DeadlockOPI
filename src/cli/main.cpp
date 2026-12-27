#include "opi/BottleneckClassifier.hpp"
#include "opi/OpiOrchestrator.hpp"
#include "opi/PlatformAdapter.hpp"
#include "opi/PrivacySanitizer.hpp"
#include "opi/TelemetryModel.hpp"

#include <nlohmann/json.hpp>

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
    std::cout << "DeadlockOPI CLI (MIT - Tier 0/1 Zero-Injection)\n"
              << "Usage:\n"
              << "  opi_cli presets [--data <dir>]\n"
              << "  opi_cli inspect --steam <dir> [--data <dir>] [--state <dir>]\n"
              << "  opi_cli dry-run --steam <dir> --preset <id> [--data <dir>] [--state <dir>] [--account <id>]\n"
              << "  opi_cli apply   --steam <dir> --preset <id> [--data <dir>] [--state <dir>] [--account <id>] [--opi-addons]\n"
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
        opi::ApplyOptions opts;
        opts.preset_id = GetArg(argc, argv, "--preset", "competitivo");
        opts.account_id = GetArg(argc, argv, "--account");
        opts.dry_run = (cmd == "dry-run");
        opts.manage_opi_addons_path = HasFlag(argc, argv, "--opi-addons");
        const auto rep = orch.ApplyPreset(steam_dir, opts);
        json out = {
            {"ok", rep.ok},
            {"dry_run", rep.dry_run},
            {"tx_id", rep.tx_id},
            {"summary", rep.gameinfo_diff_summary},
            {"backend_flag", rep.backend.backend_flag},
            {"files_planned", rep.files_planned},
            {"rejected_count", rep.plan.rejected_entries.size()},
            {"warnings", rep.warnings},
            {"error", rep.error}
        };
        std::cout << out.dump(2) << "\n";
        return rep.ok ? 0 : 1;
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

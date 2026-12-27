#include "opi/OpiOrchestrator.hpp"
#include "opi/Kv1AstPatcher.hpp"
#include "opi/Sha256.hpp"

#include <sstream>

namespace opi {

OpiOrchestrator::OpiOrchestrator(
    IPlatformAdapter& platform,
    std::filesystem::path data_dir,
    std::filesystem::path state_dir)
    : platform_(platform),
      data_dir_(std::move(data_dir)),
      state_dir_(std::move(state_dir)),
      snapshots_(state_dir_, platform_) {}

bool OpiOrchestrator::Initialize(std::string* out_error) {
    const auto rec = snapshots_.RecoverIncompleteTransactions();
    if (!rec.ok && out_error) {
        *out_error = rec.error;
    }
    if (!catalog_.LoadFromFiles(
            data_dir_ / "convar_catalog.json",
            data_dir_ / "fairplay_policy.json",
            out_error)) {
        return false;
    }
    presets_ = ConVarCatalog::LoadPresetsFromDirectory(data_dir_ / "presets");
    if (presets_.empty()) {
        if (out_error) *out_error = "No presets loaded from " + (data_dir_ / "presets").string();
        return false;
    }
    return true;
}

const PresetDefinition* OpiOrchestrator::FindPreset(std::string_view id) const {
    for (const auto& p : presets_) {
        if (p.id == id) {
            return &p;
        }
    }
    return nullptr;
}

SteamDiscoveryResult OpiOrchestrator::InspectSteam(const std::filesystem::path& steam_root) const {
    const auto accounts = platform_.ListDirectories(steam_root / "userdata");
    return SteamDiscovery::Discover(steam_root, accounts);
}

ApplyReport OpiOrchestrator::ApplyPreset(
    const std::filesystem::path& steam_root,
    const ApplyOptions& options) {
    ApplyReport report;
    report.dry_run = options.dry_run;

    const auto disc = InspectSteam(steam_root);
    if (!disc.ok) {
        report.error = disc.error;
        return report;
    }

    const HardwareProfile hw = platform_.ProbeHardware();
    report.recommendation = ClassifyAndRecommend(hw);
    report.backend = BackendSelector::Select(hw, options.crash_hints, catalog_.GetPolicy().disallowed_third_party_tools);

    const std::string chosen_id = options.preset_id.empty() ? report.recommendation.recommended_preset : options.preset_id;
    const PresetDefinition* preset = FindPreset(chosen_id);
    if (!preset) {
        report.error = "Preset not found: " + chosen_id;
        return report;
    }

    report.plan = catalog_.ResolvePreset(*preset, hw, options.vpk_mip_strip_k);
    report.warnings = report.plan.warnings;

    // Ensure backend decision drives launch options.
    std::vector<std::string> launch_flags = report.plan.launch_options;
    bool has_backend = false;
    for (auto& f : launch_flags) {
        if (f == "-dx11" || f == "-vulkan") {
            f = report.backend.backend_flag;
            has_backend = true;
            break;
        }
    }
    if (!has_backend) {
        launch_flags.push_back(report.backend.backend_flag);
    }
    report.plan.launch_options = launch_flags;

    const auto current_gi = platform_.ReadTextFile(disc.info.gameinfo_path);
    if (!current_gi) {
        report.error = "Failed to read gameinfo.gi at " + disc.info.gameinfo_path.string();
        return report;
    }

    // Extract stock PGIVersion from target gameinfo.gi without touching it.
    std::string pgi_version;
    if (const auto parsed_gi = Kv1AstPatcher::Parse(*current_gi); parsed_gi.ok) {
        if (const auto* root = parsed_gi.doc.FindFirstRoot("GameInfo")) {
            if (const auto* pgi = root->FindFirstChild("PGIVersion")) {
                pgi_version = pgi->value;
            }
        }
    }

    Kv1MergeOptions merge_opts;
    merge_opts.protected_sections = catalog_.GetPolicy().unverified_pgi_sections;
    merge_opts.protected_root_keys = catalog_.GetPolicy().protected_root_keys;
    merge_opts.protected_filesystem_keys = catalog_.GetPolicy().protected_filesystem_keys;
    merge_opts.restore_usrlocal_if_missing = false;
    if (options.manage_opi_addons_path) {
        merge_opts.managed_search_paths.push_back("citadel/opi_addons");
    }

    // Use prior backup blob as base if available for true 3-way merge.
    std::string base_gi = *current_gi;
    if (const auto latest = snapshots_.LoadLatestCommitted()) {
        for (const auto& f : latest->files) {
            if (f.role == "gameinfo.gi" && !f.backup_blob.empty()) {
                if (const auto b = platform_.ReadTextFile(state_dir_ / f.backup_blob)) {
                    base_gi = *b;
                }
            }
        }
    }

    const auto gi_merged = Kv1AstPatcher::ThreeWayMergeGameInfo(
        base_gi, *current_gi, report.plan.gameinfo_convars, merge_opts);
    if (!gi_merged.ok) {
        report.error = gi_merged.error;
        return report;
    }
    for (const auto& w : gi_merged.warnings) report.warnings.push_back(w);

    std::vector<PlannedFileWrite> writes;
    writes.push_back({"gameinfo.gi", disc.info.gameinfo_path, gi_merged.content});
    report.files_planned.push_back(disc.info.gameinfo_path.string());

    std::string account = options.account_id;
    if (account.empty() && !disc.info.steam_account_ids.empty()) {
        account = disc.info.steam_account_ids.front();
    }
    if (!account.empty()) {
        const auto cfg_dir = SteamDiscovery::UserLocalCfgDir(steam_root, account);
        const auto vtxt_path = cfg_dir / "video.txt";
        const auto mcfg_path = cfg_dir / "machine_convars.vcfg";

        const auto cur_vtxt = platform_.ReadTextFile(vtxt_path).value_or("");
        const auto vtxt_merged = Kv1AstPatcher::PatchVideoTxt(cur_vtxt, report.plan.video_settings);
        if (!vtxt_merged.ok) {
            report.error = vtxt_merged.error;
            return report;
        }
        writes.push_back({"video.txt", vtxt_path, vtxt_merged.content});
        report.files_planned.push_back(vtxt_path.string());

        const auto cur_mcfg = platform_.ReadTextFile(mcfg_path).value_or("");
        const auto mcfg_merged = Kv1AstPatcher::PatchMachineConVars(cur_mcfg, report.plan.machine_convars);
        if (!mcfg_merged.ok) {
            report.error = mcfg_merged.error;
            return report;
        }
        writes.push_back({"machine_convars.vcfg", mcfg_path, mcfg_merged.content});
        report.files_planned.push_back(mcfg_path.string());

        if (options.apply_launch_options) {
            const auto lcfg_path = SteamDiscovery::LocalConfigVdfPath(steam_root, account);
            if (const auto cur_lcfg = platform_.ReadTextFile(lcfg_path)) {
                const auto lcfg_merged = Kv1AstPatcher::PatchLocalConfigLaunchOptions(
                    *cur_lcfg,
                    kDeadlockAppId,
                    report.plan.launch_options,
                    catalog_.GetPolicy().placebo_dead_flags);
                if (!lcfg_merged.ok) {
                    report.error = lcfg_merged.error;
                    return report;
                }
                writes.push_back({"localconfig.vdf", lcfg_path, lcfg_merged.content});
                report.files_planned.push_back(lcfg_path.string());
            }
        }
    }

    std::ostringstream diff;
    diff << "preset=" << preset->id
         << " buildid=" << disc.info.manifest.build_id
         << " gameinfo_convars=" << gi_merged.applied_keys.size()
         << " machine_convars=" << report.plan.machine_convars.size()
         << " video_settings=" << report.plan.video_settings.size()
         << " rejected=" << report.plan.rejected_entries.size()
         << " backend=" << report.backend.backend_flag;
    report.gameinfo_diff_summary = diff.str();

    if (options.dry_run) {
        report.ok = true;
        return report;
    }

    const bool touches_localconfig = options.apply_launch_options && !account.empty() &&
                                     platform_.FileExists(SteamDiscovery::LocalConfigVdfPath(steam_root, account));
    const auto tx = snapshots_.Commit(
        "preset_" + preset->id,
        disc.info.manifest,
        pgi_version,
        writes,
        touches_localconfig,
        60);
    if (!tx.ok) {
        report.error = tx.error;
        return report;
    }
    report.ok = true;
    report.tx_id = tx.manifest.tx_id;
    return report;
}

TxResult OpiOrchestrator::RestoreVanilla(const std::string& tx_id) {
    return snapshots_.RestoreVanilla(tx_id);
}

std::optional<DriftReport> OpiOrchestrator::CheckStatus(const std::filesystem::path& steam_root) const {
    const auto latest = snapshots_.LoadLatestCommitted();
    if (!latest) {
        return std::nullopt;
    }
    const auto disc = InspectSteam(steam_root);
    if (!disc.ok) {
        return std::nullopt;
    }
    std::map<std::string, std::string> hashes;
    for (const auto& f : latest->files) {
        if (const auto bytes = platform_.ReadBinaryFile(f.path)) {
            hashes[f.role] = Sha256Hex(*bytes);
        }
    }
    return snapshots_.DetectDriftOrPatch(*latest, disc.info.manifest, hashes, false);
}

} // namespace opi

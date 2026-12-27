#pragma once

#include "opi/BackendSelector.hpp"
#include "opi/ConVarCatalog.hpp"
#include "opi/CpuTopologyPlanner.hpp"
#include "opi/HardwareProfile.hpp"
#include "opi/PlatformAdapter.hpp"
#include "opi/SnapshotTx.hpp"
#include "opi/SteamDiscovery.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace opi {

struct ApplyOptions {
    std::string preset_id;
    std::string account_id;
    bool apply_launch_options = true;
    bool manage_opi_addons_path = false;
    int vpk_mip_strip_k = 0;
    bool dry_run = false;
    CrashHints crash_hints;
};

struct ApplyReport {
    bool ok = false;
    bool dry_run = false;
    std::string tx_id;
    ResolvedConfigPlan plan;
    BackendDecision backend;
    HardwareRecommendation recommendation;
    std::vector<std::string> files_planned;
    std::vector<std::string> warnings;
    std::string gameinfo_diff_summary;
    std::string error;
};

class OpiOrchestrator {
public:
    OpiOrchestrator(
        IPlatformAdapter& platform,
        std::filesystem::path data_dir,
        std::filesystem::path state_dir);

    bool Initialize(std::string* out_error = nullptr);

    const ConVarCatalog& Catalog() const { return catalog_; }
    const std::vector<PresetDefinition>& Presets() const { return presets_; }
    const PresetDefinition* FindPreset(std::string_view id) const;

    SteamDiscoveryResult InspectSteam(const std::filesystem::path& steam_root) const;

    ApplyReport ApplyPreset(
        const std::filesystem::path& steam_root,
        const ApplyOptions& options);

    TxResult RestoreVanilla(const std::string& tx_id = "");
    std::optional<DriftReport> CheckStatus(const std::filesystem::path& steam_root) const;

private:
    IPlatformAdapter& platform_;
    std::filesystem::path data_dir_;
    std::filesystem::path state_dir_;
    ConVarCatalog catalog_;
    std::vector<PresetDefinition> presets_;
    SnapshotTx snapshots_;
};

} // namespace opi

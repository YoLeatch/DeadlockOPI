#pragma once

#include "opi/PlatformAdapter.hpp"
#include "opi/SteamDiscovery.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace opi {

enum class TxState {
    Clean,
    Pending,
    Staged,
    Committed,
    RolledBack,
    PatchDetected,
    UserDrift,
    DmmConflict,
    Quarantined,
    FailedSafe
};

struct SnapshotFileEntry {
    std::string role;          // "gameinfo.gi", "video.txt", "machine_convars.vcfg", "localconfig.vdf"
    std::filesystem::path path;
    bool existed_before = false;
    std::string sha256_before;
    std::string sha256_after;
    std::string backup_blob;   // relative to state_dir: "blobs/<sha256>.bak"
    std::uint64_t size_after = 0;
};

struct SnapshotManifest {
    std::string tx_id;
    std::string label;
    TxState state = TxState::Clean;
    std::string created_at_utc;
    std::string steam_buildid;
    std::string steam_last_updated;
    std::string stock_pgi_version;
    std::vector<SnapshotFileEntry> files;
};

struct PlannedFileWrite {
    std::string role;
    std::filesystem::path path;
    std::string content;
};

struct DriftReport {
    TxState status = TxState::Clean;
    std::vector<std::string> changed_roles;
    std::string detail;
};

struct TxResult {
    bool ok = false;
    SnapshotManifest manifest;
    std::string error;
};

std::string ToString(TxState state);
TxState ParseTxState(std::string_view text);

class SnapshotTx {
public:
    SnapshotTx(std::filesystem::path state_dir, IPlatformAdapter& platform);

    TxResult Commit(
        const std::string& label,
        const AppManifestInfo& app_manifest,
        const std::string& stock_pgi_version,
        const std::vector<PlannedFileWrite>& writes,
        bool require_steam_closed = false,
        int steam_shutdown_timeout_s = 60);

    TxResult RestoreVanilla(const std::string& tx_id);
    TxResult RecoverIncompleteTransactions();

    std::vector<SnapshotManifest> ListSnapshots() const;
    std::optional<SnapshotManifest> LoadManifest(const std::string& tx_id) const;
    std::optional<SnapshotManifest> LoadLatestCommitted() const;

    DriftReport DetectDriftOrPatch(
        const SnapshotManifest& manifest,
        const AppManifestInfo& current_manifest,
        const std::map<std::string, std::string>& current_disk_hashes,
        bool external_search_paths_changed = false) const;

private:
    std::filesystem::path JournalPath() const;
    std::filesystem::path BlobsDir() const;
    std::filesystem::path SnapshotsDir() const;
    std::filesystem::path ManifestPath(const std::string& tx_id) const;

    IoResult SaveJournal(const SnapshotManifest& manifest);
    void ClearJournal();
    IoResult SaveManifest(const SnapshotManifest& manifest);
    IoResult RestoreFromEntries(const std::vector<SnapshotFileEntry>& entries);

    std::filesystem::path state_dir_;
    IPlatformAdapter& platform_;
};

} // namespace opi

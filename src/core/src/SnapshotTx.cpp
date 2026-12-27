#include "opi/SnapshotTx.hpp"
#include "opi/Sha256.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>

namespace opi {
namespace {

using json = nlohmann::json;

std::string MakeTxId(const std::string& utc_iso, const std::string& label) {
    std::string cleaned;
    for (char c : utc_iso) {
        if (c == ':' || c == '-') cleaned.push_back('_');
        else cleaned.push_back(c);
    }
    std::string tag;
    for (char c : label) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            tag.push_back(c);
        } else if (c == ' ' || c == '_' || c == '-') {
            tag.push_back('_');
        }
    }
    if (tag.size() > 24) tag.resize(24);
    if (tag.empty()) tag = "tx";
    return "snap_" + cleaned + "_" + tag;
}

json ManifestToJson(const SnapshotManifest& m) {
    json j;
    j["schema_version"] = 1;
    j["tx_id"] = m.tx_id;
    j["label"] = m.label;
    j["tx_state"] = ToString(m.state);
    j["created_at_utc"] = m.created_at_utc;
    j["steam_buildid"] = m.steam_buildid;
    j["steam_last_updated"] = m.steam_last_updated;
    j["stock_pgi_version"] = m.stock_pgi_version;
    j["files"] = json::array();
    for (const auto& f : m.files) {
        j["files"].push_back({
            {"role", f.role},
            {"path", f.path.string()},
            {"existed_before", f.existed_before},
            {"sha256_before", f.sha256_before},
            {"sha256_after", f.sha256_after},
            {"backup_blob", f.backup_blob},
            {"size_after", f.size_after}
        });
    }
    return j;
}

std::optional<SnapshotManifest> ManifestFromJson(std::string_view text) {
    try {
        const json j = json::parse(text.begin(), text.end());
        SnapshotManifest m;
        m.tx_id = j.at("tx_id").get<std::string>();
        m.label = j.value("label", "");
        m.state = ParseTxState(j.value("tx_state", "CLEAN"));
        m.created_at_utc = j.value("created_at_utc", "");
        m.steam_buildid = j.value("steam_buildid", "");
        m.steam_last_updated = j.value("steam_last_updated", "");
        m.stock_pgi_version = j.value("stock_pgi_version", "");
        if (j.contains("files") && j["files"].is_array()) {
            for (const auto& f : j["files"]) {
                SnapshotFileEntry e;
                e.role = f.value("role", "");
                e.path = f.value("path", "");
                e.existed_before = f.value("existed_before", false);
                e.sha256_before = f.value("sha256_before", "");
                e.sha256_after = f.value("sha256_after", "");
                e.backup_blob = f.value("backup_blob", "");
                e.size_after = f.value("size_after", 0ull);
                m.files.push_back(std::move(e));
            }
        }
        return m;
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace

std::string ToString(TxState state) {
    switch (state) {
        case TxState::Clean: return "CLEAN";
        case TxState::Pending: return "PENDING";
        case TxState::Staged: return "STAGED";
        case TxState::Committed: return "COMMITTED";
        case TxState::RolledBack: return "ROLLED_BACK";
        case TxState::PatchDetected: return "PATCH_DETECTED";
        case TxState::UserDrift: return "USER_DRIFT";
        case TxState::DmmConflict: return "DMM_CONFLICT";
        case TxState::Quarantined: return "QUARANTINED";
        case TxState::FailedSafe: return "FAILED_SAFE";
    }
    return "CLEAN";
}

TxState ParseTxState(std::string_view text) {
    if (text == "PENDING") return TxState::Pending;
    if (text == "STAGED") return TxState::Staged;
    if (text == "COMMITTED") return TxState::Committed;
    if (text == "ROLLED_BACK") return TxState::RolledBack;
    if (text == "PATCH_DETECTED") return TxState::PatchDetected;
    if (text == "USER_DRIFT") return TxState::UserDrift;
    if (text == "DMM_CONFLICT") return TxState::DmmConflict;
    if (text == "QUARANTINED") return TxState::Quarantined;
    if (text == "FAILED_SAFE") return TxState::FailedSafe;
    return TxState::Clean;
}

SnapshotTx::SnapshotTx(std::filesystem::path state_dir, IPlatformAdapter& platform)
    : state_dir_(std::move(state_dir)), platform_(platform) {}

std::filesystem::path SnapshotTx::JournalPath() const {
    return state_dir_ / "journal.json";
}

std::filesystem::path SnapshotTx::BlobsDir() const {
    return state_dir_ / "blobs";
}

std::filesystem::path SnapshotTx::SnapshotsDir() const {
    return state_dir_ / "snapshots";
}

std::filesystem::path SnapshotTx::ManifestPath(const std::string& tx_id) const {
    return SnapshotsDir() / tx_id / "manifest.json";
}

IoResult SnapshotTx::SaveJournal(const SnapshotManifest& manifest) {
    return platform_.WriteTextFileAtomic(JournalPath(), ManifestToJson(manifest).dump(2) + "\n");
}

void SnapshotTx::ClearJournal() {
    std::error_code ec;
    std::filesystem::remove(JournalPath(), ec);
}

IoResult SnapshotTx::SaveManifest(const SnapshotManifest& manifest) {
    return platform_.WriteTextFileAtomic(ManifestPath(manifest.tx_id), ManifestToJson(manifest).dump(2) + "\n");
}

IoResult SnapshotTx::RestoreFromEntries(const std::vector<SnapshotFileEntry>& entries) {
    std::string combined_err;
    for (const auto& e : entries) {
        if (e.existed_before && !e.backup_blob.empty()) {
            const auto blob = platform_.ReadBinaryFile(state_dir_ / e.backup_blob);
            if (!blob) {
                combined_err += "Missing backup blob for " + e.role + "; ";
                continue;
            }
            const std::string check = Sha256Hex(*blob);
            if (!e.sha256_before.empty() && check != e.sha256_before) {
                combined_err += "Backup blob SHA-256 mismatch for " + e.role + "; ";
                continue;
            }
            const auto wr = platform_.WriteFileAtomic(e.path, *blob);
            if (!wr.ok) {
                combined_err += "Failed restoring " + e.role + ": " + wr.error + "; ";
            }
        } else if (!e.existed_before) {
            std::error_code ec;
            if (platform_.FileExists(e.path)) {
                std::filesystem::remove(e.path, ec);
                if (ec) {
                    combined_err += "Failed removing created file " + e.role + ": " + ec.message() + "; ";
                }
            }
        }
    }
    if (!combined_err.empty()) {
        return {false, combined_err};
    }
    return {true, {}};
}

TxResult SnapshotTx::Commit(
    const std::string& label,
    const AppManifestInfo& app_manifest,
    const std::string& stock_pgi_version,
    const std::vector<PlannedFileWrite>& writes,
    bool require_steam_closed,
    int steam_shutdown_timeout_s) {
    TxResult res;

    if (!app_manifest.IsFullyInstalled()) {
        res.error = "Deadlock StateFlags != 4 (atualização/validação pendente no Steam). Escrita bloqueada.";
        res.manifest.state = TxState::FailedSafe;
        return res;
    }

    if (platform_.IsDeadlockRunning()) {
        res.error = "deadlock.exe está em execução. Feche o jogo antes de aplicar alterações.";
        res.manifest.state = TxState::FailedSafe;
        return res;
    }

    if (require_steam_closed && platform_.IsSteamRunning()) {
        const auto sd = platform_.ShutdownSteamGraceful(steam_shutdown_timeout_s);
        if (!sd.ok) {
            res.error = "Steam recusou fechar graciosamente: " + sd.error;
            res.manifest.state = TxState::FailedSafe;
            return res;
        }
    }

    const std::string now = platform_.CurrentUtcTimestampIso();
    SnapshotManifest m;
    m.tx_id = MakeTxId(now, label);
    // Avoid collision when committing twice within the same second.
    int suffix = 1;
    while (platform_.FileExists(ManifestPath(m.tx_id))) {
        m.tx_id = MakeTxId(now, label) + "_" + std::to_string(suffix++);
    }
    m.label = label;
    m.state = TxState::Pending;
    m.created_at_utc = now;
    m.steam_buildid = app_manifest.build_id;
    m.steam_last_updated = app_manifest.last_updated;
    m.stock_pgi_version = stock_pgi_version;

    // Step 1: WAL PENDING
    if (const auto jr = SaveJournal(m); !jr.ok) {
        res.error = "Failed to write WAL journal: " + jr.error;
        res.manifest = m;
        return res;
    }

    // Step 2: Backup existing files into content-addressed blobs/ -> STAGED
    for (const auto& w : writes) {
        SnapshotFileEntry entry;
        entry.role = w.role;
        entry.path = w.path;
        entry.existed_before = platform_.FileExists(w.path);
        entry.sha256_after = Sha256Hex(w.content);
        entry.size_after = static_cast<std::uint64_t>(w.content.size());

        if (entry.existed_before) {
            const auto existing_bytes = platform_.ReadBinaryFile(w.path);
            if (!existing_bytes) {
                m.state = TxState::FailedSafe;
                SaveManifest(m);
                ClearJournal();
                res.manifest = m;
                res.error = "Failed to backup existing file: " + w.path.string();
                return res;
            }
            entry.sha256_before = Sha256Hex(*existing_bytes);
            entry.backup_blob = "blobs/" + entry.sha256_before + ".bak";
            const auto blob_path = state_dir_ / entry.backup_blob;
            if (!platform_.FileExists(blob_path)) {
                const auto br = platform_.WriteFileAtomic(blob_path, *existing_bytes);
                if (!br.ok) {
                    m.state = TxState::FailedSafe;
                    SaveManifest(m);
                    ClearJournal();
                    res.manifest = m;
                    res.error = "Failed storing backup blob: " + br.error;
                    return res;
                }
            }
        }
        m.files.push_back(std::move(entry));
    }

    m.state = TxState::Staged;
    if (const auto jr = SaveJournal(m); !jr.ok) {
        m.state = TxState::FailedSafe;
        ClearJournal();
        res.manifest = m;
        res.error = "Failed to update WAL journal to STAGED: " + jr.error;
        return res;
    }

    // Step 3: Atomic writes + SHA-256 verification. On any error, rollback all previously written files.
    std::vector<SnapshotFileEntry> written_so_far;
    for (std::size_t i = 0; i < writes.size(); ++i) {
        const auto& w = writes[i];
        const auto& e = m.files[i];
        const auto wr = platform_.WriteTextFileAtomic(w.path, w.content);
        bool verified = wr.ok;
        std::string fail_reason = wr.error;

        if (verified) {
            const auto check_bytes = platform_.ReadBinaryFile(w.path);
            if (!check_bytes || Sha256Hex(*check_bytes) != e.sha256_after) {
                verified = false;
                fail_reason = "Post-write SHA-256 verification failed for " + w.role;
            }
        }

        if (!verified) {
            // Rollback current + prior entries.
            written_so_far.push_back(e);
            const auto rr = RestoreFromEntries(written_so_far);
            m.state = TxState::RolledBack;
            SaveManifest(m);
            ClearJournal();
            res.manifest = m;
            res.error = fail_reason + (rr.ok ? "" : " | Rollback warning: " + rr.error);
            return res;
        }
        written_so_far.push_back(e);
    }

    m.state = TxState::Committed;
    const auto mr = SaveManifest(m);
    if (!mr.ok) {
        RestoreFromEntries(m.files);
        ClearJournal();
        m.state = TxState::RolledBack;
        res.manifest = m;
        res.error = "Failed committing manifest: " + mr.error;
        return res;
    }
    ClearJournal();

    res.ok = true;
    res.manifest = std::move(m);
    return res;
}

TxResult SnapshotTx::RestoreVanilla(const std::string& tx_id) {
    TxResult res;
    if (platform_.IsDeadlockRunning()) {
        res.error = "deadlock.exe está em execução. Feche o jogo antes de restaurar.";
        return res;
    }
    auto opt = tx_id.empty() ? LoadLatestCommitted() : LoadManifest(tx_id);
    if (!opt) {
        res.error = "Snapshot não encontrado para restauração.";
        return res;
    }
    const auto rr = RestoreFromEntries(opt->files);
    if (!rr.ok) {
        res.manifest = *opt;
        res.error = rr.error;
        return res;
    }
    opt->state = TxState::RolledBack;
    SaveManifest(*opt);
    res.ok = true;
    res.manifest = std::move(*opt);
    return res;
}

TxResult SnapshotTx::RecoverIncompleteTransactions() {
    TxResult res;
    const auto jtext = platform_.ReadTextFile(JournalPath());
    if (!jtext) {
        res.ok = true;
        res.manifest.state = TxState::Clean;
        return res;
    }
    auto parsed = ManifestFromJson(*jtext);
    if (!parsed) {
        ClearJournal();
        res.ok = false;
        res.error = "Corrupt journal.json cleared safely.";
        return res;
    }
    if (parsed->state == TxState::Staged) {
        const auto rr = RestoreFromEntries(parsed->files);
        parsed->state = TxState::RolledBack;
        SaveManifest(*parsed);
        ClearJournal();
        res.ok = rr.ok;
        res.manifest = *parsed;
        res.error = rr.error;
        return res;
    }
    // PENDING never wrote target files yet.
    parsed->state = TxState::RolledBack;
    SaveManifest(*parsed);
    ClearJournal();
    res.ok = true;
    res.manifest = *parsed;
    return res;
}

std::vector<SnapshotManifest> SnapshotTx::ListSnapshots() const {
    std::vector<SnapshotManifest> out;
    auto dirs = platform_.ListDirectories(SnapshotsDir());
    std::sort(dirs.begin(), dirs.end(), std::greater<std::string>());
    for (const auto& d : dirs) {
        if (auto m = LoadManifest(d)) {
            out.push_back(std::move(*m));
        }
    }
    return out;
}

std::optional<SnapshotManifest> SnapshotTx::LoadManifest(const std::string& tx_id) const {
    const auto text = platform_.ReadTextFile(ManifestPath(tx_id));
    if (!text) {
        return std::nullopt;
    }
    return ManifestFromJson(*text);
}

std::optional<SnapshotManifest> SnapshotTx::LoadLatestCommitted() const {
    for (auto& m : ListSnapshots()) {
        if (m.state == TxState::Committed) {
            return m;
        }
    }
    return std::nullopt;
}

DriftReport SnapshotTx::DetectDriftOrPatch(
    const SnapshotManifest& manifest,
    const AppManifestInfo& current_manifest,
    const std::map<std::string, std::string>& current_disk_hashes,
    bool external_search_paths_changed) const {
    DriftReport report;
    if (!manifest.steam_buildid.empty() &&
        !current_manifest.build_id.empty() &&
        manifest.steam_buildid != current_manifest.build_id) {
        report.status = TxState::PatchDetected;
        report.detail = "buildid alterado de " + manifest.steam_buildid + " para " + current_manifest.build_id;
        return report;
    }

    for (const auto& f : manifest.files) {
        auto it = current_disk_hashes.find(f.role);
        if (it == current_disk_hashes.end()) {
            continue;
        }
        if (it->second != f.sha256_after) {
            report.changed_roles.push_back(f.role);
        }
    }

    if (!report.changed_roles.empty()) {
        if (external_search_paths_changed) {
            report.status = TxState::DmmConflict;
            report.detail = "gameinfo.gi SearchPaths modificado externamente (possível Mod Manager).";
        } else {
            report.status = TxState::UserDrift;
            report.detail = "Arquivos gerenciados foram modificados fora do DeadlockOPI.";
        }
        return report;
    }

    report.status = TxState::Clean;
    report.detail = "Todos os hashes correspondem ao snapshot aplicado.";
    return report;
}

} // namespace opi

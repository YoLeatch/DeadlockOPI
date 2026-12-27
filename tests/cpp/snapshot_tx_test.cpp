#include "test_framework.hpp"
#include "opi/SnapshotTx.hpp"
#include "opi/Sha256.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>

namespace {

class MockPlatform : public opi::PosixPlatformAdapter {
public:
    bool fail_on_write_index = false;
    int write_counter = 0;
    std::string fail_role;
    bool deadlock_running = false;
    bool steam_running = false;
    bool steam_shutdown_called = false;

    opi::IoResult WriteTextFileAtomic(const std::filesystem::path& path, std::string_view text) override {
        ++write_counter;
        if (!fail_role.empty() && path.filename().string() == fail_role) {
            return {false, "Injected I/O failure on " + fail_role};
        }
        return opi::PosixPlatformAdapter::WriteTextFileAtomic(path, text);
    }
    bool IsDeadlockRunning() const override { return deadlock_running; }
    bool IsSteamRunning() const override { return steam_running; }
    opi::IoResult ShutdownSteamGraceful(int) override {
        steam_shutdown_called = true;
        steam_running = false;
        return {true, {}};
    }
    std::string CurrentUtcTimestampIso() const override { return "2026-12-27T11:00:00Z"; }
};

} // namespace

TEST_CASE(CommitAndOneClickRestoreByteExact) {
    const auto base = std::filesystem::temp_directory_path() / "opi_snap_test_ok";
    std::filesystem::remove_all(base);
    const auto target_a = base / "game" / "gameinfo.gi";
    const auto target_b = base / "game" / "video.txt";

    MockPlatform plat;
    plat.steam_running = true;
    plat.WriteTextFileAtomic(target_a, "ORIGINAL_GI");
    plat.WriteTextFileAtomic(target_b, "ORIGINAL_VTXT");

    opi::AppManifestInfo mf{"1422450", "Deadlock", "100", "1700000", "4"};
    opi::SnapshotTx tx(base / "state", plat);
    const auto commit = tx.Commit("test_tx", mf, "PGI1", {
        {"gameinfo.gi", target_a, "PATCHED_GI"},
        {"video.txt", target_b, "PATCHED_VTXT"}
    }, true);
    REQUIRE(commit.ok);
    REQUIRE(plat.steam_shutdown_called);
    REQUIRE_EQ(*plat.ReadTextFile(target_a), std::string("PATCHED_GI"));

    // Detect patch when buildid changes.
    opi::AppManifestInfo mf_new = mf;
    mf_new.build_id = "101";
    const auto dr_patch = tx.DetectDriftOrPatch(commit.manifest, mf_new, {});
    REQUIRE_EQ(opi::ToString(dr_patch.status), std::string("PATCH_DETECTED"));

    // Detect DMM conflict when disk hash changes externally.
    const auto dr_dmm = tx.DetectDriftOrPatch(commit.manifest, mf, {
        {"gameinfo.gi", opi::Sha256Hex("MODDED_BY_DMM")}
    }, true);
    REQUIRE_EQ(opi::ToString(dr_dmm.status), std::string("DMM_CONFLICT"));

    // Restore vanilla byte-exact.
    const auto rest = tx.RestoreVanilla(commit.manifest.tx_id);
    REQUIRE(rest.ok);
    REQUIRE_EQ(*plat.ReadTextFile(target_a), std::string("ORIGINAL_GI"));
    REQUIRE_EQ(*plat.ReadTextFile(target_b), std::string("ORIGINAL_VTXT"));

    std::filesystem::remove_all(base);
}

TEST_CASE(InjectedIoFailureRollsBackPriorFile) {
    const auto base = std::filesystem::temp_directory_path() / "opi_snap_test_fail";
    std::filesystem::remove_all(base);
    const auto target_a = base / "game" / "gameinfo.gi";
    const auto target_b = base / "game" / "video.txt";

    MockPlatform plat;
    plat.WriteTextFileAtomic(target_a, "ORIGINAL_GI");
    plat.WriteTextFileAtomic(target_b, "ORIGINAL_VTXT");
    plat.fail_role = "video.txt";

    opi::AppManifestInfo mf{"1422450", "Deadlock", "100", "1700000", "4"};
    opi::SnapshotTx tx(base / "state", plat);
    const auto commit = tx.Commit("fail_tx", mf, "PGI1", {
        {"gameinfo.gi", target_a, "PATCHED_GI"},
        {"video.txt", target_b, "PATCHED_VTXT"}
    });
    REQUIRE(!commit.ok);
    REQUIRE_EQ(opi::ToString(commit.manifest.state), std::string("ROLLED_BACK"));
    REQUIRE_EQ(*plat.ReadTextFile(target_a), std::string("ORIGINAL_GI"));
    REQUIRE_EQ(*plat.ReadTextFile(target_b), std::string("ORIGINAL_VTXT"));

    std::filesystem::remove_all(base);
}

TEST_CASE(BlocksWriteWhenStateFlagsNotFourAndRecoversStagedJournal) {
    const auto base = std::filesystem::temp_directory_path() / "opi_snap_test_state";
    std::filesystem::remove_all(base);
    const auto target = base / "game" / "gameinfo.gi";

    MockPlatform plat;
    plat.WriteTextFileAtomic(target, "VANILLA");
    opi::SnapshotTx tx(base / "state", plat);

    opi::AppManifestInfo mf_bad{"1422450", "Deadlock", "100", "1700000", "6"};
    const auto blocked = tx.Commit("blocked", mf_bad, "PGI1", {{"gameinfo.gi", target, "X"}});
    REQUIRE(!blocked.ok);

    // Simulate interrupted STAGED journal on disk.
    const std::string sha = opi::Sha256Hex("VANILLA");
    plat.WriteTextFileAtomic(base / "state" / "blobs" / (sha + ".bak"), "VANILLA");
    plat.WriteTextFileAtomic(target, "CORRUPTED_HALF_WRITE");
    const nlohmann::json synthetic_journal = {
        {"tx_id", "crash1"},
        {"tx_state", "STAGED"},
        {"files", nlohmann::json::array({{
            {"role", "gameinfo.gi"},
            {"path", target.string()},
            {"existed_before", true},
            {"sha256_before", sha},
            {"backup_blob", "blobs/" + sha + ".bak"}
        }})}
    };
    plat.WriteTextFileAtomic(base / "state" / "journal.json", synthetic_journal.dump());

    const auto rec = tx.RecoverIncompleteTransactions();
    REQUIRE(rec.ok);
    REQUIRE_EQ(*plat.ReadTextFile(target), std::string("VANILLA"));

    std::filesystem::remove_all(base);
}

OPI_TEST_MAIN()

#include "test_framework.hpp"
#include "opi/PrivacySanitizer.hpp"
#include "opi/SettingsStore.hpp"

#include <filesystem>

TEST_CASE(PrivacySanitizerStripsSensitiveIdsPathsAndTokens) {
    const std::string dirty = R"({
        "schema_version": 1,
        "steam_id": "76561198012345678",
        "username": "Joao",
        "hostname": "DESKTOP-XYZ",
        "install_path": "C:\\Users\\Joao\\AppData\\Local\\DeadlockOPI",
        "tunnel_token": "super_secret_token",
        "deadlock_buildid": "26147187",
        "benchmark_mode": "replay_dem_semi_assisted",
        "scenario_id": "teamfight_6v6_mid",
        "decision": "KEEP",
        "note": "Bearer eyJhbGciOiJIUzI1NiJ9 /home/joao/.local",
        "baseline": {
            "sample_frames": 4000,
            "fps_avg": 55.2,
            "fps_1pct_low_avg": 27.1,
            "extra_secret": "76561198999999999"
        },
        "delta": {
            "fps_avg_pct": 21.0,
            "fps_1pct_low_avg_pct": 35.0
        }
    })";

    const auto res = opi::PrivacySanitizer::SanitizeScorecardJson(dirty);
    REQUIRE(res.ok);
    REQUIRE(res.stripped_fields >= 6u);
    REQUIRE(res.sanitized_json.find("76561198") == std::string::npos);
    REQUIRE(res.sanitized_json.find("Joao") == std::string::npos);
    REQUIRE(res.sanitized_json.find("DESKTOP-XYZ") == std::string::npos);
    REQUIRE(res.sanitized_json.find("super_secret_token") == std::string::npos);
    REQUIRE(res.sanitized_json.find("Bearer") == std::string::npos);
    REQUIRE(res.sanitized_json.find("/home/joao") == std::string::npos);
    REQUIRE(res.sanitized_json.find("\"deadlock_buildid\": \"26147187\"") != std::string::npos);
    REQUIRE(res.sanitized_json.find("\"fps_1pct_low_avg_pct\": 35.0") != std::string::npos);
}

TEST_CASE(SettingsStoreReentrancySafeAndUint64AsString) {
    const auto p = std::filesystem::temp_directory_path() / "opi_settings_test.json";
    std::filesystem::remove(p);
    opi::SettingsStore store(p);
    bool callback_saw_update = false;
    // Re-entrant Get() inside listener would deadlock if mutex_ were held!
    store.AddListener([&](const opi::OpiSettings& s) {
        const auto cur = store.Get();
        callback_saw_update = (cur.active_account_id == s.active_account_id && !cur.enable_experimental_layers);
    });

    opi::OpiSettings next;
    next.active_account_id = "76561198012345678";
    next.active_preset_id = "ultra_leve";
    next.enable_experimental_layers = false;
    REQUIRE(store.Update(next));
    REQUIRE(callback_saw_update);

    opi::SettingsStore reloaded(p);
    REQUIRE(reloaded.Load());
    REQUIRE_EQ(reloaded.Get().active_account_id, std::string("76561198012345678"));
    REQUIRE(!reloaded.Get().enable_experimental_layers);
    // Verify JSON keeps active_account_id quoted as a string.
    const auto raw = opi::SettingsStore::Serialize(reloaded.Get());
    REQUIRE(raw.find("\"active_account_id\": \"76561198012345678\"") != std::string::npos);

    std::filesystem::remove(p);
}

OPI_TEST_MAIN()

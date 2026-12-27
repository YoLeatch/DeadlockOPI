#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace opi {

constexpr std::string_view kDeadlockAppId = "1422450";

struct AppManifestInfo {
    std::string app_id;
    std::string install_dir_name;
    std::string build_id;
    std::string last_updated;
    std::string state_flags;

    bool IsFullyInstalled() const { return state_flags == "4"; }
};

struct SteamInstallInfo {
    std::filesystem::path steam_root;
    std::filesystem::path library_root;
    std::filesystem::path game_root;          // <library>/steamapps/common/Deadlock
    std::filesystem::path gameinfo_path;      // <game_root>/game/citadel/gameinfo.gi
    std::filesystem::path appmanifest_path;   // <library>/steamapps/appmanifest_1422450.acf
    AppManifestInfo manifest;
    std::vector<std::string> steam_account_ids; // userdata/<steamID3>
};

struct SteamDiscoveryResult {
    bool ok = false;
    SteamInstallInfo info;
    std::string error;
};

class SteamDiscovery {
public:
    static std::vector<std::filesystem::path> ParseLibraryFolders(std::string_view vdf_text);
    static std::optional<AppManifestInfo> ParseAppManifest(std::string_view acf_text);

    static SteamDiscoveryResult Discover(
        const std::filesystem::path& steam_root,
        const std::vector<std::string>& available_accounts = {});

    static std::filesystem::path UserLocalCfgDir(
        const std::filesystem::path& steam_root,
        std::string_view account_id);

    static std::filesystem::path LocalConfigVdfPath(
        const std::filesystem::path& steam_root,
        std::string_view account_id);
};

} // namespace opi

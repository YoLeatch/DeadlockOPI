#include "opi/SteamDiscovery.hpp"
#include "opi/Kv1AstPatcher.hpp"

#include <fstream>
#include <sstream>

namespace opi {
namespace {

std::optional<std::string> ReadWholeFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream oss;
    oss << in.rdbuf();
    return oss.str();
}

} // namespace

std::vector<std::filesystem::path> SteamDiscovery::ParseLibraryFolders(std::string_view vdf_text) {
    std::vector<std::filesystem::path> out;
    const auto parsed = Kv1AstPatcher::Parse(vdf_text);
    if (!parsed.ok) {
        return out;
    }
    const Kv1Node* root = parsed.doc.FindFirstRoot("libraryfolders");
    if (!root || root->kind != Kv1NodeKind::Block) {
        return out;
    }
    for (const auto& child : root->children) {
        if (child.kind == Kv1NodeKind::Block) {
            if (const auto* path_node = child.FindFirstChild("path"); path_node && !path_node->value.empty()) {
                out.emplace_back(path_node->value);
            }
        }
    }
    return out;
}

std::optional<AppManifestInfo> SteamDiscovery::ParseAppManifest(std::string_view acf_text) {
    const auto parsed = Kv1AstPatcher::Parse(acf_text);
    if (!parsed.ok) {
        return std::nullopt;
    }
    const Kv1Node* root = parsed.doc.FindFirstRoot("AppState");
    if (!root || root->kind != Kv1NodeKind::Block) {
        return std::nullopt;
    }
    AppManifestInfo info;
    if (const auto* n = root->FindFirstChild("appid")) info.app_id = n->value;
    if (const auto* n = root->FindFirstChild("installdir")) info.install_dir_name = n->value;
    if (const auto* n = root->FindFirstChild("buildid")) info.build_id = n->value;
    if (const auto* n = root->FindFirstChild("LastUpdated")) info.last_updated = n->value;
    if (const auto* n = root->FindFirstChild("StateFlags")) info.state_flags = n->value;
    return info;
}

std::filesystem::path SteamDiscovery::UserLocalCfgDir(
    const std::filesystem::path& steam_root,
    std::string_view account_id) {
    return steam_root / "userdata" / std::string(account_id) / std::string(kDeadlockAppId) / "local" / "cfg";
}

std::filesystem::path SteamDiscovery::LocalConfigVdfPath(
    const std::filesystem::path& steam_root,
    std::string_view account_id) {
    return steam_root / "userdata" / std::string(account_id) / "config" / "localconfig.vdf";
}

SteamDiscoveryResult SteamDiscovery::Discover(
    const std::filesystem::path& steam_root,
    const std::vector<std::string>& available_accounts) {
    SteamDiscoveryResult res;
    std::vector<std::filesystem::path> libraries;
    libraries.push_back(steam_root);

    const auto lib_vdf = steam_root / "steamapps" / "libraryfolders.vdf";
    if (const auto text = ReadWholeFile(lib_vdf)) {
        for (auto& lib : ParseLibraryFolders(*text)) {
            if (lib != steam_root) {
                libraries.push_back(std::move(lib));
            }
        }
    }

    for (const auto& lib : libraries) {
        const auto acf_path = lib / "steamapps" / ("appmanifest_" + std::string(kDeadlockAppId) + ".acf");
        const auto acf_text = ReadWholeFile(acf_path);
        if (!acf_text) {
            continue;
        }
        const auto manifest = ParseAppManifest(*acf_text);
        if (!manifest) {
            continue;
        }
        const std::string dir_name = manifest->install_dir_name.empty() ? "Deadlock" : manifest->install_dir_name;
        const auto game_root = lib / "steamapps" / "common" / dir_name;
        const auto gameinfo = game_root / "game" / "citadel" / "gameinfo.gi";

        res.ok = true;
        res.info.steam_root = steam_root;
        res.info.library_root = lib;
        res.info.game_root = game_root;
        res.info.gameinfo_path = gameinfo;
        res.info.appmanifest_path = acf_path;
        res.info.manifest = *manifest;
        res.info.steam_account_ids = available_accounts;
        return res;
    }

    res.error = "appmanifest_1422450.acf not found under Steam library folders";
    return res;
}

} // namespace opi

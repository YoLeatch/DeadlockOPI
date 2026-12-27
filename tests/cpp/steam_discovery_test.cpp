#include "test_framework.hpp"
#include "opi/SteamDiscovery.hpp"

#include <filesystem>
#include <fstream>

TEST_CASE(ParseLibraryFoldersAndAppManifest) {
    const std::string vdf =
        "\"libraryfolders\"\n{\n"
        "\t\"0\"\n\t{\n\t\t\"path\"\t\t\"/mnt/lib1\"\n\t}\n"
        "\t\"1\"\n\t{\n\t\t\"path\"\t\t\"/mnt/lib2\"\n\t}\n"
        "}\n";
    const auto libs = opi::SteamDiscovery::ParseLibraryFolders(vdf);
    REQUIRE_EQ(libs.size(), 2u);
    REQUIRE_EQ(libs[1].string(), std::string("/mnt/lib2"));

    const std::string acf_ready =
        "\"AppState\"\n{\n"
        "\t\"appid\"\t\t\"1422450\"\n"
        "\t\"installdir\"\t\t\"Deadlock\"\n"
        "\t\"StateFlags\"\t\t\"4\"\n"
        "\t\"buildid\"\t\t\"26147187\"\n"
        "\t\"LastUpdated\"\t\t\"1766700000\"\n"
        "}\n";
    const auto m = opi::SteamDiscovery::ParseAppManifest(acf_ready);
    REQUIRE(m.has_value());
    REQUIRE(m->IsFullyInstalled());
    REQUIRE_EQ(m->build_id, std::string("26147187"));

    const std::string acf_updating =
        "\"AppState\"\n{\n"
        "\t\"appid\"\t\t\"1422450\"\n"
        "\t\"StateFlags\"\t\t\"1026\"\n"
        "}\n";
    const auto m2 = opi::SteamDiscovery::ParseAppManifest(acf_updating);
    REQUIRE(m2.has_value());
    REQUIRE(!m2->IsFullyInstalled());
}

TEST_CASE(DiscoverAcrossMockSteamRoot) {
    const auto root = std::filesystem::temp_directory_path() / "opi_steam_disc_test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "steamapps" / "common" / "Deadlock" / "game" / "citadel");
    {
        std::ofstream(root / "steamapps" / "appmanifest_1422450.acf")
            << "\"AppState\"\n{\n\t\"appid\" \"1422450\"\n\t\"installdir\" \"Deadlock\"\n\t\"StateFlags\" \"4\"\n\t\"buildid\" \"999\"\n}\n";
    }
    const auto res = opi::SteamDiscovery::Discover(root, {"12345", "67890"});
    std::filesystem::remove_all(root);
    REQUIRE(res.ok);
    REQUIRE_EQ(res.info.manifest.build_id, std::string("999"));
    REQUIRE_EQ(res.info.steam_account_ids.size(), 2u);
}

OPI_TEST_MAIN()

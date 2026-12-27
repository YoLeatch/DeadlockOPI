#include "test_framework.hpp"
#include "opi/Kv1AstPatcher.hpp"

#include <fstream>
#include <sstream>

namespace {
std::string ReadFixture(const char* path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream oss;
    oss << in.rdbuf();
    return oss.str();
}
} // namespace

TEST_CASE(RealStockGameInfoRoundTripByteExact) {
    const std::string stock = ReadFixture(OPI_FIXTURES_DIR "/stock_gameinfo.gi");
    REQUIRE(stock.size() > 10000u);
    const auto parsed = opi::Kv1AstPatcher::Parse(stock);
    REQUIRE(parsed.ok);
    const std::string serialized = opi::Kv1AstPatcher::Serialize(parsed.doc);
    REQUIRE_EQ(serialized, stock);
}

TEST_CASE(ThreeWayMergePreservesProtectedAndDmmSearchPaths) {
    const std::string stock = ReadFixture(OPI_FIXTURES_DIR "/stock_gameinfo.gi");
    // Simulate a Valve patch adding a new ConVar + user installing DMM mod in SearchPaths.
    std::string target = stock;
    const std::string needle = "Game\t\t\t\tcitadel\n";
    const auto pos = target.find(needle);
    REQUIRE(pos != std::string::npos);
    target.insert(pos, "Game\t\t\t\tcitadel/addons\n\t\t\t");
    const std::string cv_needle = "ConVars\n\t{";
    const auto cv_pos = target.find(cv_needle);
    REQUIRE(cv_pos != std::string::npos);
    target.insert(cv_pos + cv_needle.size(), "\n\t\t\"valve_new_patch_cvar\" \"42\"");

    opi::Kv1MergeOptions opts;
    opts.protected_sections = {"Engine2", "MaterialSystem2", "NetworkSystem", "Particles", "RenderSystem", "SceneSystem", "WorldRenderer"};
    opts.protected_root_keys = {"PGIVersion", "ResourceCompiler", "BakedLighting"};
    opts.protected_filesystem_keys = {"UserSettingsPathID", "Game_UILanguage", "Game_LowViolence"};
    opts.managed_search_paths = {"citadel/opi_addons"};

    const std::map<std::string, std::string> desired = {
        {"r_citadel_shadow_quality", "0"},
        {"Engine2", "hack"},          // must be rejected!
        {"rate", "128000"}            // nested block in stock -> must warn & reject scalar overwrite!
    };

    const auto merged = opi::Kv1AstPatcher::ThreeWayMergeGameInfo(stock, target, desired, opts);
    REQUIRE(merged.ok);
    REQUIRE(merged.dmm_conflict_detected);
    REQUIRE(merged.content.find("citadel/addons") != std::string::npos);
    REQUIRE(merged.content.find("citadel/opi_addons") != std::string::npos);
    REQUIRE(merged.content.find("Mod\t\t\t\t\tcitadel") != std::string::npos);
    REQUIRE(merged.content.find("Write\t\t\t\tcitadel") != std::string::npos);
    REQUIRE(merged.content.find("Game_UILanguage") != std::string::npos);
    REQUIRE(merged.content.find("Game_LowViolence") != std::string::npos);
    REQUIRE(merged.content.find("\"UserSettingsPathID\"\t\t\"USRLOCAL\"") != std::string::npos);
    REQUIRE(merged.content.find("valve_new_patch_cvar") != std::string::npos);
    REQUIRE(merged.content.find("PGIVersion \"48C04ECAFC6448F8D3F41F0AA3A15D065501751CF45FBE32DF6CB951BC4F7F6E\"") != std::string::npos);
    REQUIRE(!merged.rejected_keys.empty());
    // Re-running merge must be idempotent for managed SearchPaths marker.
    const auto merged2 = opi::Kv1AstPatcher::ThreeWayMergeGameInfo(stock, merged.content, desired, opts);
    REQUIRE(merged2.ok);
    const auto first_begin = merged2.content.find("// BEGIN DeadlockOPI");
    const auto second_begin = merged2.content.find("// BEGIN DeadlockOPI", first_begin + 1);
    REQUIRE(first_begin != std::string::npos);
    REQUIRE_EQ(second_begin, std::string::npos);
}

TEST_CASE(PatchVideoTxtPreservesGpuIds) {
    const std::string vtxt =
        "\"video.cfg\"\n{\n"
        "\t\"VendorID\"\t\t\"4318\"\n"
        "\t\"DeviceID\"\t\t\"9476\"\n"
        "\t\"setting.mat_vsync\"\t\t\"1\"\n"
        "}\n";
    const auto res = opi::Kv1AstPatcher::PatchVideoTxt(vtxt, {
        {"VendorID", "0"},
        {"setting.mat_vsync", "0"},
        {"setting.mat_viewportscale", "0.85"}
    });
    REQUIRE(res.ok);
    REQUIRE(res.content.find("\"VendorID\"\t\t\"4318\"") != std::string::npos);
    REQUIRE(res.content.find("\"DeviceID\"\t\t\"9476\"") != std::string::npos);
    REQUIRE(res.content.find("\"setting.mat_vsync\"\t\t\"0\"") != std::string::npos);
    REQUIRE(res.content.find("\"setting.mat_viewportscale\"\t\t\"0.85\"") != std::string::npos);
}

TEST_CASE(LocalConfigLaunchOptionsPreservesUnicodeAndRemovesPlacebos) {
    const std::string vdf =
        "\"UserLocalConfigStore\"\n{\n"
        "\t\"Software\"\n\t{\n\t\t\"Valve\"\n\t\t{\n\t\t\t\"Steam\"\n\t\t\t{\n"
        "\t\t\t\t\"apps\"\n\t\t\t\t{\n"
        "\t\t\t\t\t\"730\"\n\t\t\t\t\t{\n\t\t\t\t\t\t\"LaunchOptions\"\t\t\"-console\"\n\t\t\t\t\t}\n"
        "\t\t\t\t\t\"1422450\"\n\t\t\t\t\t{\n\t\t\t\t\t\t\"LaunchOptions\"\t\t\"-console -novid -threads 8 -vulkan\"\n\t\t\t\t\t}\n"
        "\t\t\t\t}\n\t\t\t}\n\t\t}\n\t}\n"
        "\t\"PersonaName\"\t\t\"João \\\"OPI\\\"\"\n"
        "}\n";
    const auto res = opi::Kv1AstPatcher::PatchLocalConfigLaunchOptions(
        vdf, "1422450", {"-dx11"}, {"-novid", "-nojoy", "-threads", "-high"});
    REQUIRE(res.ok);
    const auto lo = opi::Kv1AstPatcher::GetLocalConfigLaunchOptions(res.content, "1422450");
    REQUIRE(lo.has_value());
    REQUIRE_EQ(*lo, std::string("-console -dx11"));
    const auto cs = opi::Kv1AstPatcher::GetLocalConfigLaunchOptions(res.content, "730");
    REQUIRE(cs.has_value());
    REQUIRE_EQ(*cs, std::string("-console"));
    REQUIRE(res.content.find("João \\\"OPI\\\"") != std::string::npos);
}

OPI_TEST_MAIN()

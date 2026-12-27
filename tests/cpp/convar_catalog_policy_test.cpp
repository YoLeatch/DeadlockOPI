#include "test_framework.hpp"
#include "opi/ConVarCatalog.hpp"

TEST_CASE(RealCatalog6965LoadsAndMatchesParity) {
    opi::ConVarCatalog cat;
    std::string err;
    REQUIRE(cat.LoadFromFiles(
        OPI_DATA_DIR "/convar_catalog.json",
        OPI_DATA_DIR "/fairplay_policy.json",
        &err));
    REQUIRE_EQ(cat.GetBuildInfo().client_version, 6965u);
    REQUIRE(cat.Size() >= 4900u);
    REQUIRE(cat.Find("r_lod") == nullptr);
    REQUIRE(cat.Find("mat_queue_mode") == nullptr);
    const auto* boneflex = cat.Find("enable_boneflex");
    REQUIRE(boneflex != nullptr);
    REQUIRE(boneflex->HasFlag("archive"));
}

TEST_CASE(AllFourPresetsPassFairPlayAndGuardrails) {
    opi::ConVarCatalog cat;
    std::string err;
    REQUIRE(cat.LoadFromFiles(
        OPI_DATA_DIR "/convar_catalog.json",
        OPI_DATA_DIR "/fairplay_policy.json",
        &err));
    const auto presets = opi::ConVarCatalog::LoadPresetsFromDirectory(OPI_DATA_DIR "/presets");
    REQUIRE_EQ(presets.size(), 4u);

    opi::HardwareProfile hw;
    hw.dedicated_vram_mb = 4096;

    for (const auto& p : presets) {
        const auto plan = cat.ResolvePreset(p, hw, 0);
        // Zero rejected entries for our shipped presets!
        REQUIRE_EQ(plan.rejected_entries.size(), 0u);
        REQUIRE_EQ(plan.removed_placebo_flags.size(), 0u);
        // Doorman guardrail: cl_ragdoll_limit must NOT be in defaults.
        REQUIRE(plan.machine_convars.count("cl_ragdoll_limit") == 0);
        REQUIRE(plan.gameinfo_convars.count("cl_ragdoll_limit") == 0);
        // Archive routing guardrail: enable_boneflex must go strictly to machine_convars.
        REQUIRE(plan.machine_convars.count("enable_boneflex") == 1);
        REQUIRE(plan.gameinfo_convars.count("enable_boneflex") == 0);
        // Telegraph guardrail: r_particle_max_detail_level >= 1.
        REQUIRE(plan.gameinfo_convars.count("r_particle_max_detail_level") == 1);
        REQUIRE(std::stoi(plan.gameinfo_convars.at("r_particle_max_detail_level")) >= 1);
        // Sinner's Sacrifice guardrail: mip_bias <= 4.
        REQUIRE(std::stoi(plan.gameinfo_convars.at("r_texture_stream_mip_bias")) <= 4);
        REQUIRE(std::stoi(plan.video_settings.at("setting.r_texture_stream_mip_bias")) <= 4);
        // No dead Source 1 flags in launch options.
        for (const auto& flag : plan.launch_options) {
            REQUIRE(flag != "-novid" && flag != "-nojoy" && flag != "-threads" && flag != "-high");
        }
    }
}

TEST_CASE(PolicyBlocksHardDenyCheatPlaceboAndClampsMipBiasWithVpk) {
    opi::ConVarCatalog cat;
    REQUIRE(cat.LoadFromFiles(
        OPI_DATA_DIR "/convar_catalog.json",
        OPI_DATA_DIR "/fairplay_policy.json"));

    opi::PresetDefinition bad;
    bad.id = "bad";
    bad.launch_options = {"-novid", "-threads", "-high", "-nojoy", "-dx11"};
    bad.convars = {
        {"fog_enable", "0"},
        {"r_farz", "2000"},
        {"r_drawdecals", "0"},
        {"r_lod", "5"},
        {"cl_ragdoll_limit", "0"},
        {"r_particle_max_detail_level", "0"},
        {"r_texture_stream_mip_bias", "4"},
        {"r_texture_lod_scale", "2"},
        {"mat_vsync", "0"}
    };
    bad.video_settings = {{"setting.r_texture_stream_mip_bias", "4"}};

    opi::HardwareProfile hw;
    hw.dedicated_vram_mb = 2048;
    const auto plan = cat.ResolvePreset(bad, hw, 2); // K_vpk=2 => max mip_bias is 2

    REQUIRE_EQ(plan.removed_placebo_flags.size(), 4u);
    REQUIRE_EQ(plan.launch_options.size(), 1u);
    REQUIRE_EQ(plan.launch_options[0], std::string("-dx11"));
    REQUIRE(plan.gameinfo_convars.count("fog_enable") == 0);
    REQUIRE(plan.gameinfo_convars.count("r_farz") == 0);
    REQUIRE(plan.gameinfo_convars.count("r_drawdecals") == 0);
    REQUIRE(plan.gameinfo_convars.count("r_lod") == 0);
    REQUIRE(plan.machine_convars.count("cl_ragdoll_limit") == 0);
    REQUIRE(plan.gameinfo_convars.count("r_texture_lod_scale") == 0);
    REQUIRE_EQ(plan.gameinfo_convars.at("r_particle_max_detail_level"), std::string("1"));
    REQUIRE_EQ(plan.gameinfo_convars.at("r_texture_stream_mip_bias"), std::string("2"));
    REQUIRE_EQ(plan.video_settings.at("setting.r_texture_stream_mip_bias"), std::string("2"));
    REQUIRE_EQ(plan.video_settings.at("setting.mat_vsync"), std::string("0"));
}

OPI_TEST_MAIN()

#include "test_framework.hpp"
#include "opi/BackendSelector.hpp"
#include "opi/HardwareProfile.hpp"
#include "opi/ShaderCachePolicy.hpp"

TEST_CASE(ClassifiesProfilesA_B_C_AndWarnings) {
    opi::HardwareProfile igpu;
    igpu.is_igpu = true;
    igpu.dedicated_vram_mb = 2048;
    igpu.physical_cores = 4;
    igpu.l3_cache_kb = 4096;
    igpu.total_ram_mb = 8192;
    igpu.channel_topology = "single_channel_suspected";
    igpu.game_on_hdd = true;
    const auto rec_a = opi::ClassifyAndRecommend(igpu);
    REQUIRE_EQ(rec_a.profile_code, std::string("A_AND_B"));
    REQUIRE_EQ(rec_a.recommended_preset, std::string("potato_igpu"));
    REQUIRE(rec_a.warnings.size() >= 3u);

    opi::HardwareProfile vram4;
    vram4.dedicated_vram_mb = 4096;
    vram4.physical_cores = 6;
    const auto rec_4 = opi::ClassifyAndRecommend(vram4);
    REQUIRE_EQ(rec_4.profile_code, std::string("A"));
    REQUIRE_EQ(rec_4.recommended_preset, std::string("ultra_leve"));

    opi::HardwareProfile old_cpu;
    old_cpu.dedicated_vram_mb = 6144;
    old_cpu.physical_cores = 4;
    old_cpu.l3_cache_kb = 6144;
    const auto rec_b = opi::ClassifyAndRecommend(old_cpu);
    REQUIRE_EQ(rec_b.profile_code, std::string("B"));
    REQUIRE_EQ(rec_b.recommended_preset, std::string("ultra_leve"));

    opi::HardwareProfile mid;
    mid.dedicated_vram_mb = 8192;
    mid.physical_cores = 8;
    mid.l3_cache_kb = 32768;
    mid.total_ram_mb = 16384;
    mid.is_multi_ccd = true;
    const auto rec_c = opi::ClassifyAndRecommend(mid);
    REQUIRE_EQ(rec_c.profile_code, std::string("C"));
    REQUIRE_EQ(rec_c.recommended_preset, std::string("competitivo"));
    REQUIRE(rec_c.enable_decay_monitor);
}

TEST_CASE(BackendSelectorIntelArcAndAmdLegacyAndDisallowedTools) {
    opi::HardwareProfile arc;
    arc.gpu_vendor = opi::GpuVendor::Intel;
    arc.gpu_name = "Intel(R) Arc(TM) A770 Graphics";
    arc.is_intel_arc = true;
    const auto d_arc = opi::BackendSelector::Select(arc, {});
    REQUIRE_EQ(d_arc.backend_flag, std::string("-dx11"));
    REQUIRE(!d_arc.vulkan_allowed);

    opi::HardwareProfile amd;
    amd.gpu_vendor = opi::GpuVendor::Amd;
    amd.gpu_name = "AMD Radeon RX 580";
    opi::CrashHints hints;
    hints.minidump_modules = {"ntdll.dll", "amdvlk64.dll"};
    const auto d_amd = opi::BackendSelector::Select(amd, hints);
    REQUIRE_EQ(d_amd.backend_flag, std::string("-dx11"));
    REQUIRE(!d_amd.vulkan_allowed);
    REQUIRE_EQ(d_amd.child_env_overrides.at("VK_ICD_FILENAMES"), std::string("none"));

    opi::HardwareProfile nv;
    nv.gpu_vendor = opi::GpuVendor::Nvidia;
    nv.gpu_name = "RTX 3060";
    const auto d_nv = opi::BackendSelector::Select(nv, {});
    REQUIRE_EQ(d_nv.backend_flag, std::string("-dx11"));
    REQUIRE(d_nv.recommend_vulkan_ab);

    REQUIRE(opi::BackendSelector::IsToolDisallowed("dxvk", {}));
    REQUIRE(opi::BackendSelector::IsToolDisallowed("ANR", {}));
    REQUIRE(opi::BackendSelector::IsToolDisallowed("OptiScaler", {}));
    REQUIRE(opi::BackendSelector::IsToolDisallowed("lsfg", {}));
    REQUIRE(opi::BackendSelector::IsToolDisallowed("special_k", {}));

    const auto sc_idle = opi::ShaderCachePolicy::Evaluate(nv, {});
    REQUIRE(!sc_idle.should_clear);
    const auto sc_patch = opi::ShaderCachePolicy::Evaluate(nv, {true, false, false, false});
    REQUIRE(sc_patch.should_clear);
}

OPI_TEST_MAIN()

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace opi {

enum class GpuVendor {
    Unknown,
    Nvidia,
    Amd,
    Intel
};

enum class ProfileClass {
    ProfileA_LowVramIgpu,
    ProfileB_OldCpu,
    ProfileC_MidTeamfight,
    ProfileAAndB
};

struct HardwareProfile {
    std::string cpu_vendor;
    std::string cpu_brand;
    std::uint32_t physical_cores = 4;
    std::uint32_t logical_cores = 4;
    std::uint32_t l3_cache_kb = 8192;
    bool is_hybrid_p_e = false;
    bool is_multi_ccd = false;

    GpuVendor gpu_vendor = GpuVendor::Unknown;
    std::string gpu_name;
    std::uint32_t gpu_vendor_id = 0;
    std::uint32_t gpu_device_id = 0;
    std::uint64_t dedicated_vram_mb = 4096;
    std::uint64_t shared_vram_mb = 0;
    bool is_igpu = false;
    bool is_intel_arc = false;
    std::string driver_version;

    std::uint64_t total_ram_mb = 16384;
    std::string channel_topology = "unknown"; // "dual_channel", "single_channel_suspected", "unknown"
    bool game_on_hdd = false;
    std::uint32_t refresh_rate_hz = 60;
    bool hags_enabled = false;
};

struct HardwareRecommendation {
    ProfileClass profile_class = ProfileClass::ProfileC_MidTeamfight;
    std::string profile_code;          // "A", "B", "C", "A_AND_B"
    std::string recommended_preset;    // "potato_igpu", "ultra_leve", "leve", "competitivo"
    bool enable_decay_monitor = false;
    std::vector<std::string> warnings;
    std::vector<std::string> suggested_layers;
};

HardwareRecommendation ClassifyAndRecommend(const HardwareProfile& hw);
std::string ToString(GpuVendor vendor);
std::string ToString(ProfileClass profile);

} // namespace opi

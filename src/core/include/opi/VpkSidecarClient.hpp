#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace opi {

struct VpkBuildRequest {
    std::filesystem::path tool_executable = "opi-vpk-tool";
    std::filesystem::path source_vpk_path;
    std::filesystem::path output_dir;
    std::filesystem::path profile_path;
    std::filesystem::path engine_facts_path;
    std::filesystem::path cache_dir;
    std::string steam_build_id;
    std::string gameinfo_pgi_version;
    bool dry_run = false;
};

struct VpkProgressEvent {
    std::string event_type;
    std::string stage;
    std::string path;
    std::string action;
    std::string detail;
    std::string message;
    bool cache_hit = false;

    // Summary fields
    std::string profile_id;
    int effective_vpk_mip_strip_k = 0;
    std::int64_t vtex_stripped = 0;
    std::int64_t vtex_vram_saved_bytes_est = 0;
    std::int64_t vmdl_lod_shifted = 0;
    std::int64_t vpcf_pruned = 0;
    std::int64_t vcss_patched = 0;
    std::int64_t cache_hits = 0;
    std::int64_t cache_misses = 0;
    std::int64_t skipped_fail_closed = 0;
    std::int64_t build_duration_ms = 0;
};

struct VpkBuildManifest {
    std::string pipeline_version;
    std::int64_t steam_app_id = 0;
    std::string steam_build_id;
    std::string gameinfo_pgi_version;
    std::int64_t source_vpk_size = 0;
    std::string profile_id;
    std::string profile_sha256;
    int effective_vpk_mip_strip_k = 0;

    std::int64_t vtex_stripped = 0;
    std::int64_t vtex_vram_saved_bytes_est = 0;
    std::int64_t vmdl_lod_shifted = 0;
    std::int64_t vpcf_pruned = 0;
    std::int64_t vcss_patched = 0;
    std::int64_t cache_hits = 0;
    std::int64_t cache_misses = 0;
    std::int64_t skipped_fail_closed = 0;
    std::int64_t build_duration_ms = 0;

    std::size_t entry_count = 0;
};

class VpkSidecarClient {
public:
    static std::vector<std::string> BuildArguments(const VpkBuildRequest& request);

    static bool ParseProgressLine(
        std::string_view json_line,
        VpkProgressEvent* out,
        std::string* out_error = nullptr);

    static bool ParseManifestJson(
        std::string_view json_text,
        VpkBuildManifest* out,
        std::string* out_error = nullptr);

    // Enforces Sinner's Sacrifice coupling: 0 <= clamped and K_vpk + clamped + proxy_mip_bias_floor <= 4.
    static int ClampRuntimeMipBias(
        int requested_mip_bias,
        int effective_vpk_mip_strip_k,
        int proxy_mip_bias_floor = 0);

    static bool IsManifestFresh(
        const VpkBuildManifest& manifest,
        std::string_view current_steam_build_id,
        std::string_view current_pgi_version,
        std::int64_t current_source_vpk_size);
};

} // namespace opi

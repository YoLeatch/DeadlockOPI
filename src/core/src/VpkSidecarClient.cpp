#include "opi/VpkSidecarClient.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <exception>

namespace opi {
namespace {

using json = nlohmann::json;

std::string ReadStringOr(const json& obj, const char* key, std::string_view fallback = "") {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_string()) {
        return std::string(fallback);
    }
    return it->get<std::string>();
}

std::int64_t ReadInt64Or(const json& obj, const char* key, std::int64_t fallback = 0) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number_integer()) {
        return fallback;
    }
    return it->get<std::int64_t>();
}

int ReadIntOr(const json& obj, const char* key, int fallback = 0) {
    return static_cast<int>(ReadInt64Or(obj, key, fallback));
}

bool ReadBoolOr(const json& obj, const char* key, bool fallback = false) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_boolean()) {
        return fallback;
    }
    return it->get<bool>();
}

} // namespace

std::vector<std::string> VpkSidecarClient::BuildArguments(const VpkBuildRequest& request) {
    std::vector<std::string> args;
    args.reserve(16);
    args.emplace_back("build");
    args.emplace_back("--source-vpk");
    args.push_back(request.source_vpk_path.string());
    args.emplace_back("--out-dir");
    args.push_back(request.output_dir.string());
    args.emplace_back("--profile");
    args.push_back(request.profile_path.string());
    if (!request.engine_facts_path.empty()) {
        args.emplace_back("--engine-facts");
        args.push_back(request.engine_facts_path.string());
    }
    if (!request.cache_dir.empty()) {
        args.emplace_back("--cache-dir");
        args.push_back(request.cache_dir.string());
    }
    if (!request.steam_build_id.empty()) {
        args.emplace_back("--build-id");
        args.push_back(request.steam_build_id);
    }
    if (!request.gameinfo_pgi_version.empty()) {
        args.emplace_back("--pgi-version");
        args.push_back(request.gameinfo_pgi_version);
    }
    if (request.dry_run) {
        args.emplace_back("--dry-run");
    }
    return args;
}

bool VpkSidecarClient::ParseProgressLine(
    std::string_view json_line,
    VpkProgressEvent* out,
    std::string* out_error) {
    if (!out) {
        if (out_error) *out_error = "Output pointer is null";
        return false;
    }
    json j;
    try {
        j = json::parse(json_line.begin(), json_line.end());
    } catch (const std::exception& ex) {
        if (out_error) *out_error = std::string("Invalid JSONL line: ") + ex.what();
        return false;
    }
    if (!j.is_object()) {
        if (out_error) *out_error = "JSONL line is not an object";
        return false;
    }
    const std::string event_type = ReadStringOr(j, "event");
    if (event_type.empty()) {
        if (out_error) *out_error = "JSONL line missing string field 'event'";
        return false;
    }

    VpkProgressEvent ev;
    ev.event_type = event_type;
    ev.stage = ReadStringOr(j, "stage");
    ev.path = ReadStringOr(j, "path");
    ev.action = ReadStringOr(j, "action");
    ev.detail = ReadStringOr(j, "detail");
    ev.message = ReadStringOr(j, "message");
    ev.cache_hit = ReadBoolOr(j, "cache_hit", false);

    ev.profile_id = ReadStringOr(j, "profile_id");
    ev.effective_vpk_mip_strip_k = ReadIntOr(j, "effective_vpk_mip_strip_k", 0);
    ev.vtex_stripped = ReadInt64Or(j, "vtex_stripped", 0);
    ev.vtex_vram_saved_bytes_est = ReadInt64Or(j, "vtex_vram_saved_bytes_est", 0);
    ev.vmdl_lod_shifted = ReadInt64Or(j, "vmdl_lod_shifted", 0);
    ev.vpcf_pruned = ReadInt64Or(j, "vpcf_pruned", 0);
    ev.vcss_patched = ReadInt64Or(j, "vcss_patched", 0);
    ev.cache_hits = ReadInt64Or(j, "cache_hits", 0);
    ev.cache_misses = ReadInt64Or(j, "cache_misses", 0);
    ev.skipped_fail_closed = ReadInt64Or(j, "skipped_fail_closed", 0);
    ev.build_duration_ms = ReadInt64Or(j, "build_duration_ms", 0);

    *out = std::move(ev);
    return true;
}

bool VpkSidecarClient::ParseManifestJson(
    std::string_view json_text,
    VpkBuildManifest* out,
    std::string* out_error) {
    if (!out) {
        if (out_error) *out_error = "Output pointer is null";
        return false;
    }
    json j;
    try {
        j = json::parse(json_text.begin(), json_text.end());
    } catch (const std::exception& ex) {
        if (out_error) *out_error = std::string("Invalid manifest JSON: ") + ex.what();
        return false;
    }
    if (!j.is_object()) {
        if (out_error) *out_error = "Manifest JSON is not an object";
        return false;
    }

    VpkBuildManifest m;
    m.pipeline_version = ReadStringOr(j, "pipeline_version");
    m.steam_app_id = ReadInt64Or(j, "steam_app_id", 0);
    m.steam_build_id = ReadStringOr(j, "steam_build_id");
    m.gameinfo_pgi_version = ReadStringOr(j, "gameinfo_pgi_version");
    m.source_vpk_size = ReadInt64Or(j, "source_vpk_size", 0);
    m.profile_id = ReadStringOr(j, "profile_id");
    m.profile_sha256 = ReadStringOr(j, "profile_sha256");
    m.effective_vpk_mip_strip_k = ReadIntOr(j, "effective_vpk_mip_strip_k", 0);

    if (const auto stats_it = j.find("stats"); stats_it != j.end() && stats_it->is_object()) {
        m.vtex_stripped = ReadInt64Or(*stats_it, "vtex_stripped", 0);
        m.vtex_vram_saved_bytes_est = ReadInt64Or(*stats_it, "vtex_vram_saved_bytes_est", 0);
        m.vmdl_lod_shifted = ReadInt64Or(*stats_it, "vmdl_lod_shifted", 0);
        m.vpcf_pruned = ReadInt64Or(*stats_it, "vpcf_pruned", 0);
        m.vcss_patched = ReadInt64Or(*stats_it, "vcss_patched", 0);
        m.cache_hits = ReadInt64Or(*stats_it, "cache_hits", 0);
        m.cache_misses = ReadInt64Or(*stats_it, "cache_misses", 0);
        m.skipped_fail_closed = ReadInt64Or(*stats_it, "skipped_fail_closed", 0);
        m.build_duration_ms = ReadInt64Or(*stats_it, "build_duration_ms", 0);
    }

    if (const auto entries_it = j.find("entries"); entries_it != j.end() && entries_it->is_object()) {
        m.entry_count = entries_it->size();
    }

    *out = std::move(m);
    return true;
}

int VpkSidecarClient::ClampRuntimeMipBias(
    int requested_mip_bias,
    int effective_vpk_mip_strip_k,
    int proxy_mip_bias_floor) {
    constexpr int kMaxTotalBias = 4; // Sinner's Sacrifice light safety limit
    const int k_clamped = std::max(0, effective_vpk_mip_strip_k);
    const int proxy_clamped = std::max(0, proxy_mip_bias_floor);
    const int max_allowed = std::max(0, kMaxTotalBias - k_clamped - proxy_clamped);
    return std::clamp(requested_mip_bias, 0, max_allowed);
}

bool VpkSidecarClient::IsManifestFresh(
    const VpkBuildManifest& manifest,
    std::string_view current_steam_build_id,
    std::string_view current_pgi_version,
    std::int64_t current_source_vpk_size) {
    if (manifest.steam_app_id != 1422450) {
        return false;
    }
    if (manifest.source_vpk_size <= 0 || manifest.source_vpk_size != current_source_vpk_size) {
        return false;
    }
    if (!current_steam_build_id.empty() && manifest.steam_build_id != current_steam_build_id) {
        return false;
    }
    if (!current_pgi_version.empty() && manifest.gameinfo_pgi_version != current_pgi_version) {
        return false;
    }
    return true;
}

} // namespace opi

#include "opi/VpkSidecarClient.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

void Expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

bool ContainsPair(const std::vector<std::string>& args, const std::string& flag, const std::string& val) {
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == flag && args[i + 1] == val) {
            return true;
        }
    }
    return false;
}

bool ContainsFlag(const std::vector<std::string>& args, const std::string& flag) {
    for (const auto& a : args) {
        if (a == flag) return true;
    }
    return false;
}

} // namespace

int main() {
    // 1. BuildArguments
    opi::VpkBuildRequest req;
    req.source_vpk_path = "steam/game/citadel/pak01_dir.vpk";
    req.output_dir = "steam/game/citadel/opi_addons";
    req.profile_path = "data/vpk_profiles/conservative.json";
    req.engine_facts_path = "data/engine-facts.json";
    req.cache_dir = ".opi_state/vpk_cache";
    req.steam_build_id = "6965";
    req.gameinfo_pgi_version = "11368517";
    req.dry_run = true;

    const auto args = opi::VpkSidecarClient::BuildArguments(req);
    Expect(!args.empty() && args.front() == "build", "first arg must be build");
    Expect(ContainsPair(args, "--source-vpk", "steam/game/citadel/pak01_dir.vpk"), "missing --source-vpk");
    Expect(ContainsPair(args, "--out-dir", "steam/game/citadel/opi_addons"), "missing --out-dir");
    Expect(ContainsPair(args, "--profile", "data/vpk_profiles/conservative.json"), "missing --profile");
    Expect(ContainsPair(args, "--engine-facts", "data/engine-facts.json"), "missing --engine-facts");
    Expect(ContainsPair(args, "--cache-dir", ".opi_state/vpk_cache"), "missing --cache-dir");
    Expect(ContainsPair(args, "--build-id", "6965"), "missing --build-id");
    Expect(ContainsPair(args, "--pgi-version", "11368517"), "missing --pgi-version");
    Expect(ContainsFlag(args, "--dry-run"), "missing --dry-run");

    // 2. ParseProgressLine (stage, entry, summary, malformed)
    opi::VpkProgressEvent ev;
    std::string err;
    Expect(opi::VpkSidecarClient::ParseProgressLine(
               R"({"event":"stage","stage":"scan","message":"Opening VPK"})", &ev, &err),
           "stage line should parse");
    Expect(ev.event_type == "stage" && ev.stage == "scan" && ev.message == "Opening VPK", "stage fields mismatch");

    Expect(opi::VpkSidecarClient::ParseProgressLine(
               R"({"event":"entry","path":"materials/world/a.vtex_c","action":"strip_k1","cache_hit":true,"detail":"WORLD"})",
               &ev, &err),
           "entry line should parse");
    Expect(ev.event_type == "entry" && ev.cache_hit && ev.action == "strip_k1" && ev.detail == "WORLD",
           "entry fields mismatch");

    Expect(opi::VpkSidecarClient::ParseProgressLine(
               R"({"event":"summary","profile_id":"conservative","effective_vpk_mip_strip_k":1,"vtex_stripped":2,"vtex_vram_saved_bytes_est":524288,"vmdl_lod_shifted":1,"vpcf_pruned":1,"vcss_patched":1,"cache_hits":6,"cache_misses":0,"skipped_fail_closed":1,"build_duration_ms":420})",
               &ev, &err),
           "summary line should parse");
    Expect(ev.effective_vpk_mip_strip_k == 1 && ev.vtex_stripped == 2 && ev.vtex_vram_saved_bytes_est == 524288 &&
               ev.cache_hits == 6 && ev.build_duration_ms == 420,
           "summary fields mismatch");

    Expect(!opi::VpkSidecarClient::ParseProgressLine("{bad json", &ev, &err), "malformed json must fail");
    Expect(!opi::VpkSidecarClient::ParseProgressLine(R"({"stage":"scan"})", &ev, &err), "missing event must fail");
    Expect(!opi::VpkSidecarClient::ParseProgressLine("[1,2,3]", &ev, &err), "non-object json must fail");

    // 3. ParseManifestJson + IsManifestFresh
    const std::string manifest_json = R"({
        "pipeline_version": "0.2.0",
        "steam_app_id": 1422450,
        "steam_build_id": "6965",
        "gameinfo_pgi_version": "11368517",
        "source_vpk_size": 1234567,
        "profile_id": "conservative",
        "profile_sha256": "abc123",
        "effective_vpk_mip_strip_k": 1,
        "stats": {
            "vtex_stripped": 10,
            "vtex_vram_saved_bytes_est": 2621440,
            "vmdl_lod_shifted": 4,
            "vpcf_pruned": 3,
            "vcss_patched": 2,
            "cache_hits": 5,
            "cache_misses": 14,
            "skipped_fail_closed": 8,
            "build_duration_ms": 950
        },
        "entries": {
            "materials/world/a.vtex_c": {"src_crc32": 1},
            "models/props/b.vmdl_c": {"src_crc32": 2}
        }
    })";
    opi::VpkBuildManifest m;
    Expect(opi::VpkSidecarClient::ParseManifestJson(manifest_json, &m, &err), "manifest should parse");
    Expect(m.pipeline_version == "0.2.0" && m.steam_app_id == 1422450 && m.entry_count == 2,
           "manifest top-level mismatch");
    Expect(m.vtex_stripped == 10 && m.vmdl_lod_shifted == 4 && m.vpcf_pruned == 3 && m.vcss_patched == 2,
           "manifest stats mismatch");
    Expect(!opi::VpkSidecarClient::ParseManifestJson("not json", &m, &err), "invalid manifest must fail");

    Expect(opi::VpkSidecarClient::IsManifestFresh(m, "6965", "11368517", 1234567), "manifest should be fresh");
    Expect(!opi::VpkSidecarClient::IsManifestFresh(m, "6966", "11368517", 1234567), "build id drift must be stale");
    Expect(!opi::VpkSidecarClient::IsManifestFresh(m, "6965", "99999999", 1234567), "pgi drift must be stale");
    Expect(!opi::VpkSidecarClient::IsManifestFresh(m, "6965", "11368517", 999), "size drift must be stale");

    // 4. Sinner's Sacrifice mip bias coupling (K_vpk + mip_bias + floor(proxyBias) <= 4)
    Expect(opi::VpkSidecarClient::ClampRuntimeMipBias(4, 0, 0) == 4, "K=0 allows bias 4");
    Expect(opi::VpkSidecarClient::ClampRuntimeMipBias(4, 1, 0) == 3, "K=1 clamps bias 4 -> 3");
    Expect(opi::VpkSidecarClient::ClampRuntimeMipBias(4, 2, 0) == 2, "K=2 clamps bias 4 -> 2");
    Expect(opi::VpkSidecarClient::ClampRuntimeMipBias(3, 2, 1) == 1, "K=2 + proxy=1 clamps bias 3 -> 1");
    Expect(opi::VpkSidecarClient::ClampRuntimeMipBias(3, 3, 2) == 0, "excess K+proxy clamps to 0");
    Expect(opi::VpkSidecarClient::ClampRuntimeMipBias(-2, 1, 0) == 0, "negative bias clamps to 0");

    std::cout << "vpk_sidecar_client_test: PASS\n";
    return 0;
}

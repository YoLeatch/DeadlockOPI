#include "opi/PrivacySanitizer.hpp"

#include <nlohmann/json.hpp>

#include <regex>
#include <set>

namespace opi {
namespace {

using json = nlohmann::json;

const std::set<std::string> kTopAllowlist = {
    "schema_version",
    "deadlock_buildid",
    "benchmark_mode",
    "scenario_id",
    "warmup_discarded",
    "abba_verified",
    "thermal_invalidated",
    "layers_tested",
    "baseline",
    "candidate",
    "delta",
    "bottleneck_before",
    "bottleneck_after",
    "decision",
    "hardware_class"
};

const std::set<std::string> kSummaryAllowlist = {
    "sample_frames",
    "excluded_events_count",
    "duration_sec",
    "fps_avg",
    "fps_1pct_low_avg",
    "fps_1pct_low_integral",
    "fps_01pct_low_avg",
    "frametime_p99_ms",
    "cpu_busy_median_ms",
    "gpu_busy_median_ms",
    "vram_peak_mb",
    "pso_compile_count",
    "ui_decay_ratio_min35_over_min5"
};

const std::set<std::string> kDeltaAllowlist = {
    "fps_avg_pct",
    "fps_1pct_low_avg_pct",
    "fps_1pct_low_integral_pct",
    "fps_01pct_low_avg_pct",
    "frametime_p99_ms_diff",
    "vram_peak_mb_diff",
    "noise_floor_1pct_low_pct",
    "effect_size_cohens_d"
};

const std::set<std::string> kHardwareAllowlist = {
    "profile_code",
    "cpu_vendor",
    "physical_cores",
    "gpu_vendor",
    "dedicated_vram_mb",
    "is_igpu",
    "total_ram_mb",
    "refresh_rate_hz"
};

json FilterObject(const json& src, const std::set<std::string>& allow, std::size_t& stripped) {
    json out = json::object();
    for (const auto& [k, v] : src.items()) {
        if (allow.count(k) == 0) {
            ++stripped;
            continue;
        }
        if (v.is_string() && PrivacySanitizer::ContainsForbiddenIdentifier(v.get<std::string>())) {
            ++stripped;
            continue;
        }
        out[k] = v;
    }
    return out;
}

} // namespace

bool PrivacySanitizer::ContainsForbiddenIdentifier(std::string_view text) {
    const std::string s(text);
    // SteamID64 pattern (17 digits starting with 7656119)
    static const std::regex kSteamIdRe(R"(7656119\d{10})");
    // Windows/POSIX user home paths
    static const std::regex kWinUserRe(R"([A-Za-z]:\\Users\\)", std::regex::icase);
    static const std::regex kPosixUserRe(R"(/home/[^/\s]+)");
    // Auth tokens / secrets
    static const std::regex kTokenRe(R"((Bearer\s+\S+|GH_TOKEN|ghp_\w+|tunnel_token))", std::regex::icase);

    return std::regex_search(s, kSteamIdRe) ||
           std::regex_search(s, kWinUserRe) ||
           std::regex_search(s, kPosixUserRe) ||
           std::regex_search(s, kTokenRe);
}

SanitizeResult PrivacySanitizer::SanitizeScorecardJson(std::string_view raw_json) {
    SanitizeResult res;
    try {
        const json src = json::parse(raw_json.begin(), raw_json.end());
        if (!src.is_object()) {
            res.error = "Root JSON must be an object";
            return res;
        }
        json out = json::object();
        for (const auto& [k, v] : src.items()) {
            if (kTopAllowlist.count(k) == 0) {
                ++res.stripped_fields;
                continue;
            }
            if ((k == "baseline" || k == "candidate") && v.is_object()) {
                out[k] = FilterObject(v, kSummaryAllowlist, res.stripped_fields);
            } else if (k == "delta" && v.is_object()) {
                out[k] = FilterObject(v, kDeltaAllowlist, res.stripped_fields);
            } else if (k == "hardware_class" && v.is_object()) {
                out[k] = FilterObject(v, kHardwareAllowlist, res.stripped_fields);
            } else if (v.is_string() && ContainsForbiddenIdentifier(v.get<std::string>())) {
                ++res.stripped_fields;
            } else {
                out[k] = v;
            }
        }
        res.sanitized_json = out.dump(2) + "\n";
        if (ContainsForbiddenIdentifier(res.sanitized_json)) {
            res.sanitized_json.clear();
            res.error = "Sanitization verification failed: forbidden identifier remained";
            return res;
        }
        res.ok = true;
        return res;
    } catch (const std::exception& ex) {
        res.error = ex.what();
        return res;
    }
}

} // namespace opi

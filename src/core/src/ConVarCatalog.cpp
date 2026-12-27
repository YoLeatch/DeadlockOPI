#include "opi/ConVarCatalog.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <sstream>

namespace opi {
namespace {

using json = nlohmann::json;

FairPlayClass ParseFairPlayClass(std::string_view s) {
    if (s == "HARD_DENY") return FairPlayClass::HardDeny;
    if (s == "CAUTION_GATED") return FairPlayClass::CautionGated;
    if (s == "BLOCKED_ENGINE") return FairPlayClass::BlockedEngine;
    return FairPlayClass::Safe;
}

std::optional<double> TryParseDouble(std::string_view s) {
    std::string tmp(s);
    char* end = nullptr;
    const double val = std::strtod(tmp.c_str(), &end);
    if (end == tmp.c_str() || *end != '\0' || !std::isfinite(val)) {
        return std::nullopt;
    }
    return val;
}

std::string FormatNumericLike(double v, std::string_view original_type) {
    if (original_type == "int") {
        return std::to_string(static_cast<long long>(std::llround(v)));
    }
    std::ostringstream oss;
    oss << v;
    return oss.str();
}

std::optional<std::string> ReadFileString(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream oss;
    oss << in.rdbuf();
    return oss.str();
}

std::uint64_t ComputeSafePoolSizeMb(const HardwareProfile& hw, int vpk_mip_strip_k) {
    // 00-MASTER-ARCHITECTURE.md: pool_size as function of (VRAM budget, MipStrip_K); never 256 MB without mip-stripping!
    const double vram = static_cast<double>(hw.dedicated_vram_mb > 0 ? hw.dedicated_vram_mb : 2048);
    std::uint64_t target = static_cast<std::uint64_t>(vram * 0.60);
    if (vpk_mip_strip_k >= 2) {
        target = std::max<std::uint64_t>(target, 384u);
    } else if (vpk_mip_strip_k == 1) {
        target = std::max<std::uint64_t>(target, 512u);
    } else {
        target = std::max<std::uint64_t>(target, 768u);
    }
    return std::min<std::uint64_t>(target, 4096u);
}

} // namespace

bool ConVarEntry::HasFlag(std::string_view flag) const {
    return std::find(flags.begin(), flags.end(), flag) != flags.end();
}

bool ConVarCatalog::LoadFromFiles(
    const std::filesystem::path& catalog_path,
    const std::filesystem::path& policy_path,
    std::string* out_error) {
    const auto cat_text = ReadFileString(catalog_path);
    if (!cat_text) {
        if (out_error) *out_error = "Failed to read catalog file: " + catalog_path.string();
        return false;
    }
    const auto pol_text = ReadFileString(policy_path);
    if (!pol_text) {
        if (out_error) *out_error = "Failed to read policy file: " + policy_path.string();
        return false;
    }
    return LoadFromJsonStrings(*cat_text, *pol_text, out_error);
}

bool ConVarCatalog::LoadFromJsonStrings(
    std::string_view catalog_json,
    std::string_view policy_json,
    std::string* out_error) {
    try {
        const json pol = json::parse(policy_json.begin(), policy_json.end());
        FairPlayPolicy parsed_policy;

        auto load_set = [](const json& obj, const char* key, std::set<std::string>& dst) {
            if (!obj.contains(key) || !obj[key].is_array()) return;
            for (const auto& item : obj[key]) {
                if (item.is_string()) dst.insert(item.get<std::string>());
            }
        };

        load_set(pol, "unverified_pgi_sections", parsed_policy.unverified_pgi_sections);
        load_set(pol, "protected_filesystem_keys", parsed_policy.protected_filesystem_keys);
        load_set(pol, "protected_root_keys", parsed_policy.protected_root_keys);
        load_set(pol, "hard_deny_convars", parsed_policy.hard_deny_convars);
        load_set(pol, "placebo_dead_flags", parsed_policy.placebo_dead_flags);
        load_set(pol, "placebo_dead_convars", parsed_policy.placebo_dead_convars);
        load_set(pol, "video_txt_only_keys", parsed_policy.video_txt_only_keys);
        load_set(pol, "video_txt_mirror_keys", parsed_policy.video_txt_mirror_keys);
        load_set(pol, "disallowed_third_party_tools", parsed_policy.disallowed_third_party_tools);

        if (pol.contains("caution_gated_convars") && pol["caution_gated_convars"].is_object()) {
            for (const auto& [k, v] : pol["caution_gated_convars"].items()) {
                CautionGateRule rule;
                rule.hold_out_of_defaults = v.value("hold_out_of_defaults", false);
                rule.deny_below_min = v.value("deny_below_min", false);
                rule.reason = v.value("reason", "");
                if (v.contains("min_allowed") && v["min_allowed"].is_number()) {
                    rule.min_allowed = v["min_allowed"].get<double>();
                }
                parsed_policy.caution_gated_convars[k] = std::move(rule);
            }
        }

        if (pol.contains("safe_ceilings") && pol["safe_ceilings"].is_object()) {
            for (const auto& [k, v] : pol["safe_ceilings"].items()) {
                if (v.contains("max_without_vpk") && v["max_without_vpk"].is_number()) {
                    parsed_policy.safe_max_without_vpk[k] = v["max_without_vpk"].get<double>();
                }
                if (v.contains("min") && v["min"].is_number()) {
                    parsed_policy.safe_min_ceilings[k] = v["min"].get<double>();
                }
            }
        }

        const json cat = json::parse(catalog_json.begin(), catalog_json.end());
        BuildInfo binfo;
        if (cat.contains("game_build") && cat["game_build"].is_object()) {
            const auto& gb = cat["game_build"];
            binfo.client_version = gb.value("client_version", 0u);
            binfo.source_revision = gb.value("source_revision", 0u);
            binfo.version_date = gb.value("version_date", "");
        }

        std::map<std::string, ConVarEntry> loaded;
        if (cat.contains("convars") && cat["convars"].is_object()) {
            for (const auto& [name, v] : cat["convars"].items()) {
                ConVarEntry e;
                e.name = name;
                e.value_type = v.value("t", "string");
                e.default_value = v.value("d", "");
                if (v.contains("f") && v["f"].is_array()) {
                    for (const auto& fl : v["f"]) {
                        if (fl.is_string()) e.flags.push_back(fl.get<std::string>());
                    }
                }
                if (v.contains("tg") && v["tg"].is_array()) {
                    for (const auto& tg : v["tg"]) {
                        if (tg.is_string()) e.target_files.push_back(tg.get<std::string>());
                    }
                }
                e.fairplay_class = ParseFairPlayClass(v.value("fp", "SAFE"));
                if (v.contains("min") && v["min"].is_number()) e.min_value = v["min"].get<double>();
                if (v.contains("max") && v["max"].is_number()) e.max_value = v["max"].get<double>();
                if (auto it = parsed_policy.safe_max_without_vpk.find(name); it != parsed_policy.safe_max_without_vpk.end()) {
                    e.safe_max_without_vpk = it->second;
                }
                if (auto it = parsed_policy.safe_min_ceilings.find(name); it != parsed_policy.safe_min_ceilings.end()) {
                    e.safe_min_override = it->second;
                }
                loaded[name] = std::move(e);
            }
        }

        policy_ = std::move(parsed_policy);
        build_info_ = std::move(binfo);
        entries_ = std::move(loaded);
        return true;
    } catch (const std::exception& ex) {
        if (out_error) *out_error = ex.what();
        return false;
    }
}

std::optional<PresetDefinition> ConVarCatalog::LoadPresetFile(
    const std::filesystem::path& preset_path,
    std::string* out_error) {
    const auto text = ReadFileString(preset_path);
    if (!text) {
        if (out_error) *out_error = "Failed to read preset file: " + preset_path.string();
        return std::nullopt;
    }
    try {
        const json j = json::parse(*text);
        PresetDefinition p;
        p.id = j.at("id").get<std::string>();
        p.name = j.value("name", p.id);
        p.description = j.value("description", "");
        if (j.contains("target_profiles") && j["target_profiles"].is_array()) {
            for (const auto& t : j["target_profiles"]) {
                if (t.is_string()) p.target_profiles.push_back(t.get<std::string>());
            }
        }
        if (j.contains("convars") && j["convars"].is_object()) {
            for (const auto& [k, v] : j["convars"].items()) {
                p.convars[k] = v.is_string() ? v.get<std::string>() : v.dump();
            }
        }
        if (j.contains("video_settings") && j["video_settings"].is_object()) {
            for (const auto& [k, v] : j["video_settings"].items()) {
                p.video_settings[k] = v.is_string() ? v.get<std::string>() : v.dump();
            }
        }
        if (j.contains("launch_options") && j["launch_options"].is_array()) {
            for (const auto& fl : j["launch_options"]) {
                if (fl.is_string()) p.launch_options.push_back(fl.get<std::string>());
            }
        }
        if (j.contains("os_topology_hint") && j["os_topology_hint"].is_object()) {
            const auto& h = j["os_topology_hint"];
            p.prefer_soft_cpusets = h.value("prefer_soft_cpusets", false);
            p.disable_eco_qos = h.value("disable_eco_qos", true);
            p.priority_class = h.value("priority_class", "ABOVE_NORMAL");
        }
        return p;
    } catch (const std::exception& ex) {
        if (out_error) *out_error = ex.what();
        return std::nullopt;
    }
}

std::vector<PresetDefinition> ConVarCatalog::LoadPresetsFromDirectory(
    const std::filesystem::path& dir_path) {
    std::vector<PresetDefinition> out;
    std::error_code ec;
    if (!std::filesystem::exists(dir_path, ec)) {
        return out;
    }
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir_path, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".json") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) {
        if (auto p = LoadPresetFile(f)) {
            out.push_back(std::move(*p));
        }
    }
    return out;
}

const ConVarEntry* ConVarCatalog::Find(std::string_view name) const {
    if (auto it = entries_.find(std::string(name)); it != entries_.end()) {
        return &it->second;
    }
    return nullptr;
}

ResolvedConfigPlan ConVarCatalog::ResolvePreset(
    const PresetDefinition& preset,
    const HardwareProfile& hw,
    int vpk_mip_strip_k) const {
    ResolvedConfigPlan plan;
    plan.preset_id = preset.id;

    // Copy explicit video_settings first, then validate/clamp setting.r_texture_stream_mip_bias.
    plan.video_settings = preset.video_settings;
    plan.video_settings.erase("VendorID");
    plan.video_settings.erase("DeviceID");

    // Strip any dead Source 1 launch flags.
    for (const auto& flag : preset.launch_options) {
        if (policy_.placebo_dead_flags.count(flag) > 0) {
            plan.removed_placebo_flags.push_back(flag);
        } else {
            plan.launch_options.push_back(flag);
        }
    }

    for (const auto& [name, raw_val] : preset.convars) {
        if (policy_.hard_deny_convars.count(name) > 0) {
            plan.rejected_entries.push_back({name, raw_val, "HARD_DENY_FAIRPLAY", "Bloqueado pela Linha Vermelha Fair-Play."});
            continue;
        }
        if (policy_.placebo_dead_convars.count(name) > 0) {
            plan.rejected_entries.push_back({name, raw_val, "PLACEBO_DEAD", "Flag/ConVar morta ou placebo de Source 1."});
            continue;
        }
        if (policy_.video_txt_only_keys.count(name) > 0) {
            plan.video_settings["setting." + name] = raw_val;
            continue;
        }

        const ConVarEntry* entry = Find(name);
        if (!entry) {
            plan.rejected_entries.push_back({name, raw_val, "MISSING_IN_DUMP", "Ausente no dump Source 2 do build atual."});
            continue;
        }
        if (entry->HasFlag("gameinfo_cannot_override")) {
            plan.rejected_entries.push_back({name, raw_val, "FLAG_CANNOT_OVERRIDE", "Possui flag gameinfo_cannot_override."});
            continue;
        }
        if (entry->HasFlag("cheat")) {
            plan.rejected_entries.push_back({name, raw_val, "FLAG_CHEAT", "Possui flag cheat."});
            continue;
        }
        if (entry->HasFlag("replicated")) {
            plan.rejected_entries.push_back({name, raw_val, "FLAG_REPLICATED", "ConVar replicated é autoritativa do servidor."});
            continue;
        }

        std::string final_val = raw_val;
        if (name == "r_texture_pool_size" && raw_val == "auto") {
            final_val = std::to_string(ComputeSafePoolSizeMb(hw, vpk_mip_strip_k));
        }

        // Caution-gated checks (Doorman, r_farz < 7000, r_particle_max_detail_level >= 1, etc.).
        if (auto it = policy_.caution_gated_convars.find(name); it != policy_.caution_gated_convars.end()) {
            const auto& rule = it->second;
            if (rule.hold_out_of_defaults) {
                plan.rejected_entries.push_back({name, raw_val, "CAUTION_GATED", rule.reason});
                continue;
            }
            if (rule.min_allowed.has_value()) {
                if (const auto num = TryParseDouble(final_val)) {
                    if (*num < *rule.min_allowed) {
                        if (rule.deny_below_min) {
                            plan.rejected_entries.push_back({name, raw_val, "HARD_DENY_FAIRPLAY", rule.reason});
                            continue;
                        }
                        final_val = FormatNumericLike(*rule.min_allowed, entry->value_type);
                        plan.rejected_entries.push_back({name, raw_val, "CLAMPED", rule.reason});
                    }
                }
            }
        }

        // Engine min/max clamping.
        if (const auto num = TryParseDouble(final_val)) {
            double v = *num;
            bool clamped = false;
            if (entry->min_value.has_value() && v < *entry->min_value) {
                v = *entry->min_value;
                clamped = true;
            }
            if (entry->max_value.has_value() && v > *entry->max_value) {
                v = *entry->max_value;
                clamped = true;
            }
            if (entry->safe_min_override.has_value() && v < *entry->safe_min_override) {
                v = *entry->safe_min_override;
                clamped = true;
            }
            if (name == "r_texture_stream_mip_bias") {
                // Reconciled invariant: K_vpk + mip_bias <= 4 (Sinner's Sacrifice lights safety).
                const double allowed_max = std::max(0.0, 4.0 - static_cast<double>(std::max(0, vpk_mip_strip_k)));
                if (v > allowed_max) {
                    v = allowed_max;
                    clamped = true;
                    plan.warnings.push_back("r_texture_stream_mip_bias limitado ao teto seguro <= 4 - K_vpk.");
                }
            } else if (entry->safe_max_without_vpk.has_value() && vpk_mip_strip_k == 0 && v > *entry->safe_max_without_vpk) {
                v = *entry->safe_max_without_vpk;
                clamped = true;
            }
            if (clamped) {
                final_val = FormatNumericLike(v, entry->value_type);
                plan.rejected_entries.push_back({name, raw_val, "CLAMPED", "Ajustado aos limites seguros do motor."});
            }
        }

        if (name == "r_texture_pool_size" && vpk_mip_strip_k == 0) {
            if (const auto num = TryParseDouble(final_val); num && *num < 768.0) {
                final_val = "768";
                plan.warnings.push_back("r_texture_pool_size elevado para piso seguro 768 MB sem mip-stripping VPK.");
            }
        }

        // Route archive ConVars strictly to machine_convars.vcfg.
        if (entry->HasFlag("archive")) {
            plan.machine_convars[name] = final_val;
        } else {
            plan.gameinfo_convars[name] = final_val;
            if (policy_.video_txt_mirror_keys.count(name) > 0) {
                plan.video_settings["setting." + name] = final_val;
            }
        }
    }

    // Also clamp setting.r_texture_stream_mip_bias if specified directly in video_settings.
    if (auto it = plan.video_settings.find("setting.r_texture_stream_mip_bias"); it != plan.video_settings.end()) {
        if (const auto num = TryParseDouble(it->second)) {
            const double allowed_max = std::max(0.0, 4.0 - static_cast<double>(std::max(0, vpk_mip_strip_k)));
            if (*num > allowed_max) {
                it->second = FormatNumericLike(allowed_max, "int");
                plan.rejected_entries.push_back({"setting.r_texture_stream_mip_bias", std::to_string(*num), "CLAMPED", "Teto seguro Sinner's Sacrifice (<= 4 - K_vpk)."});
            }
        }
    }

    return plan;
}

} // namespace opi

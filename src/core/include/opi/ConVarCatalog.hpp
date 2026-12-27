#pragma once

#include "opi/HardwareProfile.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace opi {

enum class FairPlayClass {
    Safe,
    CautionGated,
    HardDeny,
    BlockedEngine
};

struct ConVarEntry {
    std::string name;
    std::string value_type;
    std::string default_value;
    std::vector<std::string> flags;
    std::vector<std::string> target_files;
    FairPlayClass fairplay_class = FairPlayClass::Safe;
    std::optional<double> min_value;
    std::optional<double> max_value;
    std::optional<double> safe_max_without_vpk;
    std::optional<double> safe_min_override;

    bool HasFlag(std::string_view flag) const;
};

struct CautionGateRule {
    bool hold_out_of_defaults = false;
    std::optional<double> min_allowed;
    bool deny_below_min = false;
    std::string reason;
};

struct FairPlayPolicy {
    std::set<std::string> unverified_pgi_sections;
    std::set<std::string> protected_filesystem_keys;
    std::set<std::string> protected_root_keys;
    std::set<std::string> hard_deny_convars;
    std::map<std::string, CautionGateRule> caution_gated_convars;
    std::set<std::string> placebo_dead_flags;
    std::set<std::string> placebo_dead_convars;
    std::set<std::string> video_txt_only_keys;
    std::set<std::string> video_txt_mirror_keys;
    std::set<std::string> disallowed_third_party_tools;
    std::map<std::string, double> safe_max_without_vpk;
    std::map<std::string, double> safe_min_ceilings;
};

struct PresetDefinition {
    std::string id;
    std::string name;
    std::string description;
    std::vector<std::string> target_profiles;
    std::map<std::string, std::string> convars;
    std::map<std::string, std::string> video_settings;
    std::vector<std::string> launch_options;
    bool prefer_soft_cpusets = false;
    bool disable_eco_qos = true;
    std::string priority_class = "ABOVE_NORMAL";
};

struct RejectedEntry {
    std::string key;
    std::string requested_value;
    std::string reason_code;
    std::string detail;
};

struct ResolvedConfigPlan {
    std::string preset_id;
    std::map<std::string, std::string> gameinfo_convars;
    std::map<std::string, std::string> machine_convars;
    std::map<std::string, std::string> video_settings;
    std::vector<std::string> launch_options;
    std::vector<std::string> removed_placebo_flags;
    std::vector<RejectedEntry> rejected_entries;
    std::vector<std::string> warnings;
};

struct BuildInfo {
    std::uint32_t client_version = 0;
    std::uint32_t source_revision = 0;
    std::string version_date;
};

class ConVarCatalog {
public:
    bool LoadFromFiles(
        const std::filesystem::path& catalog_path,
        const std::filesystem::path& policy_path,
        std::string* out_error = nullptr);

    bool LoadFromJsonStrings(
        std::string_view catalog_json,
        std::string_view policy_json,
        std::string* out_error = nullptr);

    static std::optional<PresetDefinition> LoadPresetFile(
        const std::filesystem::path& preset_path,
        std::string* out_error = nullptr);

    static std::vector<PresetDefinition> LoadPresetsFromDirectory(
        const std::filesystem::path& dir_path);

    const BuildInfo& GetBuildInfo() const { return build_info_; }
    const FairPlayPolicy& GetPolicy() const { return policy_; }
    const ConVarEntry* Find(std::string_view name) const;
    std::size_t Size() const { return entries_.size(); }

    ResolvedConfigPlan ResolvePreset(
        const PresetDefinition& preset,
        const HardwareProfile& hw,
        int vpk_mip_strip_k = 0) const;

private:
    BuildInfo build_info_;
    FairPlayPolicy policy_;
    std::map<std::string, ConVarEntry> entries_;
};

} // namespace opi

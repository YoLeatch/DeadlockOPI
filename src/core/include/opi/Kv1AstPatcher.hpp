#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace opi {

enum class Kv1NodeKind {
    Scalar,
    Block
};

struct Kv1Node {
    std::string leading_trivia;
    std::string key_raw;
    std::string key;
    bool key_quoted = false;
    std::string separator_trivia;
    Kv1NodeKind kind = Kv1NodeKind::Scalar;
    std::string value_raw;
    std::string value;
    bool value_quoted = false;
    std::string block_open_trivia;
    std::vector<Kv1Node> children;
    std::string trailing_trivia;
    std::size_t duplicate_index = 0;

    Kv1Node* FindFirstChild(std::string_view child_key);
    const Kv1Node* FindFirstChild(std::string_view child_key) const;
    std::vector<Kv1Node*> FindChildren(std::string_view child_key);
    std::vector<const Kv1Node*> FindChildren(std::string_view child_key) const;
};

struct Kv1Document {
    std::vector<Kv1Node> roots;
    std::string eof_trivia;

    Kv1Node* FindFirstRoot(std::string_view key);
    const Kv1Node* FindFirstRoot(std::string_view key) const;
};

struct Kv1ParseResult {
    bool ok = false;
    Kv1Document doc;
    std::string error;
    std::size_t error_line = 0;
};

struct Kv1MergeOptions {
    std::set<std::string> protected_sections;
    std::set<std::string> protected_root_keys;
    std::set<std::string> protected_filesystem_keys;
    std::vector<std::string> managed_search_paths; // optional; e.g. "citadel/opi_addons"
    bool ensure_mod_write_citadel = true;
    bool restore_usrlocal_if_missing = false;
    std::string begin_marker = "// BEGIN DeadlockOPI";
    std::string end_marker = "// END DeadlockOPI";
};

struct Kv1MergeResult {
    bool ok = false;
    std::string content;
    std::vector<std::string> warnings;
    std::vector<std::string> applied_keys;
    std::vector<std::string> preserved_valve_keys;
    std::vector<std::string> rejected_keys;
    bool dmm_conflict_detected = false;
    std::string error;
};

class Kv1AstPatcher {
public:
    static Kv1ParseResult Parse(std::string_view text);
    static std::string Serialize(const Kv1Document& doc);
    static std::string EscapeValue(std::string_view value);

    static Kv1MergeResult ThreeWayMergeGameInfo(
        std::string_view base_text,
        std::string_view target_text,
        const std::map<std::string, std::string>& desired_convars,
        const Kv1MergeOptions& options);

    static Kv1MergeResult PatchVideoTxt(
        std::string_view current_text,
        const std::map<std::string, std::string>& video_settings);

    static Kv1MergeResult PatchMachineConVars(
        std::string_view current_text,
        const std::map<std::string, std::string>& archive_convars);

    static Kv1MergeResult PatchLocalConfigLaunchOptions(
        std::string_view current_vdf,
        std::string_view app_id,
        const std::vector<std::string>& desired_flags,
        const std::set<std::string>& remove_flags);

    static std::optional<std::string> GetLocalConfigLaunchOptions(
        std::string_view current_vdf,
        std::string_view app_id);

    static std::vector<std::string> MergeLaunchOptionTokens(
        std::string_view existing_options,
        const std::vector<std::string>& add_or_replace_flags,
        const std::set<std::string>& remove_flags);
};

} // namespace opi

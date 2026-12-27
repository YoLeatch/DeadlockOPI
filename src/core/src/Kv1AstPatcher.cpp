#include "opi/Kv1AstPatcher.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace opi {
namespace {

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool ContainsIgnoreCase(const std::set<std::string>& s, std::string_view key) {
    for (const auto& item : s) {
        if (EqualsIgnoreCase(item, key)) {
            return true;
        }
    }
    return false;
}

std::string UnescapeQuoted(std::string_view raw_with_quotes) {
    if (raw_with_quotes.size() < 2 || raw_with_quotes.front() != '"' || raw_with_quotes.back() != '"') {
        return std::string(raw_with_quotes);
    }
    std::string out;
    out.reserve(raw_with_quotes.size() - 2);
    for (std::size_t i = 1; i + 1 < raw_with_quotes.size(); ++i) {
        const char ch = raw_with_quotes[i];
        if (ch == '\\' && i + 2 < raw_with_quotes.size()) {
            const char next = raw_with_quotes[i + 1];
            if (next == '"' || next == '\\') {
                out.push_back(next);
                ++i;
                continue;
            }
            if (next == 'n') {
                out.push_back('\n');
                ++i;
                continue;
            }
            if (next == 't') {
                out.push_back('\t');
                ++i;
                continue;
            }
            if (next == 'r') {
                out.push_back('\r');
                ++i;
                continue;
            }
        }
        out.push_back(ch);
    }
    return out;
}

class Kv1Parser {
public:
    explicit Kv1Parser(std::string_view text) : text_(text) {}

    Kv1ParseResult Run() {
        Kv1ParseResult res;
        while (true) {
            std::string trivia = ConsumeTrivia();
            if (pos_ >= text_.size()) {
                res.doc.eof_trivia = std::move(trivia);
                res.ok = true;
                return res;
            }
            if (text_[pos_] == '}') {
                res.error = "Unexpected closing brace '}' at root level";
                res.error_line = line_;
                return res;
            }
            Kv1Node node;
            if (!ParseNode(std::move(trivia), node, res.error, res.error_line)) {
                return res;
            }
            std::size_t dup = 0;
            for (const auto& existing : res.doc.roots) {
                if (EqualsIgnoreCase(existing.key, node.key)) {
                    ++dup;
                }
            }
            node.duplicate_index = dup;
            res.doc.roots.push_back(std::move(node));
        }
    }

private:
    std::string ConsumeTrivia() {
        const std::size_t start = pos_;
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                if (c == '\n') {
                    ++line_;
                }
                ++pos_;
                continue;
            }
            if (c == '/' && pos_ + 1 < text_.size() && text_[pos_ + 1] == '/') {
                pos_ += 2;
                while (pos_ < text_.size() && text_[pos_] != '\n') {
                    ++pos_;
                }
                continue;
            }
            break;
        }
        return std::string(text_.substr(start, pos_ - start));
    }

    bool ParseToken(std::string& raw, std::string& decoded, bool& quoted, std::string& err, std::size_t& err_line) {
        if (pos_ >= text_.size()) {
            err = "Unexpected end of input while reading token";
            err_line = line_;
            return false;
        }
        const std::size_t start = pos_;
        if (text_[pos_] == '"') {
            quoted = true;
            ++pos_;
            bool closed = false;
            while (pos_ < text_.size()) {
                const char c = text_[pos_];
                if (c == '\\' && pos_ + 1 < text_.size()) {
                    pos_ += 2;
                    continue;
                }
                if (c == '\n') {
                    ++line_;
                }
                if (c == '"') {
                    ++pos_;
                    closed = true;
                    break;
                }
                ++pos_;
            }
            if (!closed) {
                err = "Unterminated quoted string";
                err_line = line_;
                return false;
            }
            raw = std::string(text_.substr(start, pos_ - start));
            decoded = UnescapeQuoted(raw);
            return true;
        }

        quoted = false;
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '{' || c == '}') {
                break;
            }
            if (c == '/' && pos_ + 1 < text_.size() && text_[pos_ + 1] == '/') {
                break;
            }
            ++pos_;
        }
        if (pos_ == start) {
            err = std::string("Unexpected character '") + text_[pos_] + "'";
            err_line = line_;
            return false;
        }
        raw = std::string(text_.substr(start, pos_ - start));
        decoded = raw;
        return true;
    }

    bool ParseNode(std::string leading, Kv1Node& out, std::string& err, std::size_t& err_line) {
        out.leading_trivia = std::move(leading);
        if (!ParseToken(out.key_raw, out.key, out.key_quoted, err, err_line)) {
            return false;
        }
        out.separator_trivia = ConsumeTrivia();
        if (pos_ >= text_.size()) {
            err = "Unexpected EOF after key '" + out.key + "'";
            err_line = line_;
            return false;
        }
        if (text_[pos_] == '{') {
            out.kind = Kv1NodeKind::Block;
            out.block_open_trivia = "{";
            ++pos_;
            while (true) {
                std::string child_leading = ConsumeTrivia();
                if (pos_ >= text_.size()) {
                    err = "Unterminated block for key '" + out.key + "'";
                    err_line = line_;
                    return false;
                }
                if (text_[pos_] == '}') {
                    out.trailing_trivia = std::move(child_leading) + "}";
                    ++pos_;
                    return true;
                }
                Kv1Node child;
                if (!ParseNode(std::move(child_leading), child, err, err_line)) {
                    return false;
                }
                std::size_t dup = 0;
                for (const auto& existing : out.children) {
                    if (EqualsIgnoreCase(existing.key, child.key)) {
                        ++dup;
                    }
                }
                child.duplicate_index = dup;
                out.children.push_back(std::move(child));
            }
        }
        if (text_[pos_] == '}') {
            err = "Missing value for key '" + out.key + "' before '}'";
            err_line = line_;
            return false;
        }
        out.kind = Kv1NodeKind::Scalar;
        if (!ParseToken(out.value_raw, out.value, out.value_quoted, err, err_line)) {
            return false;
        }
        return true;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    std::size_t line_ = 1;
};

void SerializeNode(const Kv1Node& node, std::string& out) {
    out += node.leading_trivia;
    out += node.key_raw;
    out += node.separator_trivia;
    if (node.kind == Kv1NodeKind::Scalar) {
        out += node.value_raw;
    } else {
        out += node.block_open_trivia;
        for (const auto& child : node.children) {
            SerializeNode(child, out);
        }
        out += node.trailing_trivia;
    }
}

std::string DetectLineEnding(std::string_view text) {
    const auto crlf = text.find("\r\n");
    return (crlf != std::string_view::npos) ? "\r\n" : "\n";
}

std::string DetectChildIndent(const Kv1Node& block, std::string_view fallback) {
    for (const auto& child : block.children) {
        const auto nl = child.leading_trivia.rfind('\n');
        if (nl != std::string::npos) {
            std::string indent;
            for (std::size_t i = nl + 1; i < child.leading_trivia.size(); ++i) {
                const char c = child.leading_trivia[i];
                if (c == ' ' || c == '\t') {
                    indent.push_back(c);
                } else {
                    break;
                }
            }
            if (!indent.empty()) {
                return indent;
            }
        }
    }
    return std::string(fallback);
}

std::string DetectCloseIndent(const Kv1Node& block) {
    const auto nl = block.trailing_trivia.rfind('\n');
    if (nl == std::string::npos) {
        return {};
    }
    std::string indent;
    for (std::size_t i = nl + 1; i < block.trailing_trivia.size(); ++i) {
        const char c = block.trailing_trivia[i];
        if (c == ' ' || c == '\t') {
            indent.push_back(c);
        } else {
            break;
        }
    }
    return indent;
}

Kv1Node MakeScalarChild(
    const std::string& leading,
    const std::string& key,
    const std::string& separator,
    const std::string& value,
    bool quote_key = true,
    bool quote_value = true) {
    Kv1Node n;
    n.leading_trivia = leading;
    n.key = key;
    n.key_quoted = quote_key;
    n.key_raw = quote_key ? ("\"" + Kv1AstPatcher::EscapeValue(key) + "\"") : key;
    n.separator_trivia = separator;
    n.kind = Kv1NodeKind::Scalar;
    n.value = value;
    n.value_quoted = quote_value;
    n.value_raw = quote_value ? ("\"" + Kv1AstPatcher::EscapeValue(value) + "\"") : value;
    return n;
}

void InsertChildBeforeClosing(Kv1Node& block, Kv1Node child, const std::string& eol) {
    const std::string close_indent = DetectCloseIndent(block);
    if (child.leading_trivia.empty()) {
        child.leading_trivia = eol + DetectChildIndent(block, close_indent + "\t");
    }
    // Keep closing brace on its own line with original indentation.
    if (block.trailing_trivia.find('\n') == std::string::npos) {
        block.trailing_trivia = eol + close_indent + "}";
    } else if (block.trailing_trivia.front() != '\r' && block.trailing_trivia.front() != '\n') {
        block.trailing_trivia = eol + block.trailing_trivia;
    }
    block.children.push_back(std::move(child));
}

void SetOrInsertScalar(
    Kv1Node& block,
    const std::string& key,
    const std::string& value,
    const std::string& eol,
    bool quote_key,
    bool quote_value,
    Kv1MergeResult& report,
    bool record_applied = true) {
    if (auto* existing = block.FindFirstChild(key)) {
        if (existing->kind == Kv1NodeKind::Block) {
            report.warnings.push_back("Skipping scalar mutation on nested block key: " + key);
            report.rejected_keys.push_back(key);
            return;
        }
        existing->value = value;
        existing->value_quoted = quote_value;
        existing->value_raw = quote_value ? ("\"" + Kv1AstPatcher::EscapeValue(value) + "\"") : value;
        if (record_applied) {
            report.applied_keys.push_back(key);
        }
        return;
    }

    const std::string indent = DetectChildIndent(block, DetectCloseIndent(block) + "\t");
    InsertChildBeforeClosing(block, MakeScalarChild(eol + indent, key, "\t\t", value, quote_key, quote_value), eol);
    if (record_applied) {
        report.applied_keys.push_back(key);
    }
}

void RemoveManagedMarkerSection(
    std::string& closing_trivia_or_leading,
    std::string_view begin_marker,
    std::string_view end_marker) {
    const auto begin_pos = closing_trivia_or_leading.find(begin_marker);
    if (begin_pos == std::string::npos) {
        return;
    }
    const auto end_pos = closing_trivia_or_leading.find(end_marker, begin_pos);
    if (end_pos == std::string::npos) {
        return;
    }
    std::size_t after = end_pos + end_marker.size();
    while (after < closing_trivia_or_leading.size() &&
           (closing_trivia_or_leading[after] == '\r' || closing_trivia_or_leading[after] == '\n')) {
        ++after;
    }
    closing_trivia_or_leading.erase(begin_pos, after - begin_pos);
}

std::string FlagNameOfToken(std::string_view tok) {
    if (tok.empty()) {
        return {};
    }
    const auto eq = tok.find('=');
    return std::string(tok.substr(0, eq));
}

} // namespace

Kv1Node* Kv1Node::FindFirstChild(std::string_view child_key) {
    for (auto& c : children) {
        if (EqualsIgnoreCase(c.key, child_key)) {
            return &c;
        }
    }
    return nullptr;
}

const Kv1Node* Kv1Node::FindFirstChild(std::string_view child_key) const {
    for (const auto& c : children) {
        if (EqualsIgnoreCase(c.key, child_key)) {
            return &c;
        }
    }
    return nullptr;
}

std::vector<Kv1Node*> Kv1Node::FindChildren(std::string_view child_key) {
    std::vector<Kv1Node*> out;
    for (auto& c : children) {
        if (EqualsIgnoreCase(c.key, child_key)) {
            out.push_back(&c);
        }
    }
    return out;
}

std::vector<const Kv1Node*> Kv1Node::FindChildren(std::string_view child_key) const {
    std::vector<const Kv1Node*> out;
    for (const auto& c : children) {
        if (EqualsIgnoreCase(c.key, child_key)) {
            out.push_back(&c);
        }
    }
    return out;
}

Kv1Node* Kv1Document::FindFirstRoot(std::string_view key) {
    for (auto& r : roots) {
        if (EqualsIgnoreCase(r.key, key)) {
            return &r;
        }
    }
    return nullptr;
}

const Kv1Node* Kv1Document::FindFirstRoot(std::string_view key) const {
    for (const auto& r : roots) {
        if (EqualsIgnoreCase(r.key, key)) {
            return &r;
        }
    }
    return nullptr;
}

Kv1ParseResult Kv1AstPatcher::Parse(std::string_view text) {
    Kv1Parser parser(text);
    return parser.Run();
}

std::string Kv1AstPatcher::Serialize(const Kv1Document& doc) {
    std::string out;
    for (const auto& root : doc.roots) {
        SerializeNode(root, out);
    }
    out += doc.eof_trivia;
    return out;
}

std::string Kv1AstPatcher::EscapeValue(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (char c : value) {
        if (c == '\\' || c == '"') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    return out;
}

Kv1MergeResult Kv1AstPatcher::ThreeWayMergeGameInfo(
    std::string_view base_text,
    std::string_view target_text,
    const std::map<std::string, std::string>& desired_convars,
    const Kv1MergeOptions& options) {
    Kv1MergeResult result;
    const std::string eol = DetectLineEnding(target_text);

    auto target_parsed = Parse(target_text);
    if (!target_parsed.ok) {
        result.error = "Failed to parse target gameinfo.gi (line " +
                       std::to_string(target_parsed.error_line) + "): " + target_parsed.error;
        return result;
    }

    std::optional<Kv1Document> base_doc;
    if (!base_text.empty()) {
        auto bp = Parse(base_text);
        if (bp.ok) {
            base_doc = std::move(bp.doc);
        }
    }

    auto* game_info = target_parsed.doc.FindFirstRoot("GameInfo");
    if (!game_info || game_info->kind != Kv1NodeKind::Block) {
        result.error = "Missing root GameInfo block";
        return result;
    }

    // Track Valve-added ConVars in target compared to base.
    const Kv1Node* base_convars = nullptr;
    if (base_doc.has_value()) {
        if (const auto* bgi = base_doc->FindFirstRoot("GameInfo")) {
            base_convars = bgi->FindFirstChild("ConVars");
        }
    }

    // FileSystem checks & optional managed SearchPaths block (never removes third-party mods!).
    if (auto* fs_node = game_info->FindFirstChild("FileSystem")) {
        if (fs_node->kind == Kv1NodeKind::Block) {
            if (!fs_node->FindFirstChild("UserSettingsPathID") && options.restore_usrlocal_if_missing) {
                SetOrInsertScalar(*fs_node, "UserSettingsPathID", "USRLOCAL", eol, true, true, result, false);
                result.warnings.push_back("Restored missing UserSettingsPathID \"USRLOCAL\" to prevent Low Violence bug");
            }
            if (auto* sp = fs_node->FindFirstChild("SearchPaths"); sp && sp->kind == Kv1NodeKind::Block) {
                // Detect any existing OPI block or third-party addon paths.
                std::vector<Kv1Node> kept;
                kept.reserve(sp->children.size());
                bool in_opi_block = false;
                bool has_third_party_addon = false;
                bool has_mod_citadel = false;
                bool has_write_citadel = false;

                for (auto& child : sp->children) {
                    if (child.leading_trivia.find(options.begin_marker) != std::string::npos) {
                        in_opi_block = true;
                        if (child.leading_trivia.find(options.end_marker) != std::string::npos) {
                            in_opi_block = false;
                        }
                        continue;
                    }
                    if (in_opi_block) {
                        if (child.leading_trivia.find(options.end_marker) != std::string::npos ||
                            child.trailing_trivia.find(options.end_marker) != std::string::npos) {
                            in_opi_block = false;
                        }
                        continue;
                    }
                    if (EqualsIgnoreCase(child.key, "Game") &&
                        child.value.find("citadel/addons") != std::string::npos) {
                        has_third_party_addon = true;
                        result.dmm_conflict_detected = true;
                    }
                    if (EqualsIgnoreCase(child.key, "Mod") && EqualsIgnoreCase(child.value, "citadel")) {
                        has_mod_citadel = true;
                    }
                    if (EqualsIgnoreCase(child.key, "Write") && EqualsIgnoreCase(child.value, "citadel")) {
                        has_write_citadel = true;
                    }
                    kept.push_back(std::move(child));
                }

                // Also clean orphan markers sitting in trailing trivia before '}'.
                RemoveManagedMarkerSection(sp->trailing_trivia, options.begin_marker, options.end_marker);
                sp->children = std::move(kept);

                if (!options.managed_search_paths.empty()) {
                    const std::string indent = DetectChildIndent(*sp, DetectCloseIndent(*sp) + "\t");
                    std::size_t insert_at = 0;
                    for (std::size_t i = 0; i < sp->children.size(); ++i) {
                        if (EqualsIgnoreCase(sp->children[i].key, "Game") &&
                            EqualsIgnoreCase(sp->children[i].value, "citadel")) {
                            insert_at = i;
                            break;
                        }
                        insert_at = i + 1;
                    }

                    std::vector<Kv1Node> to_insert;
                    for (std::size_t i = 0; i < options.managed_search_paths.size(); ++i) {
                        std::string lead = eol + indent;
                        if (i == 0) {
                            lead = eol + indent + options.begin_marker + eol + indent;
                        }
                        Kv1Node game_node = MakeScalarChild(lead, "Game", "\t\t\t\t", options.managed_search_paths[i], false, false);
                        if (i + 1 == options.managed_search_paths.size()) {
                            // End marker sits cleanly after the last inserted entry via next node or trailing trivia.
                            if (insert_at < sp->children.size()) {
                                auto& next = sp->children[insert_at];
                                if (next.leading_trivia.find(options.end_marker) == std::string::npos) {
                                    next.leading_trivia = eol + indent + options.end_marker + next.leading_trivia;
                                }
                            } else {
                                sp->trailing_trivia = eol + indent + options.end_marker + sp->trailing_trivia;
                            }
                        }
                        to_insert.push_back(std::move(game_node));
                    }

                    if (options.ensure_mod_write_citadel) {
                        if (!has_mod_citadel) {
                            to_insert.push_back(MakeScalarChild(eol + indent, "Mod", "\t\t\t\t\t", "citadel", false, false));
                        }
                        if (!has_write_citadel) {
                            to_insert.push_back(MakeScalarChild(eol + indent, "Write", "\t\t\t\t", "citadel", false, false));
                        }
                        // Ensure end marker wraps Mod/Write too if added.
                        if (!has_mod_citadel || !has_write_citadel) {
                            RemoveManagedMarkerSection(sp->trailing_trivia, options.begin_marker, options.end_marker);
                            if (insert_at < sp->children.size()) {
                                RemoveManagedMarkerSection(sp->children[insert_at].leading_trivia, options.begin_marker, options.end_marker);
                                sp->children[insert_at].leading_trivia = eol + indent + options.end_marker + sp->children[insert_at].leading_trivia;
                            } else {
                                sp->trailing_trivia = eol + indent + options.end_marker + sp->trailing_trivia;
                            }
                        }
                    }

                    sp->children.insert(
                        sp->children.begin() + static_cast<std::ptrdiff_t>(insert_at),
                        to_insert.begin(),
                        to_insert.end());
                } else if (has_third_party_addon && options.ensure_mod_write_citadel && (!has_mod_citadel || !has_write_citadel)) {
                    result.warnings.push_back("Detected citadel/addons without Mod/Write citadel; recommend repairing SearchPaths");
                }
            }
        }
    }

    // Never mutate any protected UnverifiedPGI section or root key (we simply leave them untouched).
    auto* convars_node = game_info->FindFirstChild("ConVars");
    if (!convars_node) {
        Kv1Node created;
        created.leading_trivia = eol + eol + "\t";
        created.key = "ConVars";
        created.key_raw = "ConVars";
        created.separator_trivia = eol + "\t";
        created.kind = Kv1NodeKind::Block;
        created.block_open_trivia = "{";
        created.trailing_trivia = eol + "\t}";
        InsertChildBeforeClosing(*game_info, std::move(created), eol);
        convars_node = game_info->FindFirstChild("ConVars");
    }

    if (convars_node->kind != Kv1NodeKind::Block) {
        result.error = "GameInfo/ConVars is not a block";
        return result;
    }

    if (base_convars) {
        for (const auto& child : convars_node->children) {
            if (!base_convars->FindFirstChild(child.key) &&
                desired_convars.find(child.key) == desired_convars.end()) {
                result.preserved_valve_keys.push_back(child.key);
            }
        }
    }

    for (const auto& [key, val] : desired_convars) {
        if (ContainsIgnoreCase(options.protected_sections, key) ||
            ContainsIgnoreCase(options.protected_root_keys, key) ||
            ContainsIgnoreCase(options.protected_filesystem_keys, key)) {
            result.rejected_keys.push_back(key);
            result.warnings.push_back("Blocked protected key from ConVars merge: " + key);
            continue;
        }
        SetOrInsertScalar(*convars_node, key, val, eol, true, true, result);
    }

    result.content = Serialize(target_parsed.doc);
    // Validate round-trip re-parse before declaring success.
    const auto verify = Parse(result.content);
    if (!verify.ok) {
        result.error = "Internal error: merged gameinfo.gi failed re-parse: " + verify.error;
        result.content.clear();
        return result;
    }
    result.ok = true;
    return result;
}

Kv1MergeResult Kv1AstPatcher::PatchVideoTxt(
    std::string_view current_text,
    const std::map<std::string, std::string>& video_settings) {
    Kv1MergeResult result;
    const std::string eol = DetectLineEnding(current_text.empty() ? "\n" : current_text);
    const std::string input = current_text.empty() ? "\"video.cfg\"\n{\n}\n" : std::string(current_text);
    auto parsed = Parse(input);
    if (!parsed.ok) {
        result.error = "Failed to parse video.txt: " + parsed.error;
        return result;
    }
    Kv1Node* root = parsed.doc.FindFirstRoot("video.cfg");
    if (!root && !parsed.doc.roots.empty() && parsed.doc.roots.front().kind == Kv1NodeKind::Block) {
        root = &parsed.doc.roots.front();
    }
    if (!root || root->kind != Kv1NodeKind::Block) {
        result.error = "video.txt missing root config block";
        return result;
    }

    for (const auto& [key, val] : video_settings) {
        // Never overwrite GPU identity keys!
        if (EqualsIgnoreCase(key, "VendorID") || EqualsIgnoreCase(key, "DeviceID")) {
            result.rejected_keys.push_back(key);
            continue;
        }
        SetOrInsertScalar(*root, key, val, eol, true, true, result);
    }

    result.content = Serialize(parsed.doc);
    result.ok = Parse(result.content).ok;
    if (!result.ok) {
        result.error = "Merged video.txt failed re-parse";
    }
    return result;
}

Kv1MergeResult Kv1AstPatcher::PatchMachineConVars(
    std::string_view current_text,
    const std::map<std::string, std::string>& archive_convars) {
    Kv1MergeResult result;
    const std::string eol = DetectLineEnding(current_text.empty() ? "\n" : current_text);
    const std::string input = current_text.empty() ? "\"config\"\n{\n\t\"convars\"\n\t{\n\t}\n}\n" : std::string(current_text);
    auto parsed = Parse(input);
    if (!parsed.ok) {
        result.error = "Failed to parse machine_convars.vcfg: " + parsed.error;
        return result;
    }
    Kv1Node* root = parsed.doc.FindFirstRoot("config");
    if (!root && !parsed.doc.roots.empty() && parsed.doc.roots.front().kind == Kv1NodeKind::Block) {
        root = &parsed.doc.roots.front();
    }
    if (!root || root->kind != Kv1NodeKind::Block) {
        result.error = "machine_convars.vcfg missing root config block";
        return result;
    }
    Kv1Node* convars = root->FindFirstChild("convars");
    if (!convars) {
        Kv1Node created;
        created.leading_trivia = eol + "\t";
        created.key = "convars";
        created.key_raw = "\"convars\"";
        created.key_quoted = true;
        created.separator_trivia = eol + "\t";
        created.kind = Kv1NodeKind::Block;
        created.block_open_trivia = "{";
        created.trailing_trivia = eol + "\t}";
        InsertChildBeforeClosing(*root, std::move(created), eol);
        convars = root->FindFirstChild("convars");
    }
    if (convars->kind != Kv1NodeKind::Block) {
        result.error = "machine_convars.vcfg convars entry is not a block";
        return result;
    }

    for (const auto& [key, val] : archive_convars) {
        SetOrInsertScalar(*convars, key, val, eol, true, true, result);
    }

    result.content = Serialize(parsed.doc);
    result.ok = Parse(result.content).ok;
    if (!result.ok) {
        result.error = "Merged machine_convars.vcfg failed re-parse";
    }
    return result;
}

std::vector<std::string> Kv1AstPatcher::MergeLaunchOptionTokens(
    std::string_view existing_options,
    const std::vector<std::string>& add_or_replace_flags,
    const std::set<std::string>& remove_flags) {
    std::vector<std::string> raw_tokens;
    std::istringstream iss{std::string(existing_options)};
    std::string tok;
    while (iss >> tok) {
        raw_tokens.push_back(std::move(tok));
    }

    std::vector<std::string> tokens;
    for (std::size_t i = 0; i < raw_tokens.size(); ++i) {
        const std::string& cur = raw_tokens[i];
        const std::string lower_flag = FlagNameOfToken(cur);
        bool drop = false;
        for (const auto& rem : remove_flags) {
            if (EqualsIgnoreCase(lower_flag, rem)) {
                drop = true;
                break;
            }
        }
        if (drop && EqualsIgnoreCase(lower_flag, "-threads") &&
            i + 1 < raw_tokens.size() && !raw_tokens[i + 1].empty() &&
            raw_tokens[i + 1][0] != '-' && raw_tokens[i + 1][0] != '+') {
            ++i; // consume orphaned thread count argument
            continue;
        }
        // Replacing backend flag ensures -dx11 and -vulkan never coexist.
        if ((EqualsIgnoreCase(lower_flag, "-dx11") || EqualsIgnoreCase(lower_flag, "-vulkan"))) {
            for (const auto& add : add_or_replace_flags) {
                if (EqualsIgnoreCase(add, "-dx11") || EqualsIgnoreCase(add, "-vulkan")) {
                    drop = true;
                    break;
                }
            }
        }
        if (!drop) {
            tokens.push_back(cur);
        }
    }

    for (const auto& add : add_or_replace_flags) {
        const std::string name = FlagNameOfToken(add);
        bool exists = false;
        for (auto& existing : tokens) {
            if (EqualsIgnoreCase(FlagNameOfToken(existing), name)) {
                existing = add;
                exists = true;
                break;
            }
        }
        if (!exists) {
            tokens.push_back(add);
        }
    }
    return tokens;
}

std::optional<std::string> Kv1AstPatcher::GetLocalConfigLaunchOptions(
    std::string_view current_vdf,
    std::string_view app_id) {
    auto parsed = Parse(current_vdf);
    if (!parsed.ok) {
        return std::nullopt;
    }
    const Kv1Node* cur = parsed.doc.FindFirstRoot("UserLocalConfigStore");
    const std::string_view steps[] = {"Software", "Valve", "Steam", "apps", app_id};
    for (std::string_view step : steps) {
        if (!cur || cur->kind != Kv1NodeKind::Block) {
            return std::nullopt;
        }
        cur = cur->FindFirstChild(step);
    }
    if (!cur || cur->kind != Kv1NodeKind::Block) {
        return std::nullopt;
    }
    if (const auto* lo = cur->FindFirstChild("LaunchOptions"); lo && lo->kind == Kv1NodeKind::Scalar) {
        return lo->value;
    }
    return std::string{};
}

Kv1MergeResult Kv1AstPatcher::PatchLocalConfigLaunchOptions(
    std::string_view current_vdf,
    std::string_view app_id,
    const std::vector<std::string>& desired_flags,
    const std::set<std::string>& remove_flags) {
    Kv1MergeResult result;
    const std::string eol = DetectLineEnding(current_vdf);
    auto parsed = Parse(current_vdf);
    if (!parsed.ok) {
        result.error = "Failed to parse localconfig.vdf: " + parsed.error;
        return result;
    }

    auto ensure_block = [&](Kv1Node& parent, const std::string& name) -> Kv1Node& {
        if (auto* existing = parent.FindFirstChild(name)) {
            return *existing;
        }
        const std::string indent = DetectChildIndent(parent, DetectCloseIndent(parent) + "\t");
        Kv1Node created;
        created.leading_trivia = eol + indent;
        created.key = name;
        created.key_raw = "\"" + name + "\"";
        created.key_quoted = true;
        created.separator_trivia = eol + indent;
        created.kind = Kv1NodeKind::Block;
        created.block_open_trivia = "{";
        created.trailing_trivia = eol + indent + "}";
        InsertChildBeforeClosing(parent, std::move(created), eol);
        return *parent.FindFirstChild(name);
    };

    Kv1Node* root = parsed.doc.FindFirstRoot("UserLocalConfigStore");
    if (!root || root->kind != Kv1NodeKind::Block) {
        result.error = "localconfig.vdf missing UserLocalConfigStore block";
        return result;
    }
    Kv1Node& sw = ensure_block(*root, "Software");
    Kv1Node& valve = ensure_block(sw, "Valve");
    Kv1Node& steam = ensure_block(valve, "Steam");
    Kv1Node& apps = ensure_block(steam, "apps");
    Kv1Node& app = ensure_block(apps, std::string(app_id));

    std::string existing;
    if (auto* lo = app.FindFirstChild("LaunchOptions"); lo && lo->kind == Kv1NodeKind::Scalar) {
        existing = lo->value;
    }
    const auto merged_tokens = MergeLaunchOptionTokens(existing, desired_flags, remove_flags);
    std::string joined;
    for (std::size_t i = 0; i < merged_tokens.size(); ++i) {
        if (i > 0) {
            joined.push_back(' ');
        }
        joined += merged_tokens[i];
    }
    SetOrInsertScalar(app, "LaunchOptions", joined, eol, true, true, result);

    result.content = Serialize(parsed.doc);
    result.ok = Parse(result.content).ok;
    if (!result.ok) {
        result.error = "Merged localconfig.vdf failed re-parse";
    }
    return result;
}

} // namespace opi

#include "opi/SettingsStore.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <sstream>

namespace opi {
namespace {

using json = nlohmann::json;

} // namespace

SettingsStore::SettingsStore(std::filesystem::path settings_path)
    : path_(std::move(settings_path)) {}

std::string SettingsStore::Serialize(const OpiSettings& s) {
    json j;
    j["schema_version"] = s.schema_version;
    j["ui_suspend_during_game"] = s.ui_suspend_during_game;
    j["etw_polling_ms_session"] = s.etw_polling_ms_session;
    j["etw_flush_ms_session"] = s.etw_flush_ms_session;
    j["etw_flush_ms_benchmark"] = s.etw_flush_ms_benchmark;
    j["telemetry_backend"] = s.telemetry_backend;
    j["benchmark_fallback_mode"] = s.benchmark_fallback_mode;
    j["enable_experimental_layers"] = s.enable_experimental_layers;
    j["auto_quarantine_on_steam_patch"] = s.auto_quarantine_on_steam_patch;
    j["privacy_export_strip_all_ids"] = s.privacy_export_strip_all_ids;
    j["active_snapshot_id"] = s.active_snapshot_id;
    j["active_preset_id"] = s.active_preset_id;
    j["active_account_id"] = s.active_account_id; // Always JSON string
    return j.dump(2) + "\n";
}

bool SettingsStore::Deserialize(std::string_view json_text, OpiSettings& out, std::string* out_error) {
    try {
        const json j = json::parse(json_text.begin(), json_text.end());
        OpiSettings s;
        s.schema_version = j.value("schema_version", 1u);
        s.ui_suspend_during_game = j.value("ui_suspend_during_game", true);
        s.etw_polling_ms_session = j.value("etw_polling_ms_session", 500u);
        s.etw_flush_ms_session = j.value("etw_flush_ms_session", 250u);
        s.etw_flush_ms_benchmark = j.value("etw_flush_ms_benchmark", 32u);
        s.telemetry_backend = j.value("telemetry_backend", "auto");
        s.benchmark_fallback_mode = j.value("benchmark_fallback_mode", "replay_auto_then_semi_then_botmatch");
        s.enable_experimental_layers = j.value("enable_experimental_layers", false);
        s.auto_quarantine_on_steam_patch = j.value("auto_quarantine_on_steam_patch", true);
        s.privacy_export_strip_all_ids = j.value("privacy_export_strip_all_ids", true);
        s.active_snapshot_id = j.value("active_snapshot_id", "");
        s.active_preset_id = j.value("active_preset_id", "competitivo");
        if (j.contains("active_account_id")) {
            if (j["active_account_id"].is_string()) {
                s.active_account_id = j["active_account_id"].get<std::string>();
            } else if (j["active_account_id"].is_number_unsigned()) {
                s.active_account_id = std::to_string(j["active_account_id"].get<std::uint64_t>());
            }
        }
        out = std::move(s);
        return true;
    } catch (const std::exception& ex) {
        if (out_error) *out_error = ex.what();
        return false;
    }
}

bool SettingsStore::Load(std::string* out_error) {
    std::ifstream in(path_, std::ios::binary);
    if (!in) {
        if (out_error) *out_error = "Settings file not found";
        return false;
    }
    std::ostringstream oss;
    oss << in.rdbuf();
    OpiSettings parsed;
    if (!Deserialize(oss.str(), parsed, out_error)) {
        return false;
    }
    std::vector<Listener> listeners_copy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        settings_ = parsed;
        listeners_copy = listeners_;
    }
    // Fire listeners strictly outside mutex_ to prevent self-deadlock (DeadlockGSI rule).
    for (const auto& cb : listeners_copy) {
        if (cb) cb(parsed);
    }
    return true;
}

bool SettingsStore::Save(std::string* out_error) {
    std::string payload;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        payload = Serialize(settings_);
    }
    std::error_code ec;
    if (path_.has_parent_path()) {
        std::filesystem::create_directories(path_.parent_path(), ec);
    }
    auto tmp = path_;
    tmp += ".opi.tmp";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
        if (out_error) *out_error = "Failed to open settings temp file";
        return false;
    }
    out << payload;
    out.flush();
    out.close();
    std::filesystem::rename(tmp, path_, ec);
    if (ec) {
        if (out_error) *out_error = ec.message();
        return false;
    }
    return true;
}

OpiSettings SettingsStore::Get() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return settings_;
}

bool SettingsStore::Update(const OpiSettings& next, std::string* out_error) {
    std::vector<Listener> listeners_copy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        settings_ = next;
        listeners_copy = listeners_;
    }
    const bool ok = Save(out_error);
    // Notify strictly outside mutex_.
    for (const auto& cb : listeners_copy) {
        if (cb) cb(next);
    }
    return ok;
}

void SettingsStore::AddListener(Listener listener) {
    std::lock_guard<std::mutex> lock(mutex_);
    listeners_.push_back(std::move(listener));
}

} // namespace opi

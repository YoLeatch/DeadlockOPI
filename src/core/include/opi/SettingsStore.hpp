#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace opi {

struct OpiSettings {
    std::uint32_t schema_version = 1;
    bool ui_suspend_during_game = true;
    std::uint32_t etw_polling_ms_session = 500;
    std::uint32_t etw_flush_ms_session = 250;
    std::uint32_t etw_flush_ms_benchmark = 32;
    std::string telemetry_backend = "auto";
    std::string benchmark_fallback_mode = "replay_auto_then_semi_then_botmatch";
    bool enable_experimental_layers = false; // always false by default (Tier 0/1)
    bool auto_quarantine_on_steam_patch = true;
    bool privacy_export_strip_all_ids = true;
    std::string active_snapshot_id;
    std::string active_preset_id = "competitivo";
    std::string active_account_id; // stored as string to avoid JS precision loss
};

class SettingsStore {
public:
    using Listener = std::function<void(const OpiSettings&)>;

    explicit SettingsStore(std::filesystem::path settings_path);

    bool Load(std::string* out_error = nullptr);
    bool Save(std::string* out_error = nullptr);
    OpiSettings Get() const;
    bool Update(const OpiSettings& next, std::string* out_error = nullptr);
    void AddListener(Listener listener);

    static std::string Serialize(const OpiSettings& s);
    static bool Deserialize(std::string_view json_text, OpiSettings& out, std::string* out_error = nullptr);

private:
    std::filesystem::path path_;
    mutable std::mutex mutex_;
    OpiSettings settings_;
    std::vector<Listener> listeners_;
};

} // namespace opi

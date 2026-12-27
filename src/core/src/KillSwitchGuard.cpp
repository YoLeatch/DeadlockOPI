#include "opi/KillSwitchGuard.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <exception>
#include <system_error>

namespace opi {
namespace {

using json = nlohmann::json;

std::string ToLowerAscii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool ContainsTokenCaseInsensitive(std::string_view haystack, std::string_view token) {
    const std::string lower_h = ToLowerAscii(haystack);
    const std::string lower_t = ToLowerAscii(token);
    std::size_t pos = 0;
    while ((pos = lower_h.find(lower_t, pos)) != std::string::npos) {
        const bool left_ok = (pos == 0) || std::isspace(static_cast<unsigned char>(lower_h[pos - 1]));
        const std::size_t end = pos + lower_t.size();
        const bool right_ok = (end == lower_h.size()) || std::isspace(static_cast<unsigned char>(lower_h[end]));
        if (left_ok && right_ok) {
            return true;
        }
        pos = end;
    }
    return false;
}

std::filesystem::path BootLockPath(const std::filesystem::path& state_dir) {
    return state_dir / "boot_pending.lock";
}

} // namespace

bool KillSwitchGuard::IsSuspiciousAntiCheatDllName(const std::string& filename) {
    const std::string lower = ToLowerAscii(filename);
    if (lower.size() < 4 || lower.substr(lower.size() - 4) != ".dll") {
        return false;
    }
    return lower.find("anticheat") != std::string::npos ||
           lower.find("anti_cheat") != std::string::npos ||
           lower.find("vac") != std::string::npos ||
           lower.find("trusted") != std::string::npos ||
           lower.find("easyanticheat") != std::string::npos ||
           lower.find("battleye") != std::string::npos;
}

PreFlightDecision KillSwitchGuard::EvaluatePreFlight(const PreFlightInput& input) {
    PreFlightDecision dec;
    dec.mode = Tier3Mode::SafeMode;
    dec.allowed_tier3 = false;

    if (!input.current_build_id.empty() &&
        !input.manifest_build_id.empty() &&
        input.current_build_id != input.manifest_build_id) {
        dec.shader_profile_invalidated = true;
        dec.reasons.emplace_back("BUILD_MISMATCH_PROFILE_INVALIDATED");
    }

    bool hard_blocked = false;
    if (ContainsTokenCaseInsensitive(input.launch_options, "-trusted")) {
        dec.reasons.emplace_back("TRUSTED_FLAG_DETECTED");
        hard_blocked = true;
    }
    if (input.force_safe_mode_flag) {
        dec.reasons.emplace_back("FORCE_SAFE_MODE_PERSISTED");
        hard_blocked = true;
    }
    if (input.consecutive_crashes_10m >= 2) {
        dec.reasons.emplace_back("CONSECUTIVE_CRASH_LIMIT");
        hard_blocked = true;
    }
    for (const auto& dll : input.win64_dll_names) {
        if (IsSuspiciousAntiCheatDllName(dll)) {
            dec.reasons.emplace_back("ANTICHEAT_MODULE_DETECTED:" + dll);
            hard_blocked = true;
            break;
        }
    }
    if (input.gpu_is_intel_arc || !input.vulkan_supports_subgroups || !input.vulkan_supports_descriptor_indexing) {
        dec.reasons.emplace_back("VULKAN_HARDWARE_BLOCKED");
        hard_blocked = true;
    }
    if (!input.user_opted_in_tier3) {
        dec.reasons.emplace_back("USER_NOT_OPTED_IN");
        hard_blocked = true;
    }

    if (!hard_blocked && !input.layer_dir.empty()) {
        dec.mode = Tier3Mode::BalancedVulkan;
        dec.allowed_tier3 = true;
        dec.env_vars.emplace_back("VK_ADD_LAYER_PATH", input.layer_dir.string());
        dec.env_vars.emplace_back("VK_INSTANCE_LAYERS", "VK_LAYER_DEADLOCK_OPI");
    }

    return dec;
}

void KillSwitchGuard::TripRuntimeKillSwitch(
    OpiSharedStateV1* shm,
    RuntimeKillReason reason,
    bool* out_persist_safe_mode) {
    if (out_persist_safe_mode) {
        *out_persist_safe_mode = (reason == RuntimeKillReason::DeviceLost ||
                                  reason == RuntimeKillReason::DeviceRemoved ||
                                  reason == RuntimeKillReason::VacOrTrustedLogError);
    }
    if (!shm) {
        return;
    }
    OpiSharedStatePayloadV1 state{};
    (void)ReadSeqlock(shm, &state);
    state.magic = kOpiSharedStateMagic;
    state.version = kOpiSharedStateVersion;
    state.killSwitchTripped = 1u;
    state.governorLevel = 0u;
    state.targetRenderScale = 1.0f;
    state.targetMipLodBias = 0.0f;
    state.postFxSkipMask = 0u;
    state.particleBudgetTier = 0u;
    state.panoramaLiteMode = 0u;
    WriteSeqlock(shm, state);
}

bool KillSwitchGuard::RecordBootStart(
    const std::filesystem::path& state_dir,
    IPlatformAdapter& platform,
    std::int64_t now_epoch_sec,
    std::string* out_error) {
    const auto path = BootLockPath(state_dir);
    json j = {{"pending", true}, {"crashes", json::array()}};
    if (const auto existing = platform.ReadTextFile(path)) {
        try {
            j = json::parse(*existing);
        } catch (const std::exception&) {
            j = {{"pending", false}, {"crashes", json::array()}};
        }
    }
    if (!j.contains("crashes") || !j["crashes"].is_array()) {
        j["crashes"] = json::array();
    }
    // If previous boot never recorded a clean exit, count it as a crash at its start timestamp.
    if (j.value("pending", false)) {
        j["crashes"].push_back(j.value("last_start_epoch", now_epoch_sec));
    }
    j["pending"] = true;
    j["last_start_epoch"] = now_epoch_sec;

    const auto res = platform.WriteTextFileAtomic(path, j.dump(2) + "\n");
    if (!res.ok && out_error) {
        *out_error = res.error;
    }
    return res.ok;
}

bool KillSwitchGuard::RecordBootCleanExit(
    const std::filesystem::path& state_dir,
    IPlatformAdapter& platform) {
    const auto path = BootLockPath(state_dir);
    if (!platform.FileExists(path)) {
        return true;
    }
    json j = {{"pending", false}, {"crashes", json::array()}};
    if (const auto existing = platform.ReadTextFile(path)) {
        try {
            j = json::parse(*existing);
        } catch (const std::exception&) {
            j = {{"pending", false}, {"crashes", json::array()}};
        }
    }
    j["pending"] = false;
    j["crashes"] = json::array();
    return platform.WriteTextFileAtomic(path, j.dump(2) + "\n").ok;
}

int KillSwitchGuard::CountRecentCrashes(
    const std::filesystem::path& state_dir,
    IPlatformAdapter& platform,
    std::int64_t now_epoch_sec,
    std::int64_t window_sec) {
    const auto path = BootLockPath(state_dir);
    const auto existing = platform.ReadTextFile(path);
    if (!existing) {
        return 0;
    }
    json j;
    try {
        j = json::parse(*existing);
    } catch (const std::exception&) {
        return 0;
    }
    int count = 0;
    if (j.contains("crashes") && j["crashes"].is_array()) {
        for (const auto& ts : j["crashes"]) {
            if (ts.is_number_integer() && (now_epoch_sec - ts.get<std::int64_t>()) <= window_sec) {
                count++;
            }
        }
    }
    if (j.value("pending", false)) {
        const std::int64_t last_start = j.value("last_start_epoch", now_epoch_sec);
        if ((now_epoch_sec - last_start) <= window_sec) {
            count++;
        }
    }
    return count;
}

RollbackResult KillSwitchGuard::RollbackLayerState(
    const std::filesystem::path& state_dir,
    IPlatformAdapter& /*platform*/) {
    RollbackResult out;
    out.ok = true;
    out.win64_files_touched = 0; // VK_LAYER_DEADLOCK_OPI never writes into game/bin/win64/

    std::error_code ec;
    const auto boot_lock = BootLockPath(state_dir);
    if (std::filesystem::exists(boot_lock, ec)) {
        out.removed_boot_lock = std::filesystem::remove(boot_lock, ec);
        if (ec) {
            out.ok = false;
            out.error = ec.message();
            return out;
        }
    }

    const auto tier3_flag = state_dir / "tier3_active.json";
    if (std::filesystem::exists(tier3_flag, ec)) {
        out.removed_tier3_state = std::filesystem::remove(tier3_flag, ec);
        if (ec) {
            out.ok = false;
            out.error = ec.message();
            return out;
        }
    }
    return out;
}

} // namespace opi

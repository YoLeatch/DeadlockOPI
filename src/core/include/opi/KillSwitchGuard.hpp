#pragma once

#include "opi/OpiSharedState.hpp"
#include "opi/PlatformAdapter.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace opi {

enum class Tier3Mode {
    SafeMode,
    BalancedVulkan
};

enum class RuntimeKillReason {
    HotkeyPassthrough,
    DeviceLost,
    DeviceRemoved,
    VacOrTrustedLogError
};

struct PreFlightInput {
    std::string launch_options;
    std::string current_build_id;
    std::string manifest_build_id;
    std::vector<std::string> win64_dll_names;
    int consecutive_crashes_10m = 0;
    bool force_safe_mode_flag = false;
    std::uint32_t gpu_vendor_id = 0; // 0x8086 Intel
    bool gpu_is_intel_arc = false;
    bool vulkan_supports_subgroups = true;
    bool vulkan_supports_descriptor_indexing = true;
    bool user_opted_in_tier3 = false;
    std::filesystem::path layer_dir;
};

struct PreFlightDecision {
    Tier3Mode mode = Tier3Mode::SafeMode;
    bool allowed_tier3 = false;
    bool shader_profile_invalidated = false;
    std::vector<std::string> reasons;
    std::vector<std::pair<std::string, std::string>> env_vars;
};

struct RollbackResult {
    bool ok = false;
    bool removed_boot_lock = false;
    bool removed_tier3_state = false;
    int win64_files_touched = 0; // Always 0 for isolated VK_LAYER_DEADLOCK_OPI
    std::string error;
};

class KillSwitchGuard {
public:
    static PreFlightDecision EvaluatePreFlight(const PreFlightInput& input);

    static void TripRuntimeKillSwitch(
        OpiSharedStateV1* shm,
        RuntimeKillReason reason,
        bool* out_persist_safe_mode = nullptr);

    static bool RecordBootStart(
        const std::filesystem::path& state_dir,
        IPlatformAdapter& platform,
        std::int64_t now_epoch_sec,
        std::string* out_error = nullptr);

    static bool RecordBootCleanExit(
        const std::filesystem::path& state_dir,
        IPlatformAdapter& platform);

    static int CountRecentCrashes(
        const std::filesystem::path& state_dir,
        IPlatformAdapter& platform,
        std::int64_t now_epoch_sec,
        std::int64_t window_sec = 600);

    static RollbackResult RollbackLayerState(
        const std::filesystem::path& state_dir,
        IPlatformAdapter& platform);

    static bool IsSuspiciousAntiCheatDllName(const std::string& filename);
};

} // namespace opi

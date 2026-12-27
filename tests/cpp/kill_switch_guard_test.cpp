#include "opi/KillSwitchGuard.hpp"
#include "opi/OpiSharedState.hpp"
#include "opi/PlatformAdapter.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

void Expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

bool HasReason(const opi::PreFlightDecision& d, const std::string& needle) {
    for (const auto& r : d.reasons) {
        if (r.find(needle) != std::string::npos) return true;
    }
    return false;
}

} // namespace

int main() {
    // 1. Default opt-out stays SafeMode
    opi::PreFlightInput base;
    base.current_build_id = "6965";
    base.manifest_build_id = "6965";
    base.layer_dir = "/opt/opi/vulkan_layer";
    base.user_opted_in_tier3 = false;
    auto dec = opi::KillSwitchGuard::EvaluatePreFlight(base);
    Expect(!dec.allowed_tier3 && dec.mode == opi::Tier3Mode::SafeMode && dec.env_vars.empty(),
           "default opt-out must stay SafeMode");

    // 2. Opted-in clean Vulkan launch enables VK_ADD_LAYER_PATH + VK_INSTANCE_LAYERS
    base.user_opted_in_tier3 = true;
    dec = opi::KillSwitchGuard::EvaluatePreFlight(base);
    Expect(dec.allowed_tier3 && dec.mode == opi::Tier3Mode::BalancedVulkan && dec.env_vars.size() == 2,
           "clean opt-in must enable BalancedVulkan");

    // 3. -trusted flag blocks Tier 3
    auto trusted = base;
    trusted.launch_options = "-vulkan -trusted";
    dec = opi::KillSwitchGuard::EvaluatePreFlight(trusted);
    Expect(!dec.allowed_tier3 && HasReason(dec, "TRUSTED_FLAG_DETECTED"), "-trusted must block Tier 3");

    // 4. Anti-cheat DLL detection blocks Tier 3
    auto ac = base;
    ac.win64_dll_names = {"engine2.dll", "vac_module_x64.dll"};
    dec = opi::KillSwitchGuard::EvaluatePreFlight(ac);
    Expect(!dec.allowed_tier3 && HasReason(dec, "ANTICHEAT_MODULE_DETECTED"), "AC dll must block Tier 3");

    // 5. Intel Arc / missing Vulkan features block Tier 3
    auto arc = base;
    arc.gpu_is_intel_arc = true;
    dec = opi::KillSwitchGuard::EvaluatePreFlight(arc);
    Expect(!dec.allowed_tier3 && HasReason(dec, "VULKAN_HARDWARE_BLOCKED"), "Intel Arc must block Tier 3");

    // 6. Build mismatch invalidates shader profile
    auto mismatch = base;
    mismatch.current_build_id = "6970";
    dec = opi::KillSwitchGuard::EvaluatePreFlight(mismatch);
    Expect(dec.shader_profile_invalidated && HasReason(dec, "BUILD_MISMATCH_PROFILE_INVALIDATED"),
           "build mismatch must invalidate shader profile");

    // 7. Runtime kill-switch trips seqlock to passthrough
    opi::OpiSharedStateV1 shm{};
    opi::InitializeSharedState(&shm);
    opi::OpiSharedStatePayloadV1 active{};
    active.governorLevel = 3;
    active.targetRenderScale = 0.67f;
    active.targetMipLodBias = 1.50f;
    active.postFxSkipMask = 0x7u;
    opi::WriteSeqlock(&shm, active);

    bool persist = false;
    opi::KillSwitchGuard::TripRuntimeKillSwitch(&shm, opi::RuntimeKillReason::HotkeyPassthrough, &persist);
    Expect(!persist, "hotkey passthrough must not permanently persist safe mode");
    opi::OpiSharedStatePayloadV1 after{};
    Expect(opi::ReadSeqlock(&shm, &after) && after.killSwitchTripped == 1u && after.governorLevel == 0u &&
               after.targetMipLodBias == 0.0f && after.postFxSkipMask == 0u,
           "kill-switch must zero governor outputs via seqlock");

    opi::KillSwitchGuard::TripRuntimeKillSwitch(&shm, opi::RuntimeKillReason::DeviceLost, &persist);
    Expect(persist, "DEVICE_LOST must persist safe mode");

    // 8. Crash sentinel boot_pending.lock + rollback
    const auto state_dir = std::filesystem::temp_directory_path() / "opi_kill_switch_test_state";
    std::filesystem::remove_all(state_dir);
    std::filesystem::create_directories(state_dir);
    opi::PosixPlatformAdapter platform;

    std::string err;
    Expect(opi::KillSwitchGuard::RecordBootStart(state_dir, platform, 1000, &err), err.c_str());
    Expect(opi::KillSwitchGuard::RecordBootStart(state_dir, platform, 1100, &err), err.c_str());
    const int crashes = opi::KillSwitchGuard::CountRecentCrashes(state_dir, platform, 1200, 600);
    Expect(crashes >= 2, "two unclosed boots must record >= 2 crashes");

    auto crash_blocked = base;
    crash_blocked.consecutive_crashes_10m = crashes;
    dec = opi::KillSwitchGuard::EvaluatePreFlight(crash_blocked);
    Expect(!dec.allowed_tier3 && HasReason(dec, "CONSECUTIVE_CRASH_LIMIT"), "crash limit must block Tier 3");

    Expect(opi::KillSwitchGuard::RecordBootCleanExit(state_dir, platform), "clean exit must succeed");
    Expect(opi::KillSwitchGuard::CountRecentCrashes(state_dir, platform, 1250, 600) == 0,
           "clean exit must reset crash counter");

    Expect(opi::KillSwitchGuard::RecordBootStart(state_dir, platform, 1300, &err), err.c_str());
    const auto rb = opi::KillSwitchGuard::RollbackLayerState(state_dir, platform);
    Expect(rb.ok && rb.removed_boot_lock && rb.win64_files_touched == 0, "rollback must be clean with 0 win64 files touched");
    std::filesystem::remove_all(state_dir);

    std::cout << "kill_switch_guard_test: PASS\n";
    return 0;
}

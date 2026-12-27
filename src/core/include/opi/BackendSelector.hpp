#pragma once

#include "opi/HardwareProfile.hpp"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace opi {

struct CrashHints {
    bool saw_amdvlk64_crash = false;
    bool saw_vulkan_device_lost = false;
    bool saw_dx11_crash = false;
    std::vector<std::string> minidump_modules;
};

struct BackendDecision {
    std::string backend_flag; // "-dx11" or "-vulkan"
    bool vulkan_allowed = true;
    bool recommend_vulkan_ab = false;
    std::map<std::string, std::string> child_env_overrides; // e.g. VK_ICD_FILENAMES=none
    std::vector<std::string> notes;
    std::vector<std::string> rejected_tools;
};

class BackendSelector {
public:
    static BackendDecision Select(
        const HardwareProfile& hw,
        const CrashHints& hints,
        const std::set<std::string>& disallowed_tools = {});

    static bool IsToolDisallowed(
        std::string_view tool_id,
        const std::set<std::string>& disallowed_tools);
};

} // namespace opi

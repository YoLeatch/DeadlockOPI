#pragma once

#include "opi/HardwareProfile.hpp"

#include <string>
#include <vector>

namespace opi {

struct ShaderCacheTrigger {
    bool game_build_changed = false;
    bool driver_version_changed = false;
    bool corruption_suspected = false;
    bool user_manual_request = false;
};

struct ShaderCacheAction {
    bool should_clear = false;
    std::vector<std::string> target_cache_groups; // e.g., "dx_cache", "vulkan_pipeline", "steam_fossilize"
    std::string reason;
};

class ShaderCachePolicy {
public:
    static ShaderCacheAction Evaluate(
        const HardwareProfile& hw,
        const ShaderCacheTrigger& trigger);
};

} // namespace opi

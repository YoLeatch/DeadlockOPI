#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace opi {

struct CpuCcdInfo {
    std::uint32_t id = 0;
    std::uint64_t l3_bytes = 0;
    bool is_vcache_preferred = false;
    std::vector<std::uint32_t> physical_cores;
    std::vector<std::uint32_t> cpu_set_ids;
};

struct CpuCoreClassInfo {
    std::uint32_t core_index = 0;
    std::uint8_t efficiency_class = 0; // higher = P-core on Intel hybrid
    std::vector<std::uint32_t> cpu_set_ids;
};

struct CpuTopologySnapshot {
    std::string vendor;
    std::uint32_t physical_count = 4;
    std::uint32_t logical_count = 4;
    bool is_hybrid_p_e = false;
    std::vector<CpuCcdInfo> ccds;
    std::vector<CpuCoreClassInfo> core_classes;
};

enum class TopologyMode {
    DisabledLowCoreCount,
    DefaultNoPinning,
    BalancedSoftCpuSets
};

struct OsTuningPlan {
    TopologyMode mode = TopologyMode::DefaultNoPinning;
    std::string reason;
    std::vector<std::uint32_t> target_cpu_set_ids;
    std::optional<std::uint32_t> preferred_ccd_id;
    bool disable_eco_qos = true;
    std::string priority_class = "ABOVE_NORMAL";
    std::uint32_t timer_resolution_100ns = 0; // 0 = leave default
};

std::string ToString(TopologyMode mode);

class CpuTopologyPlanner {
public:
    static OsTuningPlan Plan(
        const CpuTopologySnapshot& topo,
        bool opt_in_soft_cpusets = true,
        bool opt_in_timer_res = false);
};

} // namespace opi

#include "opi/CpuTopologyPlanner.hpp"

#include <algorithm>

namespace opi {

std::string ToString(TopologyMode mode) {
    switch (mode) {
        case TopologyMode::DisabledLowCoreCount: return "DISABLED_LOW_CORE_COUNT";
        case TopologyMode::DefaultNoPinning: return "DEFAULT_NO_PINNING";
        case TopologyMode::BalancedSoftCpuSets: return "BALANCED_SOFT_CPUSETS";
    }
    return "DEFAULT_NO_PINNING";
}

OsTuningPlan CpuTopologyPlanner::Plan(
    const CpuTopologySnapshot& topo,
    bool opt_in_soft_cpusets,
    bool opt_in_timer_res) {
    OsTuningPlan plan;
    plan.disable_eco_qos = true;
    plan.priority_class = "ABOVE_NORMAL";
    plan.timer_resolution_100ns = opt_in_timer_res ? 5000u : 0u;

    // Strict Perfil B guardrail: never pin threads on <= 4 physical cores!
    if (topo.physical_count <= 4) {
        plan.mode = TopologyMode::DisabledLowCoreCount;
        plan.target_cpu_set_ids.clear();
        plan.reason = "CPU com <= 4 núcleos físicos: affinity pinning desabilitado para evitar contenção de threads.";
        return plan;
    }

    if (!opt_in_soft_cpusets) {
        plan.mode = TopologyMode::DefaultNoPinning;
        plan.reason = "Soft CpuSets desativado pelo usuário.";
        return plan;
    }

    // AMD dual-CCD / 3D V-Cache preference: pick CCD with largest L3 cache (or explicit V-Cache flag).
    if (topo.ccds.size() > 1) {
        const auto best = std::max_element(
            topo.ccds.begin(), topo.ccds.end(),
            [](const CpuCcdInfo& a, const CpuCcdInfo& b) {
                if (a.is_vcache_preferred != b.is_vcache_preferred) {
                    return !a.is_vcache_preferred && b.is_vcache_preferred;
                }
                return a.l3_bytes < b.l3_bytes;
            });
        if (best != topo.ccds.end() && !best->cpu_set_ids.empty()) {
            plan.mode = TopologyMode::BalancedSoftCpuSets;
            plan.preferred_ccd_id = best->id;
            plan.target_cpu_set_ids = best->cpu_set_ids;
            plan.reason = "CPU multi-CCD detectada: agrupando threads críticas no CCD de maior L3 (evita penalidade cross-CCD).";
            return plan;
        }
    }

    // Intel hybrid P/E-cores: pick cores with highest EfficiencyClass.
    if (topo.is_hybrid_p_e && !topo.core_classes.empty()) {
        std::uint8_t max_eff = 0;
        for (const auto& c : topo.core_classes) {
            max_eff = std::max(max_eff, c.efficiency_class);
        }
        std::vector<std::uint32_t> p_sets;
        for (const auto& c : topo.core_classes) {
            if (c.efficiency_class == max_eff) {
                p_sets.insert(p_sets.end(), c.cpu_set_ids.begin(), c.cpu_set_ids.end());
            }
        }
        if (!p_sets.empty() && max_eff > 0) {
            plan.mode = TopologyMode::BalancedSoftCpuSets;
            plan.target_cpu_set_ids = std::move(p_sets);
            plan.reason = "CPU híbrida P/E detectada: priorizando P-cores para Main/Render/Panorama.";
            return plan;
        }
    }

    plan.mode = TopologyMode::DefaultNoPinning;
    plan.reason = "Topologia uniforme (single-CCD): apenas EcoQoS off + prioridade acima do normal.";
    return plan;
}

} // namespace opi

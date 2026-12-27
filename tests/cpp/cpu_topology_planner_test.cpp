#include "test_framework.hpp"
#include "opi/CpuTopologyPlanner.hpp"

TEST_CASE(Ryzen7950X3DPicksVCacheCcd0) {
    opi::CpuTopologySnapshot topo;
    topo.vendor = "AuthenticAMD";
    topo.physical_count = 16;
    topo.logical_count = 32;
    topo.ccds = {
        {0, 100663296ull, true, {0,1,2,3,4,5,6,7}, {256,257,258,259,260,261,262,263}},
        {1, 33554432ull, false, {8,9,10,11,12,13,14,15}, {272,273,274,275,276,277,278,279}}
    };
    const auto plan = opi::CpuTopologyPlanner::Plan(topo, true, false);
    REQUIRE_EQ(opi::ToString(plan.mode), std::string("BALANCED_SOFT_CPUSETS"));
    REQUIRE(plan.preferred_ccd_id.has_value());
    REQUIRE_EQ(*plan.preferred_ccd_id, 0u);
    REQUIRE_EQ(plan.target_cpu_set_ids.size(), 8u);
    REQUIRE(plan.disable_eco_qos);
}

TEST_CASE(Intel13700KPicksPCores) {
    opi::CpuTopologySnapshot topo;
    topo.vendor = "GenuineIntel";
    topo.physical_count = 16;
    topo.logical_count = 24;
    topo.is_hybrid_p_e = true;
    topo.core_classes = {
        {0, 1, {100, 101}},
        {1, 1, {102, 103}},
        {8, 0, {200}},
        {9, 0, {201}}
    };
    const auto plan = opi::CpuTopologyPlanner::Plan(topo, true, true);
    REQUIRE_EQ(opi::ToString(plan.mode), std::string("BALANCED_SOFT_CPUSETS"));
    REQUIRE_EQ(plan.target_cpu_set_ids.size(), 4u);
    REQUIRE_EQ(plan.timer_resolution_100ns, 5000u);
}

TEST_CASE(QuadCoreI5NeverPinsThreads) {
    opi::CpuTopologySnapshot topo;
    topo.vendor = "GenuineIntel";
    topo.physical_count = 4;
    topo.logical_count = 4;
    topo.ccds = {{0, 6291456ull, false, {0,1,2,3}, {1,2,3,4}}};
    const auto plan = opi::CpuTopologyPlanner::Plan(topo, true, false);
    REQUIRE_EQ(opi::ToString(plan.mode), std::string("DISABLED_LOW_CORE_COUNT"));
    REQUIRE(plan.target_cpu_set_ids.empty());
}

OPI_TEST_MAIN()

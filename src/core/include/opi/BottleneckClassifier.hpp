#pragma once

#include "opi/HardwareProfile.hpp"
#include "opi/TelemetryModel.hpp"

#include <string>
#include <vector>

namespace opi {

enum class BottleneckClass {
    Balanced,
    GpuBound,
    VramBound,
    GpuAndVramBound,
    CpuBound,
    StutterShaderBound,
    DisplayCapBound,
    ProgressiveUiDecay,
    ThermalPowerLimited
};

struct BottleneckDiagnosis {
    BottleneckClass primary = BottleneckClass::Balanced;
    std::vector<BottleneckClass> secondary;
    std::string code;
    std::string summary_pt_br;
    std::vector<std::string> recommended_actions;
};

std::string ToString(BottleneckClass cls);

class BottleneckClassifier {
public:
    static BottleneckDiagnosis Classify(
        const TelemetrySummary& summary,
        const HardwareProfile& hw,
        double active_fps_cap = 0.0);
};

} // namespace opi

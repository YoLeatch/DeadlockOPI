#pragma once

#include "opi/CpuTopologyPlanner.hpp"
#include "opi/PlatformAdapter.hpp"

namespace opi::win {

class WinPlatformAdapter : public opi::PosixPlatformAdapter {
public:
    opi::IoResult WriteFileAtomic(
        const std::filesystem::path& path,
        const std::vector<std::uint8_t>& bytes) override;

    bool IsDeadlockRunning() const override;
    bool IsSteamRunning() const override;
    opi::IoResult ShutdownSteamGraceful(int timeout_seconds) override;

    opi::HardwareProfile ProbeHardware() const override;
    opi::CpuTopologySnapshot ProbeCpuTopology() const;

    bool ApplyOsTuning(std::uint32_t deadlock_pid, const opi::OsTuningPlan& plan);
};

} // namespace opi::win

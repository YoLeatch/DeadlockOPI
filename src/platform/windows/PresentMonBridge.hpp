#pragma once

#include <cstdint>
#include <string>

namespace opi::win {

enum class TelemetryBackendKind {
    None,
    PresentMonApi2Loader,
    PresentMonCliFallback
};

class PresentMonBridge {
public:
    PresentMonBridge() = default;
    ~PresentMonBridge();

    PresentMonBridge(const PresentMonBridge&) = delete;
    PresentMonBridge& operator=(const PresentMonBridge&) = delete;

    bool Initialize(std::uint32_t poll_ms = 500, std::uint32_t flush_ms = 250);
    void Shutdown();

    TelemetryBackendKind ActiveBackend() const { return backend_; }
    std::string StatusSummary() const { return status_summary_; }
    bool ReconnectIfNeeded();

private:
    TelemetryBackendKind backend_ = TelemetryBackendKind::None;
    void* loader_module_ = nullptr;
    void* session_handle_ = nullptr;
    std::uint32_t poll_ms_ = 500;
    std::uint32_t flush_ms_ = 250;
    std::string status_summary_ = "Not initialized";
};

} // namespace opi::win

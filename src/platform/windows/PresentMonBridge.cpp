#include "PresentMonBridge.hpp"
#include "PresentMonAbi.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace opi::win {

PresentMonBridge::~PresentMonBridge() {
    Shutdown();
}

bool PresentMonBridge::Initialize(std::uint32_t poll_ms, std::uint32_t flush_ms) {
    Shutdown();
    poll_ms_ = poll_ms;
    flush_ms_ = flush_ms;

    HMODULE mod = ::LoadLibraryW(L"PresentMonAPI2Loader.dll");
    if (mod) {
        auto fn_open = reinterpret_cast<pm::FnOpenSession>(::GetProcAddress(mod, "pmOpenSession"));
        auto fn_poll = reinterpret_cast<pm::FnSetTelemetryPollingPeriod>(::GetProcAddress(mod, "pmSetTelemetryPollingPeriod"));
        auto fn_flush = reinterpret_cast<pm::FnSetEtwFlushPeriod>(::GetProcAddress(mod, "pmSetEtwFlushPeriod"));
        auto fn_intro = reinterpret_cast<pm::FnGetIntrospectionRoot>(::GetProcAddress(mod, "pmGetIntrospectionRoot"));
        if (fn_open) {
            pm::PM_SESSION_HANDLE handle = nullptr;
            const auto st = fn_open(&handle);
            if (st == pm::PM_STATUS_SUCCESS && handle) {
                loader_module_ = static_cast<void*>(mod);
                session_handle_ = static_cast<void*>(handle);
                if (fn_poll) fn_poll(handle, 0u, poll_ms_);
                if (fn_flush) fn_flush(handle, flush_ms_);
                if (fn_intro) {
                    const pm::PM_INTROSPECTION_ROOT* root = nullptr;
                    (void)fn_intro(handle, &root);
                }
                backend_ = TelemetryBackendKind::PresentMonApi2Loader;
                status_summary_ = "PresentMonAPI2Loader active";
                return true;
            }
            if (st == pm::PM_STATUS_SESSION_NOT_OPEN) {
                status_summary_ = "PresentMonSharedService not running (PM_STATUS_SESSION_NOT_OPEN)";
            }
        }
        ::FreeLibrary(mod);
    }

    // Fallback: locate PresentMon.exe on PATH for --output_stdout --v2_metrics CLI capture.
    wchar_t cli_path[MAX_PATH]{};
    if (::SearchPathW(nullptr, L"PresentMon.exe", nullptr, MAX_PATH, cli_path, nullptr) > 0) {
        backend_ = TelemetryBackendKind::PresentMonCliFallback;
        status_summary_ = "PresentMon.exe CLI fallback ready (--output_stdout --v2_metrics)";
        return true;
    }

    backend_ = TelemetryBackendKind::None;
    status_summary_ = "PresentMon unavailable (install Intel PresentMon service or place PresentMon.exe on PATH)";
    return false;
}

bool PresentMonBridge::ReconnectIfNeeded() {
    if (backend_ == TelemetryBackendKind::PresentMonApi2Loader && session_handle_) {
        return true;
    }
    return Initialize(poll_ms_, flush_ms_);
}

void PresentMonBridge::Shutdown() {
    if (loader_module_) {
        HMODULE mod = static_cast<HMODULE>(loader_module_);
        if (session_handle_) {
            auto fn_close = reinterpret_cast<pm::FnCloseSession>(::GetProcAddress(mod, "pmCloseSession"));
            if (fn_close) {
                fn_close(static_cast<pm::PM_SESSION_HANDLE>(session_handle_));
            }
            session_handle_ = nullptr;
        }
        ::FreeLibrary(mod);
        loader_module_ = nullptr;
    }
    backend_ = TelemetryBackendKind::None;
}

} // namespace opi::win

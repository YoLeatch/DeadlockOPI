#pragma once

#include <cstdint>

// Minimal MIT ABI reference declarations matching Intel PresentMonAPI2 (v2.6.1 / API 3.5).
// Loaded dynamically via LoadLibraryW(L"PresentMonAPI2Loader.dll") — zero private copy bundled.
namespace opi::win::pm {

enum PM_STATUS : int {
    PM_STATUS_SUCCESS = 0,
    PM_STATUS_FAILURE = 1,
    PM_STATUS_BAD_ARGUMENT = 2,
    PM_STATUS_SESSION_NOT_OPEN = 9,
};

struct PM_SESSION_HANDLE__ {
    int unused;
};
using PM_SESSION_HANDLE = PM_SESSION_HANDLE__*;

struct PM_INTROSPECTION_ROOT;

using FnOpenSession = PM_STATUS (*)(PM_SESSION_HANDLE* pHandle);
using FnCloseSession = PM_STATUS (*)(PM_SESSION_HANDLE handle);
using FnSetTelemetryPollingPeriod = PM_STATUS (*)(PM_SESSION_HANDLE handle, std::uint32_t deviceId, std::uint32_t timeMs);
using FnSetEtwFlushPeriod = PM_STATUS (*)(PM_SESSION_HANDLE handle, std::uint32_t periodMs);
using FnGetIntrospectionRoot = PM_STATUS (*)(PM_SESSION_HANDLE handle, const PM_INTROSPECTION_ROOT** ppRoot);

} // namespace opi::win::pm

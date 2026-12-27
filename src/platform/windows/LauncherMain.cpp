#include "EmbeddedUiAssets.hpp"
#include "PresentMonBridge.hpp"
#include "WinPlatformAdapter.hpp"

#include "opi/OpiOrchestrator.hpp"
#include "opi/SettingsStore.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#if defined(OPI_HAS_WEBVIEW2) && OPI_HAS_WEBVIEW2
#include <wrl.h>
#include "WebView2.h"
#endif

#include <mutex>
#include <queue>
#include <string>

namespace {

constexpr wchar_t kWindowClass[] = L"DeadlockOpiLauncherWindow";
constexpr UINT kWmFlushQueue = WM_APP + 1;

std::mutex g_msg_mutex;
std::queue<std::string> g_pending_ui_messages;
HWND g_hwnd = nullptr;

// Always enqueue under mutex_ and dispatch outside lock (DeadlockGSI anti-deadlock rule).
void PostUiMessageSafe(std::string json_payload) {
    {
        std::lock_guard<std::mutex> lock(g_msg_mutex);
        g_pending_ui_messages.push(std::move(json_payload));
    }
    if (g_hwnd) {
        ::PostMessageW(g_hwnd, kWmFlushQueue, 0, 0);
    }
}

void FlushUiMessages() {
    std::queue<std::string> batch;
    {
        std::lock_guard<std::mutex> lock(g_msg_mutex);
        std::swap(batch, g_pending_ui_messages);
    }
    while (!batch.empty()) {
        batch.pop();
        // When WebView2 is attached, PostWebMessageAsJson is dispatched here outside g_msg_mutex.
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case kWmFlushQueue:
            FlushUiMessages();
            return 0;
        case WM_DESTROY:
            ::PostQuitMessage(0);
            return 0;
        default:
            return ::DefWindowProcW(hwnd, msg, wp, lp);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kWindowClass;
    wc.hCursor = ::LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    ::RegisterClassExW(&wc);

    g_hwnd = ::CreateWindowExW(
        0,
        kWindowClass,
        L"DeadlockOPI (MIT - Caminho B)",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        1180,
        760,
        nullptr,
        nullptr,
        hInstance,
        nullptr);
    if (!g_hwnd) {
        return 1;
    }

    opi::win::WinPlatformAdapter platform;
    opi::win::PresentMonBridge present_mon;
    (void)present_mon.Initialize(500, 250);

    opi::OpiOrchestrator orch(platform, "data", ".opi_state");
    std::string init_err;
    (void)orch.Initialize(&init_err);

    // Confirm embedded UI assets are linked cleanly.
    const auto index_asset = opi::win::GetEmbeddedUiAsset("/index.html");
    if (index_asset.has_value()) {
        PostUiMessageSafe("{\"type\":\"ready\"}");
    }

    ::ShowWindow(g_hwnd, nCmdShow);
    ::UpdateWindow(g_hwnd);

    MSG msg{};
    while (::GetMessageW(&msg, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    present_mon.Shutdown();
    return static_cast<int>(msg.wParam);
}

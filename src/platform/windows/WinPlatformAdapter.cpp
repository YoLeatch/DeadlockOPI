#include "WinPlatformAdapter.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi1_4.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <thread>
#include <vector>

namespace opi::win {
namespace {

bool IsProcessRunningByName(const wchar_t* exe_name) {
    HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return false;
    }
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (::Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, exe_name) == 0) {
                found = true;
                break;
            }
        } while (::Process32NextW(snap, &pe));
    }
    ::CloseHandle(snap);
    return found;
}

std::string WideToUtf8(const wchar_t* ws) {
    if (!ws || !*ws) return {};
    const int needed = ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return {};
    std::string out(static_cast<std::size_t>(needed - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring FindSteamExePath() {
    wchar_t buf[MAX_PATH]{};
    DWORD size = sizeof(buf);
    if (::RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Valve\\Steam",
            L"SteamExe",
            RRF_RT_REG_SZ,
            nullptr,
            buf,
            &size) == ERROR_SUCCESS && buf[0] != L'\0') {
        return std::wstring(buf);
    }
    return L"C:\\Program Files (x86)\\Steam\\steam.exe";
}

} // namespace

opi::IoResult WinPlatformAdapter::WriteFileAtomic(
    const std::filesystem::path& path,
    const std::vector<std::uint8_t>& bytes) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            return {false, "Failed to create directory: " + ec.message()};
        }
    }

    auto tmp_path = path;
    tmp_path += L".opi.tmp";

    HANDLE h = ::CreateFileW(
        tmp_path.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return {false, "CreateFileW failed for temp file"};
    }

    DWORD written = 0;
    const DWORD total = static_cast<DWORD>(bytes.size());
    BOOL ok = (total == 0) ? TRUE : ::WriteFile(h, bytes.data(), total, &written, nullptr);
    if (ok && written == total) {
        ok = ::FlushFileBuffers(h);
    } else {
        ok = FALSE;
    }
    ::CloseHandle(h);

    if (!ok) {
        ::DeleteFileW(tmp_path.c_str());
        return {false, "WriteFile or FlushFileBuffers failed"};
    }

    if (!::MoveFileExW(
            tmp_path.c_str(),
            path.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        ::DeleteFileW(tmp_path.c_str());
        return {false, "MoveFileExW atomic swap failed"};
    }
    return {true, {}};
}

bool WinPlatformAdapter::IsDeadlockRunning() const {
    return IsProcessRunningByName(L"deadlock.exe");
}

bool WinPlatformAdapter::IsSteamRunning() const {
    return IsProcessRunningByName(L"steam.exe");
}

opi::IoResult WinPlatformAdapter::ShutdownSteamGraceful(int timeout_seconds) {
    if (!IsSteamRunning()) {
        return {true, {}};
    }
    const std::wstring steam_exe = FindSteamExePath();
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpFile = steam_exe.c_str();
    sei.lpParameters = L"-shutdown";
    sei.nShow = SW_HIDE;
    if (!::ShellExecuteExW(&sei)) {
        return {false, "Failed to invoke steam.exe -shutdown"};
    }
    if (sei.hProcess) {
        ::CloseHandle(sei.hProcess);
    }

    // Never force-kill Steam; wait gracefully up to timeout_seconds (60 s default).
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeout_seconds);
    while (std::chrono::steady_clock::now() < deadline) {
        if (!IsSteamRunning()) {
            return {true, {}};
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    return {false, "Timed out waiting for Steam to close gracefully"};
}

opi::CpuTopologySnapshot WinPlatformAdapter::ProbeCpuTopology() const {
    opi::CpuTopologySnapshot snap;
    DWORD len = 0;
    ::GetLogicalProcessorInformationEx(RelationAll, nullptr, &len);
    if (len == 0) {
        return snap;
    }
    std::vector<std::uint8_t> buf(len);
    if (!::GetLogicalProcessorInformationEx(
            RelationAll,
            reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data()),
            &len)) {
        return snap;
    }

    std::uint32_t phys = 0;
    std::uint32_t logi = 0;
    std::uint8_t min_eff = 255;
    std::uint8_t max_eff = 0;
    std::uint32_t ccd_idx = 0;

    std::size_t offset = 0;
    while (offset < len) {
        const auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data() + offset);
        if (info->Size == 0) break;

        if (info->Relationship == RelationProcessorCore) {
            ++phys;
            min_eff = std::min<std::uint8_t>(min_eff, info->Processor.EfficiencyClass);
            max_eff = std::max<std::uint8_t>(max_eff, info->Processor.EfficiencyClass);
            opi::CpuCoreClassInfo cc;
            cc.core_index = phys - 1;
            cc.efficiency_class = info->Processor.EfficiencyClass;
            for (WORD g = 0; g < info->Processor.GroupCount; ++g) {
                KAFFINITY mask = info->Processor.GroupMask[g].Mask;
                for (std::uint32_t b = 0; b < 64; ++b) {
                    if ((mask >> b) & 1ull) {
                        ++logi;
                        cc.cpu_set_ids.push_back(static_cast<std::uint32_t>(info->Processor.GroupMask[g].Group * 64u + b));
                    }
                }
            }
            snap.core_classes.push_back(std::move(cc));
        } else if (info->Relationship == RelationCache && info->Cache.Level == 3) {
            opi::CpuCcdInfo ccd;
            ccd.id = ccd_idx++;
            ccd.l3_bytes = info->Cache.CacheSize;
            KAFFINITY mask = info->Cache.GroupMask.Mask;
            for (std::uint32_t b = 0; b < 64; ++b) {
                if ((mask >> b) & 1ull) {
                    ccd.cpu_set_ids.push_back(static_cast<std::uint32_t>(info->Cache.GroupMask.Group * 64u + b));
                }
            }
            snap.ccds.push_back(std::move(ccd));
        }
        offset += info->Size;
    }

    snap.physical_count = phys > 0 ? phys : 4;
    snap.logical_count = logi > 0 ? logi : snap.physical_count;
    snap.is_hybrid_p_e = (max_eff > min_eff && min_eff != 255);
    return snap;
}

opi::HardwareProfile WinPlatformAdapter::ProbeHardware() const {
    opi::HardwareProfile hw;
    const auto topo = ProbeCpuTopology();
    hw.physical_cores = topo.physical_count;
    hw.logical_cores = topo.logical_count;
    hw.is_hybrid_p_e = topo.is_hybrid_p_e;
    hw.is_multi_ccd = topo.ccds.size() > 1;
    std::uint64_t best_l3 = 0;
    for (const auto& c : topo.ccds) {
        best_l3 = std::max(best_l3, c.l3_bytes);
    }
    hw.l3_cache_kb = static_cast<std::uint32_t>(best_l3 / 1024ull);

    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (::GlobalMemoryStatusEx(&mem)) {
        hw.total_ram_mb = static_cast<std::uint64_t>(mem.ullTotalPhys / (1024ull * 1024ull));
    }

    IDXGIFactory4* factory = nullptr;
    if (SUCCEEDED(::CreateDXGIFactory1(__uuidof(IDXGIFactory4), reinterpret_cast<void**>(&factory))) && factory) {
        IDXGIAdapter1* best_adapter = nullptr;
        std::uint64_t best_vram = 0;
        for (UINT i = 0;; ++i) {
            IDXGIAdapter1* ad = nullptr;
            if (factory->EnumAdapters1(i, &ad) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(ad->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                const std::uint64_t ded = static_cast<std::uint64_t>(desc.DedicatedVideoMemory);
                if (ded >= best_vram) {
                    if (best_adapter) best_adapter->Release();
                    best_adapter = ad;
                    best_vram = ded;
                } else {
                    ad->Release();
                }
            } else {
                ad->Release();
            }
        }
        if (best_adapter) {
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(best_adapter->GetDesc1(&desc))) {
                hw.gpu_name = WideToUtf8(desc.Description);
                hw.gpu_vendor_id = desc.VendorId;
                hw.gpu_device_id = desc.DeviceId;
                hw.dedicated_vram_mb = static_cast<std::uint64_t>(desc.DedicatedVideoMemory / (1024ull * 1024ull));
                hw.shared_vram_mb = static_cast<std::uint64_t>(desc.SharedSystemMemory / (1024ull * 1024ull));
                if (desc.VendorId == 0x10DE) hw.gpu_vendor = opi::GpuVendor::Nvidia;
                else if (desc.VendorId == 0x1002) hw.gpu_vendor = opi::GpuVendor::Amd;
                else if (desc.VendorId == 0x8086) hw.gpu_vendor = opi::GpuVendor::Intel;
                hw.is_igpu = (hw.dedicated_vram_mb <= 1024);
                hw.is_intel_arc = (hw.gpu_vendor == opi::GpuVendor::Intel &&
                                   hw.gpu_name.find("Arc") != std::string::npos);
            }
            best_adapter->Release();
        }
        factory->Release();
    }

    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (::EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 0) {
        hw.refresh_rate_hz = static_cast<std::uint32_t>(dm.dmDisplayFrequency);
    }
    return hw;
}

bool WinPlatformAdapter::ApplyOsTuning(std::uint32_t deadlock_pid, const opi::OsTuningPlan& plan) {
    HANDLE proc = ::OpenProcess(
        PROCESS_SET_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION,
        FALSE,
        deadlock_pid);
    if (!proc) {
        return false;
    }

    bool ok = true;
    if (plan.disable_eco_qos) {
        PROCESS_POWER_THROTTLING_STATE pts{};
        pts.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        pts.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        pts.StateMask = 0;
        (void)::SetProcessInformation(proc, ProcessPowerThrottling, &pts, sizeof(pts));
    }

    if (plan.priority_class == "ABOVE_NORMAL") {
        ok = (::SetPriorityClass(proc, ABOVE_NORMAL_PRIORITY_CLASS) != 0) && ok;
    }

    if (plan.mode == opi::TopologyMode::BalancedSoftCpuSets && !plan.target_cpu_set_ids.empty()) {
        using FnSetThreadSelectedCpuSets = BOOL(WINAPI*)(HANDLE, const ULONG*, ULONG);
        HMODULE k32 = ::GetModuleHandleW(L"kernel32.dll");
        auto fn_set_cpusets = k32
            ? reinterpret_cast<FnSetThreadSelectedCpuSets>(::GetProcAddress(k32, "SetThreadSelectedCpuSets"))
            : nullptr;
        if (fn_set_cpusets) {
            HANDLE tsnap = ::CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            if (tsnap != INVALID_HANDLE_VALUE) {
                THREADENTRY32 te{};
                te.dwSize = sizeof(te);
                if (::Thread32First(tsnap, &te)) {
                    do {
                        if (te.th32OwnerProcessID == deadlock_pid) {
                            HANDLE th = ::OpenThread(THREAD_SET_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
                            if (th) {
                                (void)fn_set_cpusets(
                                    th,
                                    reinterpret_cast<const ULONG*>(plan.target_cpu_set_ids.data()),
                                    static_cast<ULONG>(plan.target_cpu_set_ids.size()));
                                ::CloseHandle(th);
                            }
                        }
                    } while (::Thread32Next(tsnap, &te));
                }
                ::CloseHandle(tsnap);
            }
        }
    }

    ::CloseHandle(proc);
    return ok;
}

} // namespace opi::win

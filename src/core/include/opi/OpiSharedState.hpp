#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace opi {

constexpr std::uint32_t kOpiSharedStateMagic = 0x4F504953u; // 'OPIS'
constexpr std::uint32_t kOpiSharedStateVersion = 1u;
constexpr const char* kOpiSharedMemoryName = "Local\\DeadlockOPI_ShmV1";

// Plain-data payload matching docs/specs/05-render-and-engine-hooks.md §6.2(a).
// Strictly aggregate scalars only: zero enemy coordinates, zero ESP data.
struct OpiSharedStatePayloadV1 {
    std::uint32_t magic = kOpiSharedStateMagic;
    std::uint32_t version = kOpiSharedStateVersion;

    // Telemetry 5A / external (always populated)
    float frameTimeMs_ema = 0.0f;
    float frameTimeMs_p99_2s = 0.0f;
    float gpuTimeMs_last = 0.0f;
    std::uint32_t vramUsedMB = 0;
    std::uint32_t vramBudgetMB = 0;
    float sessionMinutes = 0.0f;
    float laneBaselineMs = 0.0f;

    // Optional semantic aggregate context (0 = render-only mode)
    std::uint8_t hasGameContext = 0;
    std::uint8_t gameState = 0;
    std::uint8_t isPaused = 0;
    std::uint8_t heroesInCombatRad = 0;
    std::uint8_t activeUltimates = 0;
    std::uint8_t damageEventsPerSec = 0;

    // Governor outputs (L0..L3)
    std::uint8_t governorLevel = 0;
    std::uint8_t killSwitchTripped = 0;
    std::uint8_t activeApi = 0; // 0=none, 1=DX11, 2=Vulkan
    std::uint8_t panoramaLiteMode = 0;
    float targetRenderScale = 1.0f;
    float targetMipLodBias = 0.0f;
    std::uint32_t postFxSkipMask = 0;
    std::uint32_t particleBudgetTier = 0;
    std::uint32_t reserved = 0;
};

static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "Seqlock requires lock-free 64-bit atomics");

constexpr std::size_t kOpiSharedStateWordCount =
    (sizeof(OpiSharedStatePayloadV1) + sizeof(std::uint64_t) - 1u) / sizeof(std::uint64_t);

// Lock-free seqlock layout using atomic 64-bit words so concurrent reads/writes
// are 100% C++20 data-race-free and TSan-clean without mutexes on the render thread.
struct alignas(64) OpiSharedStateV1 {
    std::atomic<std::uint64_t> seq{0};
    std::atomic<std::uint64_t> words[kOpiSharedStateWordCount]{};
};

void InitializeSharedState(OpiSharedStateV1* shm);
void WriteSeqlock(OpiSharedStateV1* shm, const OpiSharedStatePayloadV1& payload);
bool ReadSeqlock(const OpiSharedStateV1* shm, OpiSharedStatePayloadV1* out, int max_spins = 64);

class OpiSharedMemoryRegion {
public:
    OpiSharedMemoryRegion() = default;
    ~OpiSharedMemoryRegion();

    OpiSharedMemoryRegion(const OpiSharedMemoryRegion&) = delete;
    OpiSharedMemoryRegion& operator=(const OpiSharedMemoryRegion&) = delete;
    OpiSharedMemoryRegion(OpiSharedMemoryRegion&& other) noexcept;
    OpiSharedMemoryRegion& operator=(OpiSharedMemoryRegion&& other) noexcept;

    bool OpenFileBacked(const std::filesystem::path& path, bool create, std::string* out_error = nullptr);
    bool OpenNamed(std::string_view name, bool create, std::string* out_error = nullptr);
    void Close();

    bool IsOpen() const { return ptr_ != nullptr; }
    OpiSharedStateV1* Get() { return ptr_; }
    const OpiSharedStateV1* Get() const { return ptr_; }

private:
    OpiSharedStateV1* ptr_ = nullptr;
    void* native_handle_ = nullptr;
    int fd_ = -1;
};

} // namespace opi

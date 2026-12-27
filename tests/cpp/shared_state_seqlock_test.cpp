#include "opi/OpiSharedState.hpp"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <thread>

namespace {

void Expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

} // namespace

int main() {
    // 1. Basic init/write/read round-trip
    opi::OpiSharedStateV1 shm{};
    opi::InitializeSharedState(&shm);

    opi::OpiSharedStatePayloadV1 w{};
    w.frameTimeMs_ema = 12.5f;
    w.frameTimeMs_p99_2s = 19.25f;
    w.gpuTimeMs_last = 8.75f;
    w.vramUsedMB = 2048;
    w.vramBudgetMB = 4096;
    w.sessionMinutes = 37.5f;
    w.governorLevel = 2;
    w.targetRenderScale = 0.80f;
    w.targetMipLodBias = 1.00f;
    w.postFxSkipMask = 0x3u;
    opi::WriteSeqlock(&shm, w);

    opi::OpiSharedStatePayloadV1 r{};
    Expect(opi::ReadSeqlock(&shm, &r), "ReadSeqlock must succeed");
    Expect(r.magic == opi::kOpiSharedStateMagic && r.version == opi::kOpiSharedStateVersion, "magic/version mismatch");
    Expect(std::fabs(r.frameTimeMs_ema - 12.5f) < 1e-4f, "ema mismatch");
    Expect(r.vramUsedMB == 2048 && r.vramBudgetMB == 4096, "vram mismatch");
    Expect(r.governorLevel == 2 && r.postFxSkipMask == 0x3u, "governor fields mismatch");

    // 2. Concurrent multi-threaded seqlock stress test (TSan target!)
    {
        opi::OpiSharedStatePayloadV1 seed{};
        seed.vramUsedMB = 0u;
        seed.vramBudgetMB = 0u;
        seed.postFxSkipMask = 0xA5A5A5A5u;
        seed.governorLevel = 0u;
        opi::WriteSeqlock(&shm, seed);
    }
    std::atomic<bool> stop{false};
    std::atomic<int> readers_started{0};
    std::atomic<int> consistent_reads{0};

    std::thread writer([&]() {
        while (readers_started.load(std::memory_order_acquire) < 2) {
            std::this_thread::yield();
        }
        for (uint32_t i = 1; i <= 50000; ++i) {
            opi::OpiSharedStatePayloadV1 p{};
            p.vramUsedMB = i;
            p.vramBudgetMB = i * 2u;
            p.postFxSkipMask = i ^ 0xA5A5A5A5u;
            p.governorLevel = static_cast<uint8_t>(i & 3u);
            p.frameTimeMs_ema = static_cast<float>(i);
            p.targetRenderScale = (p.governorLevel == 0) ? 1.0f : (p.governorLevel == 1 ? 0.90f : (p.governorLevel == 2 ? 0.80f : 0.67f));
            opi::WriteSeqlock(&shm, p);
        }
        stop.store(true, std::memory_order_release);
    });

    auto reader_fn = [&]() {
        readers_started.fetch_add(1, std::memory_order_release);
        while (!stop.load(std::memory_order_acquire)) {
            opi::OpiSharedStatePayloadV1 p{};
            if (opi::ReadSeqlock(&shm, &p)) {
                Expect(p.magic == opi::kOpiSharedStateMagic, "torn magic");
                Expect(p.version == opi::kOpiSharedStateVersion, "torn version");
                Expect(p.vramBudgetMB == p.vramUsedMB * 2u, "torn vram pair");
                Expect(p.postFxSkipMask == (p.vramUsedMB ^ 0xA5A5A5A5u), "torn mask");
                Expect(p.governorLevel == static_cast<uint8_t>(p.vramUsedMB & 3u), "torn level");
                consistent_reads.fetch_add(1, std::memory_order_relaxed);
            }
        }
    };
    std::thread r1(reader_fn);
    std::thread r2(reader_fn);
    writer.join();
    r1.join();
    r2.join();
    Expect(consistent_reads.load() > 0, "readers must observe consistent snapshots");

    // 3. File-backed shared memory region round-trip across two mappings
    const auto tmp = std::filesystem::temp_directory_path() / "opi_shm_seqlock_test.bin";
    std::filesystem::remove(tmp);
    {
        opi::OpiSharedMemoryRegion creator;
        std::string err;
        Expect(creator.OpenFileBacked(tmp, true, &err), err.c_str());
        opi::OpiSharedStatePayloadV1 p{};
        p.activeApi = 2;
        p.targetMipLodBias = 1.25f;
        p.vramUsedMB = 1500;
        opi::WriteSeqlock(creator.Get(), p);

        opi::OpiSharedMemoryRegion consumer;
        Expect(consumer.OpenFileBacked(tmp, false, &err), err.c_str());
        opi::OpiSharedStatePayloadV1 out{};
        Expect(opi::ReadSeqlock(consumer.Get(), &out), "consumer read failed");
        Expect(out.activeApi == 2 && out.vramUsedMB == 1500 && std::fabs(out.targetMipLodBias - 1.25f) < 1e-4f,
               "file-backed shm mismatch");
    }
    std::filesystem::remove(tmp);

    std::cout << "shared_state_seqlock_test: PASS (reads=" << consistent_reads.load() << ")\n";
    return 0;
}

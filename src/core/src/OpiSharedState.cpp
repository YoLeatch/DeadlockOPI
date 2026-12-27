#include "opi/OpiSharedState.hpp"

#include <cstring>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace opi {

namespace {

std::size_t ByteOffsetSafeSize() {
    return sizeof(OpiSharedStateV1);
}

#if !defined(_WIN32)
std::filesystem::path NamedFallbackPath(std::string_view name) {
    std::string sanitized;
    sanitized.reserve(name.size() + 16);
    for (char c : name) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
            sanitized.push_back(c);
        } else {
            sanitized.push_back('_');
        }
    }
    return std::filesystem::temp_directory_path() / (sanitized + ".shm");
}
#endif

} // namespace

void InitializeSharedState(OpiSharedStateV1* shm) {
    if (!shm) {
        return;
    }
    shm->seq.store(0u, std::memory_order_relaxed);
    OpiSharedStatePayloadV1 initial{};
    WriteSeqlock(shm, initial);
}

void WriteSeqlock(OpiSharedStateV1* shm, const OpiSharedStatePayloadV1& payload) {
    if (!shm) {
        return;
    }
    std::uint64_t packed[kOpiSharedStateWordCount]{};
    std::memcpy(packed, &payload, sizeof(payload));

    const std::uint64_t cur = shm->seq.load(std::memory_order_relaxed);
    const std::uint64_t odd = (cur & 1u) ? cur : (cur + 1u);
    shm->seq.store(odd, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);

    for (std::size_t i = 0; i < kOpiSharedStateWordCount; ++i) {
        shm->words[i].store(packed[i], std::memory_order_relaxed);
    }

    shm->seq.store(odd + 1u, std::memory_order_release);
}

bool ReadSeqlock(const OpiSharedStateV1* shm, OpiSharedStatePayloadV1* out, int max_spins) {
    if (!shm || !out) {
        return false;
    }
    std::uint64_t packed[kOpiSharedStateWordCount]{};
    for (int spin = 0; spin < max_spins; ++spin) {
        const std::uint64_t s0 = shm->seq.load(std::memory_order_acquire);
        if ((s0 & 1u) != 0u) {
            continue;
        }
        for (std::size_t i = 0; i < kOpiSharedStateWordCount; ++i) {
            packed[i] = shm->words[i].load(std::memory_order_relaxed);
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        const std::uint64_t s1 = shm->seq.load(std::memory_order_relaxed);
        if (s0 == s1) {
            std::memcpy(out, packed, sizeof(*out));
            if (out->magic != kOpiSharedStateMagic || out->version != kOpiSharedStateVersion) {
                return false;
            }
            return true;
        }
    }
    return false;
}

OpiSharedMemoryRegion::~OpiSharedMemoryRegion() {
    Close();
}

OpiSharedMemoryRegion::OpiSharedMemoryRegion(OpiSharedMemoryRegion&& other) noexcept
    : ptr_(std::exchange(other.ptr_, nullptr)),
      native_handle_(std::exchange(other.native_handle_, nullptr)),
      fd_(std::exchange(other.fd_, -1)) {}

OpiSharedMemoryRegion& OpiSharedMemoryRegion::operator=(OpiSharedMemoryRegion&& other) noexcept {
    if (this != &other) {
        Close();
        ptr_ = std::exchange(other.ptr_, nullptr);
        native_handle_ = std::exchange(other.native_handle_, nullptr);
        fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
}

bool OpiSharedMemoryRegion::OpenFileBacked(const std::filesystem::path& path, bool create, std::string* out_error) {
    Close();
    const std::size_t bytes = ByteOffsetSafeSize();

#if defined(_WIN32)
    const DWORD desired_access = create ? (GENERIC_READ | GENERIC_WRITE) : (GENERIC_READ | GENERIC_WRITE);
    const DWORD disposition = create ? OPEN_ALWAYS : OPEN_EXISTING;
    HANDLE file = ::CreateFileW(
        path.c_str(),
        desired_access,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        disposition,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (out_error) *out_error = "CreateFileW failed for shared memory file";
        return false;
    }
    LARGE_INTEGER sz{};
    sz.QuadPart = static_cast<LONGLONG>(bytes);
    if (create) {
        if (!::SetFilePointerEx(file, sz, nullptr, FILE_BEGIN) || !::SetEndOfFile(file)) {
            ::CloseHandle(file);
            if (out_error) *out_error = "Failed to size shared memory file";
            return false;
        }
    }
    HANDLE mapping = ::CreateFileMappingW(file, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(bytes), nullptr);
    ::CloseHandle(file);
    if (!mapping) {
        if (out_error) *out_error = "CreateFileMappingW failed";
        return false;
    }
    void* view = ::MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, bytes);
    if (!view) {
        ::CloseHandle(mapping);
        if (out_error) *out_error = "MapViewOfFile failed";
        return false;
    }
    native_handle_ = mapping;
    ptr_ = static_cast<OpiSharedStateV1*>(view);
    if (create && ptr_->seq.load(std::memory_order_relaxed) == 0u) {
        InitializeSharedState(ptr_);
    }
    return true;
#else
    if (create && path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    const int flags = create ? (O_RDWR | O_CREAT) : O_RDWR;
    const int fd = ::open(path.c_str(), flags, 0600);
    if (fd < 0) {
        if (out_error) *out_error = "open() failed for shared memory file: " + path.string();
        return false;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0) {
        ::close(fd);
        if (out_error) *out_error = "fstat() failed for shared memory file";
        return false;
    }
    const bool needs_init = (st.st_size < static_cast<off_t>(bytes));
    if (needs_init) {
        if (!create) {
            ::close(fd);
            if (out_error) *out_error = "Shared memory file is smaller than OpiSharedStateV1";
            return false;
        }
        if (::ftruncate(fd, static_cast<off_t>(bytes)) != 0) {
            ::close(fd);
            if (out_error) *out_error = "ftruncate() failed for shared memory file";
            return false;
        }
    }
    void* view = ::mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (view == MAP_FAILED) {
        ::close(fd);
        if (out_error) *out_error = "mmap() failed for shared memory file";
        return false;
    }
    fd_ = fd;
    ptr_ = static_cast<OpiSharedStateV1*>(view);
    if (needs_init) {
        InitializeSharedState(ptr_);
    }
    return true;
#endif
}

bool OpiSharedMemoryRegion::OpenNamed(std::string_view name, bool create, std::string* out_error) {
#if defined(_WIN32)
    Close();
    const std::size_t bytes = ByteOffsetSafeSize();
    const std::wstring wname(name.begin(), name.end());
    HANDLE mapping = create
        ? ::CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(bytes), wname.c_str())
        : ::OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, wname.c_str());
    if (!mapping) {
        if (out_error) *out_error = "Named file mapping failed";
        return false;
    }
    const bool already_exists = (::GetLastError() == ERROR_ALREADY_EXISTS);
    void* view = ::MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, bytes);
    if (!view) {
        ::CloseHandle(mapping);
        if (out_error) *out_error = "MapViewOfFile failed for named mapping";
        return false;
    }
    native_handle_ = mapping;
    ptr_ = static_cast<OpiSharedStateV1*>(view);
    if (create && !already_exists) {
        InitializeSharedState(ptr_);
    }
    return true;
#else
    return OpenFileBacked(NamedFallbackPath(name), create, out_error);
#endif
}

void OpiSharedMemoryRegion::Close() {
#if defined(_WIN32)
    if (ptr_) {
        ::UnmapViewOfFile(ptr_);
        ptr_ = nullptr;
    }
    if (native_handle_) {
        ::CloseHandle(static_cast<HANDLE>(native_handle_));
        native_handle_ = nullptr;
    }
#else
    if (ptr_) {
        ::munmap(ptr_, ByteOffsetSafeSize());
        ptr_ = nullptr;
    }
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
#endif
}

} // namespace opi

#include "opi/PlatformAdapter.hpp"

#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

#if !defined(_WIN32)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace opi {

std::optional<std::string> PosixPlatformAdapter::ReadTextFile(const std::filesystem::path& path) const {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream oss;
    oss << in.rdbuf();
    return oss.str();
}

std::optional<std::vector<std::uint8_t>> PosixPlatformAdapter::ReadBinaryFile(const std::filesystem::path& path) const {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        return std::nullopt;
    }
    const auto size = in.tellg();
    if (size < 0) {
        return std::nullopt;
    }
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(size));
    in.seekg(0, std::ios::beg);
    if (!buf.empty()) {
        in.read(reinterpret_cast<char*>(buf.data()), size);
        if (!in) {
            return std::nullopt;
        }
    }
    return buf;
}

IoResult PosixPlatformAdapter::WriteFileAtomic(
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
    tmp_path += ".opi.tmp";

#if !defined(_WIN32)
    const int fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return {false, "Failed to open temporary file for atomic write"};
    }
    std::size_t written = 0;
    while (written < bytes.size()) {
        const ssize_t n = ::write(fd, bytes.data() + written, bytes.size() - written);
        if (n <= 0) {
            ::close(fd);
            std::filesystem::remove(tmp_path, ec);
            return {false, "Failed while writing temporary file"};
        }
        written += static_cast<std::size_t>(n);
    }
    if (::fsync(fd) != 0) {
        ::close(fd);
        std::filesystem::remove(tmp_path, ec);
        return {false, "fsync failed on temporary file"};
    }
    ::close(fd);
#else
    std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return {false, "Failed to open temporary file"};
    }
    if (!bytes.empty()) {
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    out.flush();
    if (!out) {
        out.close();
        std::filesystem::remove(tmp_path, ec);
        return {false, "Failed to write temporary file"};
    }
    out.close();
#endif

    std::filesystem::rename(tmp_path, path, ec);
    if (ec) {
        std::filesystem::remove(tmp_path, ec);
        return {false, "Atomic rename failed: " + ec.message()};
    }
    return {true, {}};
}

IoResult PosixPlatformAdapter::WriteTextFileAtomic(
    const std::filesystem::path& path,
    std::string_view text) {
    std::vector<std::uint8_t> bytes(text.begin(), text.end());
    return WriteFileAtomic(path, bytes);
}

bool PosixPlatformAdapter::FileExists(const std::filesystem::path& path) const {
    std::error_code ec;
    return std::filesystem::exists(path, ec);
}

std::vector<std::string> PosixPlatformAdapter::ListDirectories(const std::filesystem::path& path) const {
    std::vector<std::string> out;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || !std::filesystem::is_directory(path, ec)) {
        return out;
    }
    for (const auto& entry : std::filesystem::directory_iterator(path, ec)) {
        if (entry.is_directory(ec)) {
            out.push_back(entry.path().filename().string());
        }
    }
    return out;
}

HardwareProfile PosixPlatformAdapter::ProbeHardware() const {
    HardwareProfile hw;
    hw.cpu_vendor = "Unknown";
    hw.cpu_brand = "Generic Linux/CI Host";
    hw.gpu_vendor = GpuVendor::Unknown;
    hw.gpu_name = "Unknown GPU";
    return hw;
}

std::string PosixPlatformAdapter::CurrentUtcTimestampIso() const {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#if defined(_WIN32)
    gmtime_s(&utc, &tt);
#else
    gmtime_r(&tt, &utc);
#endif
    std::ostringstream oss;
    oss << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

} // namespace opi

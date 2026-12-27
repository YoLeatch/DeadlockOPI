#pragma once

#include "opi/HardwareProfile.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace opi {

struct IoResult {
    bool ok = false;
    std::string error;
};

struct IPlatformAdapter {
    virtual ~IPlatformAdapter() = default;

    virtual std::optional<std::string> ReadTextFile(const std::filesystem::path& path) const = 0;
    virtual std::optional<std::vector<std::uint8_t>> ReadBinaryFile(const std::filesystem::path& path) const = 0;
    virtual IoResult WriteFileAtomic(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) = 0;
    virtual IoResult WriteTextFileAtomic(const std::filesystem::path& path, std::string_view text) = 0;
    virtual bool FileExists(const std::filesystem::path& path) const = 0;
    virtual std::vector<std::string> ListDirectories(const std::filesystem::path& path) const = 0;

    virtual bool IsDeadlockRunning() const = 0;
    virtual bool IsSteamRunning() const = 0;
    virtual IoResult ShutdownSteamGraceful(int timeout_seconds) = 0;

    virtual HardwareProfile ProbeHardware() const = 0;
    virtual std::string CurrentUtcTimestampIso() const = 0;
};

class PosixPlatformAdapter : public IPlatformAdapter {
public:
    std::optional<std::string> ReadTextFile(const std::filesystem::path& path) const override;
    std::optional<std::vector<std::uint8_t>> ReadBinaryFile(const std::filesystem::path& path) const override;
    IoResult WriteFileAtomic(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) override;
    IoResult WriteTextFileAtomic(const std::filesystem::path& path, std::string_view text) override;
    bool FileExists(const std::filesystem::path& path) const override;
    std::vector<std::string> ListDirectories(const std::filesystem::path& path) const override;

    bool IsDeadlockRunning() const override { return false; }
    bool IsSteamRunning() const override { return false; }
    IoResult ShutdownSteamGraceful(int /*timeout_seconds*/) override { return {true, {}}; }

    HardwareProfile ProbeHardware() const override;
    std::string CurrentUtcTimestampIso() const override;
};

} // namespace opi

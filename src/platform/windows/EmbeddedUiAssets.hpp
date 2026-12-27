#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace opi::win {

struct EmbeddedAsset {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    const char* mime = "application/octet-stream";
};

std::optional<EmbeddedAsset> GetEmbeddedUiAsset(std::string_view route);

} // namespace opi::win

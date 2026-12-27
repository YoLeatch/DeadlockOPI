#pragma once

#include <string>
#include <string_view>

namespace opi {

struct SanitizeResult {
    bool ok = false;
    std::string sanitized_json;
    std::size_t stripped_fields = 0;
    std::string error;
};

class PrivacySanitizer {
public:
    static SanitizeResult SanitizeScorecardJson(std::string_view raw_json);
    static bool ContainsForbiddenIdentifier(std::string_view text);
};

} // namespace opi

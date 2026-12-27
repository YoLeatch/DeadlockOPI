#include "opi/SpirvShaderProfiler.hpp"

#include <nlohmann/json.hpp>

#define XXH_INLINE_ALL
#include "xxhash/xxhash.h"

#include <charconv>
#include <cstring>
#include <exception>
#include <iomanip>
#include <sstream>

namespace opi {
namespace {

using json = nlohmann::json;

constexpr std::uint32_t kSpirvMagic = 0x07230203u;
constexpr std::uint32_t kDxbcMagic = 0x43425844u; // 'DXBC' LE

constexpr std::uint16_t kOpEntryPoint = 15u;
constexpr std::uint16_t kOpVariable = 59u;

constexpr std::uint32_t kExecModelVertex = 0u;
constexpr std::uint32_t kExecModelFragment = 4u;
constexpr std::uint32_t kExecModelGlCompute = 5u;

constexpr std::uint32_t kStorageClassInput = 1u;
constexpr std::uint32_t kStorageClassOutput = 3u;

std::uint32_t ReadU32Le(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8u) |
           (static_cast<std::uint32_t>(p[2]) << 16u) |
           (static_cast<std::uint32_t>(p[3]) << 24u);
}

std::string ReadSpirvString(const std::uint32_t* words, std::size_t max_words) {
    std::string out;
    for (std::size_t i = 0; i < max_words; ++i) {
        const std::uint32_t w = words[i];
        for (int b = 0; b < 4; ++b) {
            const char ch = static_cast<char>((w >> (b * 8)) & 0xFFu);
            if (ch == '\0') {
                return out;
            }
            out.push_back(ch);
        }
    }
    return out;
}

bool IsImageSampleOrFetchOpcode(std::uint16_t opcode) {
    // OpImageSampleImplicitLod..OpImageSampleProjDrefExplicitLod (87..94), OpImageFetch (95), OpImageRead (98)
    return (opcode >= 87u && opcode <= 95u) || opcode == 98u;
}

} // namespace

std::uint64_t SpirvShaderProfiler::HashBytecodeXxh3_64(const void* data, std::size_t size) {
    if (!data || size == 0) {
        return 0u;
    }
    return static_cast<std::uint64_t>(XXH3_64bits(data, size));
}

std::string SpirvShaderProfiler::FormatHashHex(std::uint64_t hash) {
    std::ostringstream oss;
    oss << "0x" << std::hex << std::setfill('0') << std::setw(16) << hash;
    return oss.str();
}

bool SpirvShaderProfiler::ParseHashHex(std::string_view text, std::uint64_t* out) {
    if (!out || text.empty()) {
        return false;
    }
    if (text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text.remove_prefix(2);
    }
    if (text.empty()) {
        return false;
    }
    std::uint64_t val = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), val, 16);
    if (ec != std::errc{} || ptr != text.data() + text.size()) {
        return false;
    }
    *out = val;
    return true;
}

SpirvInspection SpirvShaderProfiler::InspectSpirv(const std::uint32_t* words, std::size_t word_count) {
    SpirvInspection res;
    if (!words || word_count < 5u) {
        res.error = "SPIR-V buffer smaller than 5-word header";
        return res;
    }
    if (words[0] != kSpirvMagic) {
        res.error = "Invalid SPIR-V magic";
        return res;
    }
    res.valid = true;
    res.version = words[1];
    res.bound = words[3];
    res.hash_xxh3_64 = HashBytecodeXxh3_64(words, word_count * sizeof(std::uint32_t));

    std::size_t idx = 5u;
    while (idx < word_count) {
        const std::uint32_t header = words[idx];
        const std::uint16_t inst_words = static_cast<std::uint16_t>(header >> 16u);
        const std::uint16_t opcode = static_cast<std::uint16_t>(header & 0xFFFFu);
        if (inst_words == 0u || idx + inst_words > word_count) {
            res.valid = false;
            res.error = "Truncated SPIR-V instruction stream";
            return res;
        }

        if (opcode == kOpEntryPoint && inst_words >= 4u && res.entry_point.empty()) {
            const std::uint32_t model = words[idx + 1u];
            if (model == kExecModelVertex) res.stage = ShaderStageKind::Vertex;
            else if (model == kExecModelFragment) res.stage = ShaderStageKind::Fragment;
            else if (model == kExecModelGlCompute) res.stage = ShaderStageKind::Compute;
            else res.stage = ShaderStageKind::Other;
            res.entry_point = ReadSpirvString(words + idx + 3u, inst_words - 3u);
        } else if (opcode == kOpVariable && inst_words >= 4u) {
            const std::uint32_t storage_class = words[idx + 3u];
            if (storage_class == kStorageClassInput) res.input_vars++;
            else if (storage_class == kStorageClassOutput) res.output_vars++;
        } else if (IsImageSampleOrFetchOpcode(opcode)) {
            res.image_sample_ops++;
        }

        idx += inst_words;
    }

    return res;
}

DxbcInspection SpirvShaderProfiler::InspectDxbc(const std::uint8_t* bytes, std::size_t size) {
    DxbcInspection res;
    if (!bytes || size < 32u) {
        res.error = "DXBC buffer smaller than 32-byte header";
        return res;
    }
    if (ReadU32Le(bytes) != kDxbcMagic) {
        res.error = "Invalid DXBC magic";
        return res;
    }
    const std::uint32_t total_size = ReadU32Le(bytes + 24u);
    const std::uint32_t chunk_count = ReadU32Le(bytes + 28u);
    if (total_size > size || total_size < 32u) {
        res.error = "DXBC total_size out of bounds";
        return res;
    }
    if (chunk_count > 1024u || 32u + static_cast<std::size_t>(chunk_count) * 4u > size) {
        res.error = "DXBC chunk table out of bounds";
        return res;
    }
    res.valid = true;
    res.total_size = total_size;
    res.chunk_count = chunk_count;
    res.hash_xxh3_64 = HashBytecodeXxh3_64(bytes, size);
    return res;
}

EthicalCheckResult SpirvShaderProfiler::EvaluateEthicalVeto(const ShaderCandidateContext& ctx) {
    if (ctx.suspected_tactical_or_telegraph) {
        return {false, true, "VETO_TACTICAL_OR_TELEGRAPH"};
    }
    if (ctx.is_swapchain_present_pass) {
        return {false, true, "VETO_SWAPCHAIN_PRESENT_PASS"};
    }
    if (ctx.writes_depth_or_stencil) {
        return {false, true, "VETO_WRITES_DEPTH_STENCIL"};
    }
    if (ctx.has_depth_attachment && !ctx.alpha_blend) {
        return {false, true, "VETO_OPAQUE_SCENE_DEPTH"};
    }
    if (!ctx.is_compute && ctx.vertex_count > 6u) {
        return {false, true, "VETO_NON_FULLSCREEN_GEOMETRY"};
    }
    if (!ctx.rt_in_ne_rt_out) {
        return {false, true, "VETO_INPLACE_OR_FINAL_BLIT"};
    }
    return {true, false, "POSTFX_CANDIDATE_REQUIRES_AB"};
}

bool SpirvShaderProfiler::ParseProfileJson(
    std::string_view json_text,
    ShaderProfileManifest* out,
    std::string* out_error) {
    if (!out) {
        if (out_error) *out_error = "Output pointer is null";
        return false;
    }
    json j;
    try {
        j = json::parse(json_text.begin(), json_text.end());
    } catch (const std::exception& ex) {
        if (out_error) *out_error = std::string("Invalid shader profile JSON: ") + ex.what();
        return false;
    }
    if (!j.is_object()) {
        if (out_error) *out_error = "Shader profile root must be object";
        return false;
    }
    ShaderProfileManifest m;
    m.schema_version = j.value("schema_version", 1);
    m.deadlock_build_number = j.value("deadlock_build_number", 0u);
    m.graphics_api = j.value("graphics_api", std::string("vulkan"));
    m.generated_at_utc = j.value("generated_at_utc", std::string());

    if (const auto it = j.find("entries"); it != j.end() && it->is_array()) {
        for (const auto& e : *it) {
            if (!e.is_object()) continue;
            ShaderProfileEntry entry;
            const std::string hex = e.value("hash_xxh3_64", std::string());
            if (!ParseHashHex(hex, &entry.hash_xxh3_64)) {
                continue;
            }
            entry.stage = e.value("stage", std::string("pixel"));
            entry.rt_ratio = e.value("rt_ratio", std::string("1.0x"));
            entry.has_depth_attachment = e.value("has_depth_attachment", false);
            entry.alpha_blend = e.value("alpha_blend", false);
            entry.avg_gpu_ms_sandbox = e.value("avg_gpu_ms_sandbox", 0.0);
            entry.classification = e.value("classification", std::string("postfx_candidate"));
            entry.ethical_veto = e.value("ethical_veto", false);
            entry.user_verified_ab = e.value("user_verified_ab", false);
            entry.skip_from_level = e.value("skip_from_level", 2);
            m.entries.push_back(std::move(entry));
        }
    }

    *out = std::move(m);
    return true;
}

std::string SpirvShaderProfiler::SerializeProfileJson(const ShaderProfileManifest& manifest) {
    json entries = json::array();
    for (const auto& e : manifest.entries) {
        entries.push_back({
            {"hash_xxh3_64", FormatHashHex(e.hash_xxh3_64)},
            {"stage", e.stage},
            {"rt_ratio", e.rt_ratio},
            {"has_depth_attachment", e.has_depth_attachment},
            {"alpha_blend", e.alpha_blend},
            {"avg_gpu_ms_sandbox", e.avg_gpu_ms_sandbox},
            {"classification", e.classification},
            {"ethical_veto", e.ethical_veto},
            {"user_verified_ab", e.user_verified_ab},
            {"skip_from_level", e.skip_from_level}
        });
    }
    json root = {
        {"schema_version", manifest.schema_version},
        {"deadlock_build_number", manifest.deadlock_build_number},
        {"graphics_api", manifest.graphics_api},
        {"generated_at_utc", manifest.generated_at_utc},
        {"entries", std::move(entries)}
    };
    return root.dump(2) + "\n";
}

bool SpirvShaderProfiler::IsShaderBypassAllowed(
    const ShaderProfileManifest& manifest,
    std::uint32_t current_build_number,
    std::uint64_t hash_xxh3_64,
    int governor_level) {
    if (manifest.deadlock_build_number == 0u || manifest.deadlock_build_number != current_build_number) {
        return false;
    }
    for (const auto& e : manifest.entries) {
        if (e.hash_xxh3_64 == hash_xxh3_64) {
            if (e.ethical_veto || !e.user_verified_ab) {
                return false;
            }
            return governor_level >= e.skip_from_level;
        }
    }
    return false;
}

} // namespace opi

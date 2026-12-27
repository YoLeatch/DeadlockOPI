#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace opi {

enum class ShaderStageKind {
    Unknown,
    Vertex,
    Fragment,
    Compute,
    Other
};

struct SpirvInspection {
    bool valid = false;
    std::uint32_t version = 0;
    std::uint32_t bound = 0;
    std::uint64_t hash_xxh3_64 = 0;
    ShaderStageKind stage = ShaderStageKind::Unknown;
    std::string entry_point;
    std::uint32_t image_sample_ops = 0;
    std::uint32_t input_vars = 0;
    std::uint32_t output_vars = 0;
    std::string error;
};

struct DxbcInspection {
    bool valid = false;
    std::uint32_t total_size = 0;
    std::uint32_t chunk_count = 0;
    std::uint64_t hash_xxh3_64 = 0;
    std::string error;
};

struct ShaderCandidateContext {
    bool has_depth_attachment = false;
    bool writes_depth_or_stencil = false;
    bool alpha_blend = false;
    bool is_swapchain_present_pass = false;
    bool is_compute = false;
    std::uint32_t vertex_count = 0;
    bool rt_in_ne_rt_out = false;
    bool suspected_tactical_or_telegraph = false;
};

struct EthicalCheckResult {
    bool eligible_postfx_candidate = false;
    bool ethical_veto = false;
    std::string reason;
};

struct ShaderProfileEntry {
    std::uint64_t hash_xxh3_64 = 0;
    std::string stage;
    std::string rt_ratio = "1.0x";
    bool has_depth_attachment = false;
    bool alpha_blend = false;
    double avg_gpu_ms_sandbox = 0.0;
    std::string classification = "postfx_candidate";
    bool ethical_veto = false;
    bool user_verified_ab = false;
    int skip_from_level = 2;
};

struct ShaderProfileManifest {
    int schema_version = 1;
    std::uint32_t deadlock_build_number = 0;
    std::string graphics_api = "vulkan";
    std::string generated_at_utc;
    std::vector<ShaderProfileEntry> entries;
};

class SpirvShaderProfiler {
public:
    static std::uint64_t HashBytecodeXxh3_64(const void* data, std::size_t size);
    static std::string FormatHashHex(std::uint64_t hash);
    static bool ParseHashHex(std::string_view text, std::uint64_t* out);

    static SpirvInspection InspectSpirv(const std::uint32_t* words, std::size_t word_count);
    static DxbcInspection InspectDxbc(const std::uint8_t* bytes, std::size_t size);
    static EthicalCheckResult EvaluateEthicalVeto(const ShaderCandidateContext& ctx);

    static bool ParseProfileJson(std::string_view json_text, ShaderProfileManifest* out, std::string* out_error = nullptr);
    static std::string SerializeProfileJson(const ShaderProfileManifest& manifest);

    static bool IsShaderBypassAllowed(
        const ShaderProfileManifest& manifest,
        std::uint32_t current_build_number,
        std::uint64_t hash_xxh3_64,
        int governor_level);
};

} // namespace opi

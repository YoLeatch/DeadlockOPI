#include "opi/SpirvShaderProfiler.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

namespace {

void Expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

std::vector<uint32_t> MakeMinimalSpirv(uint32_t exec_model, uint32_t include_sample_op) {
    std::vector<uint32_t> w = {
        0x07230203u, // Magic
        0x00010000u, // Version 1.0
        0u,          // Generator
        5u,          // Bound
        0u,          // Schema
        (2u << 16u) | 17u, 1u,                                 // OpCapability Shader
        (3u << 16u) | 14u, 0u, 1u,                             // OpMemoryModel Logical GLSL450
        (5u << 16u) | 15u, exec_model, 1u, 0x6E69616Du, 0u,    // OpEntryPoint <model> %1 "main"
        (2u << 16u) | 19u, 2u,                                 // %2 = OpTypeVoid
        (3u << 16u) | 33u, 3u, 2u,                             // %3 = OpTypeFunction %2
        (5u << 16u) | 54u, 2u, 1u, 0u, 3u,                     // %1 = OpFunction %2 None %3
        (2u << 16u) | 248u, 4u                                 // %4 = OpLabel
    };
    if (include_sample_op) {
        w.push_back((4u << 16u) | 87u); // OpImageSampleImplicitLod
        w.push_back(2u);
        w.push_back(3u);
        w.push_back(4u);
    }
    w.push_back((1u << 16u) | 253u); // OpReturn
    w.push_back((1u << 16u) | 56u);  // OpFunctionEnd
    return w;
}

std::vector<uint8_t> MakeSyntheticDxbc(uint32_t chunks) {
    std::vector<uint8_t> buf(32u + chunks * 4u, 0);
    // 'DXBC' magic
    buf[0] = 'D'; buf[1] = 'X'; buf[2] = 'B'; buf[3] = 'C';
    const uint32_t total = static_cast<uint32_t>(buf.size());
    std::memcpy(buf.data() + 24, &total, 4);
    std::memcpy(buf.data() + 28, &chunks, 4);
    return buf;
}

} // namespace

int main() {
    // 1. SPIR-V inspection & XXH3-64 stability
    const auto frag = MakeMinimalSpirv(4u, 1u);
    const auto insp1 = opi::SpirvShaderProfiler::InspectSpirv(frag.data(), frag.size());
    const auto insp2 = opi::SpirvShaderProfiler::InspectSpirv(frag.data(), frag.size());
    Expect(insp1.valid && insp1.stage == opi::ShaderStageKind::Fragment, "expected valid Fragment SPIR-V");
    Expect(insp1.entry_point == "main", "entry point must be main");
    Expect(insp1.image_sample_ops == 1u, "expected 1 image sample op");
    Expect(insp1.hash_xxh3_64 != 0u && insp1.hash_xxh3_64 == insp2.hash_xxh3_64, "XXH3-64 must be stable");

    const auto comp = MakeMinimalSpirv(5u, 0u);
    const auto cinsp = opi::SpirvShaderProfiler::InspectSpirv(comp.data(), comp.size());
    Expect(cinsp.valid && cinsp.stage == opi::ShaderStageKind::Compute, "expected valid Compute SPIR-V");
    Expect(cinsp.hash_xxh3_64 != insp1.hash_xxh3_64, "different shaders must produce different hashes");

    // 2. DXBC inspection
    const auto dxbc = MakeSyntheticDxbc(3u);
    const auto dinsp = opi::SpirvShaderProfiler::InspectDxbc(dxbc.data(), dxbc.size());
    Expect(dinsp.valid && dinsp.chunk_count == 3u && dinsp.hash_xxh3_64 != 0u, "DXBC parse failed");
    const uint8_t bad_dxbc[32] = {};
    Expect(!opi::SpirvShaderProfiler::InspectDxbc(bad_dxbc, sizeof(bad_dxbc)).valid, "bad DXBC must fail");

    // 3. Ethical veto rules
    opi::ShaderCandidateContext good_postfx;
    good_postfx.has_depth_attachment = false;
    good_postfx.writes_depth_or_stencil = false;
    good_postfx.alpha_blend = true;
    good_postfx.vertex_count = 3;
    good_postfx.rt_in_ne_rt_out = true;
    Expect(opi::SpirvShaderProfiler::EvaluateEthicalVeto(good_postfx).eligible_postfx_candidate, "valid postfx should pass");

    auto opaque_depth = good_postfx;
    opaque_depth.has_depth_attachment = true;
    opaque_depth.alpha_blend = false;
    Expect(opi::SpirvShaderProfiler::EvaluateEthicalVeto(opaque_depth).ethical_veto, "opaque depth must be vetoed");

    auto telegraph = good_postfx;
    telegraph.suspected_tactical_or_telegraph = true;
    Expect(opi::SpirvShaderProfiler::EvaluateEthicalVeto(telegraph).ethical_veto, "telegraph must be vetoed");

    auto swapchain = good_postfx;
    swapchain.is_swapchain_present_pass = true;
    Expect(opi::SpirvShaderProfiler::EvaluateEthicalVeto(swapchain).ethical_veto, "swapchain pass must be vetoed");

    // 4. Manifest serialize/parse + build invalidation + bypass gating
    opi::ShaderProfileManifest m;
    m.deadlock_build_number = 6965u;
    m.graphics_api = "vulkan";
    m.generated_at_utc = "2026-12-27T13:00:00Z";
    opi::ShaderProfileEntry e;
    e.hash_xxh3_64 = insp1.hash_xxh3_64;
    e.stage = "pixel";
    e.ethical_veto = false;
    e.user_verified_ab = true;
    e.skip_from_level = 2;
    m.entries.push_back(e);

    const std::string text = opi::SpirvShaderProfiler::SerializeProfileJson(m);
    opi::ShaderProfileManifest parsed;
    std::string err;
    Expect(opi::SpirvShaderProfiler::ParseProfileJson(text, &parsed, &err), err.c_str());
    Expect(!opi::SpirvShaderProfiler::IsShaderBypassAllowed(parsed, 6965u, insp1.hash_xxh3_64, 1), "L1 < skip_from_level 2");
    Expect(opi::SpirvShaderProfiler::IsShaderBypassAllowed(parsed, 6965u, insp1.hash_xxh3_64, 2), "L2 must allow verified postfx");
    Expect(!opi::SpirvShaderProfiler::IsShaderBypassAllowed(parsed, 6966u, insp1.hash_xxh3_64, 3), "build mismatch must block bypass");

    parsed.entries[0].ethical_veto = true;
    Expect(!opi::SpirvShaderProfiler::IsShaderBypassAllowed(parsed, 6965u, insp1.hash_xxh3_64, 3), "ethical veto must block bypass");

    std::cout << "spirv_shader_profiler_test: PASS\n";
    return 0;
}

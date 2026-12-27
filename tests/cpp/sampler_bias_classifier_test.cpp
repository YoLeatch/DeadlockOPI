#include "opi/SamplerBiasClassifier.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {

void Expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

void ExpectNear(float a, float b, const char* msg) {
    if (std::fabs(a - b) > 1e-4f) {
        std::cerr << "FAIL: " << msg << " (got " << a << ", expected " << b << ")\n";
        std::exit(1);
    }
}

} // namespace

int main() {
    // 1. Hard vetoes (NEVER_BIAS): 0 false positives permitted.
    {
        opi::SamplerDescriptor shadow_pcf;
        shadow_pcf.compare_enable = true;
        shadow_pcf.anisotropy_enable = true;
        shadow_pcf.max_anisotropy = 16.0f;
        shadow_pcf.address_u_repeat = true;
        shadow_pcf.address_v_repeat = true;
        const auto c = opi::SamplerBiasClassifier::Classify(shadow_pcf);
        Expect(c.vetoed && !c.eligible_3d, "shadow PCF must be vetoed");
    }
    {
        opi::SamplerDescriptor unnorm;
        unnorm.unnormalized_coordinates = true;
        unnorm.anisotropy_enable = true;
        unnorm.max_anisotropy = 8.0f;
        const auto c = opi::SamplerBiasClassifier::Classify(unnorm);
        Expect(c.vetoed && !c.eligible_3d, "unnormalized coords must be vetoed");
    }
    {
        opi::SamplerDescriptor lut_nearest;
        lut_nearest.min_filter_nearest = true;
        lut_nearest.mag_filter_nearest = true;
        lut_nearest.address_u_repeat = true;
        lut_nearest.address_v_repeat = true;
        const auto c = opi::SamplerBiasClassifier::Classify(lut_nearest);
        Expect(c.vetoed && !c.eligible_3d, "nearest LUT must be vetoed");
    }
    {
        opi::SamplerDescriptor font_no_mips;
        font_no_mips.min_lod = 0.0f;
        font_no_mips.max_lod = 0.0f;
        font_no_mips.anisotropy_enable = true;
        font_no_mips.max_anisotropy = 16.0f;
        const auto c = opi::SamplerBiasClassifier::Classify(font_no_mips);
        Expect(c.vetoed && !c.eligible_3d, "no-mip font atlas must be vetoed");
    }

    // 2. Ambiguous UI / Panorama / swapchain pass must NOT be eligible.
    {
        opi::SamplerDescriptor ui_clamp;
        ui_clamp.address_u_repeat = false;
        ui_clamp.address_v_repeat = false;
        ui_clamp.anisotropy_enable = false;
        ui_clamp.max_lod = 10.0f;
        ui_clamp.writes_final_swapchain = true;
        const auto c = opi::SamplerBiasClassifier::Classify(ui_clamp);
        Expect(!c.eligible_3d && c.score_3d < 0, "UI swapchain sampler must not be eligible");
    }
    {
        opi::SamplerDescriptor decal_ambiguous;
        decal_ambiguous.anisotropy_enable = true;
        decal_ambiguous.max_anisotropy = 4.0f;
        decal_ambiguous.address_u_repeat = false;
        decal_ambiguous.address_v_repeat = false;
        decal_ambiguous.max_lod = 8.0f;
        const auto c = opi::SamplerBiasClassifier::Classify(decal_ambiguous);
        Expect(!c.eligible_3d && c.score_3d == 3, "aniso-only CLAMP without depth/BC should stay ambiguous (3 < 4)");
    }

    // 3. Eligible 3D world PBR sampler (aniso + repeat => +5 >= 4).
    {
        opi::SamplerDescriptor pbr;
        pbr.anisotropy_enable = true;
        pbr.max_anisotropy = 16.0f;
        pbr.address_u_repeat = true;
        pbr.address_v_repeat = true;
        pbr.max_lod = 12.0f;
        const auto c = opi::SamplerBiasClassifier::Classify(pbr);
        Expect(!c.vetoed && c.eligible_3d && c.score_3d == 5, "3D PBR sampler must be eligible");
    }

    // 4. FSR negative bias coexistence + Sinner's Sacrifice ceiling clamping.
    ExpectNear(opi::SamplerBiasClassifier::ComputeEffectiveMipLodBias(0.0f, 1.0f, 15.0f, 0, 0), 1.0f, "basic +1.0");
    ExpectNear(opi::SamplerBiasClassifier::ComputeEffectiveMipLodBias(-1.0f, 1.5f, 15.0f, 0, 0), 0.5f, "FSR -1.0 + 1.5 = +0.5");
    ExpectNear(opi::SamplerBiasClassifier::ComputeEffectiveMipLodBias(-5.0f, 0.0f, 15.0f, 0, 0), -4.0f, "lower clamp -4.0");
    ExpectNear(opi::SamplerBiasClassifier::ComputeEffectiveMipLodBias(2.0f, 1.5f, 15.0f, 0, 0), 2.5f, "upper clamp +2.5");
    ExpectNear(opi::SamplerBiasClassifier::ComputeEffectiveMipLodBias(0.0f, 1.5f, 0.75f, 0, 0), 0.75f, "hw limit clamp");
    // K_vpk=2 + runtime_bias=2 => remaining budget 0 => gov bias capped to 0!
    ExpectNear(opi::SamplerBiasClassifier::ComputeEffectiveMipLodBias(0.0f, 1.5f, 15.0f, 2, 2), 0.0f, "Sinner K=2+bias=2 caps gov=0");
    // K_vpk=2 + runtime_bias=1 => remaining budget 1 => gov bias 1.5 capped to 1.0!
    ExpectNear(opi::SamplerBiasClassifier::ComputeEffectiveMipLodBias(0.0f, 1.5f, 15.0f, 2, 1), 1.0f, "Sinner K=2+bias=1 caps gov=1");

    std::cout << "sampler_bias_classifier_test: PASS\n";
    return 0;
}

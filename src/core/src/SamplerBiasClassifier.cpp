#include "opi/SamplerBiasClassifier.hpp"

#include <algorithm>
#include <cmath>

namespace opi {

SamplerClassification SamplerBiasClassifier::Classify(const SamplerDescriptor& desc) {
    SamplerClassification res;

    // Hard vetoes (NEVER_BIAS) per 05-render-and-engine-hooks.md §4.2
    if (desc.compare_enable) {
        res.vetoed = true;
        res.reason = "NEVER_BIAS_SHADOW_COMPARE";
        return res;
    }
    if (desc.unnormalized_coordinates) {
        res.vetoed = true;
        res.reason = "NEVER_BIAS_UNNORMALIZED_COORDS";
        return res;
    }
    if (desc.min_filter_nearest && desc.mag_filter_nearest) {
        res.vetoed = true;
        res.reason = "NEVER_BIAS_NEAREST_DATA_OR_LUT";
        return res;
    }
    if (desc.max_lod <= desc.min_lod + 0.01f) {
        res.vetoed = true;
        res.reason = "NEVER_BIAS_NO_MIPMAPS";
        return res;
    }

    int score = 0;
    if (desc.anisotropy_enable && desc.max_anisotropy >= 2.0f) {
        score += 3;
    }
    if (desc.address_u_repeat && desc.address_v_repeat) {
        score += 2;
    }
    if (desc.has_depth_attachment) {
        score += 3;
    }
    if (desc.writes_final_swapchain && !desc.has_depth_attachment) {
        score -= 5;
    }
    if (desc.is_bc_compressed) {
        score += 2;
    }

    res.score_3d = score;
    res.eligible_3d = (score >= 4);
    res.reason = res.eligible_3d ? "ELIGIBLE_3D_WORLD" : "INSUFFICIENT_3D_SCORE";
    return res;
}

float SamplerBiasClassifier::ComputeEffectiveMipLodBias(
    float orig_bias,
    float governor_bias,
    float max_sampler_lod_bias,
    int vpk_mip_strip_k,
    int runtime_mip_bias) {
    constexpr int kSinnerSacrificeMaxTotal = 4;
    const float hw_limit = std::max(0.0f, max_sampler_lod_bias);

    const int used_mip_shift = std::max(0, vpk_mip_strip_k) + std::max(0, runtime_mip_bias);
    const int remaining_integer_budget = std::max(0, kSinnerSacrificeMaxTotal - used_mip_shift);

    // Ensure floor(max(0, gov_added)) <= remaining_integer_budget while also staying <= 1.50f max Governor bias.
    const float gov_max_allowed = std::min(1.50f, static_cast<float>(remaining_integer_budget));
    const float gov_added = std::clamp(governor_bias, 0.0f, gov_max_allowed);

    const float combined = orig_bias + gov_added;
    const float upper_bound = std::min(2.5f, hw_limit);
    const float lower_bound = std::max(-4.0f, -hw_limit);
    return std::clamp(combined, lower_bound, upper_bound);
}

} // namespace opi

#pragma once

#include <string>

namespace opi {

struct SamplerDescriptor {
    bool compare_enable = false;
    bool unnormalized_coordinates = false;
    bool min_filter_nearest = false;
    bool mag_filter_nearest = false;
    bool mipmap_mode_linear = true;
    bool anisotropy_enable = false;
    float max_anisotropy = 1.0f;
    bool address_u_repeat = false;
    bool address_v_repeat = false;
    float min_lod = 0.0f;
    float max_lod = 1000.0f;
    float orig_mip_lod_bias = 0.0f;

    // Optional bind-time context hints (safe defaults when unknown at vkCreateSampler)
    bool has_depth_attachment = false;
    bool writes_final_swapchain = false;
    bool is_bc_compressed = false;
};

struct SamplerClassification {
    bool eligible_3d = false;
    bool vetoed = false;
    int score_3d = 0;
    std::string reason;
};

class SamplerBiasClassifier {
public:
    static SamplerClassification Classify(const SamplerDescriptor& desc);

    // Computes safe combined MipLODBias honoring:
    //  1) Sinner's Sacrifice ceiling: vpk_mip_strip_k + runtime_mip_bias + floor(max(0, gov_added)) <= 4
    //  2) FSR/DLSS negative-bias coexistence clamp: [-4.0f, min(2.5f, max_sampler_lod_bias)]
    //  3) Hardware VkPhysicalDeviceLimits::maxSamplerLodBias bound.
    static float ComputeEffectiveMipLodBias(
        float orig_bias,
        float governor_bias,
        float max_sampler_lod_bias,
        int vpk_mip_strip_k = 0,
        int runtime_mip_bias = 0);
};

} // namespace opi

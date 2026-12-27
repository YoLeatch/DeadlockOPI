using System.Text.Json.Serialization;

namespace DeadlockOPI.VpkTool.Models;

public sealed class OptimizerProfile
{
    [JsonPropertyName("schema_version")]
    public int SchemaVersion { get; set; } = 1;

    [JsonPropertyName("profile_id")]
    public string ProfileId { get; set; } = "conservative";

    [JsonPropertyName("mount_mode")]
    public string MountMode { get; set; } = "isolated_opi_addons";

    [JsonPropertyName("kv3_output_encoding")]
    public string Kv3OutputEncoding { get; set; } = "v4_uncompressed";

    [JsonPropertyName("textures")]
    public TexturesConfig Textures { get; set; } = new();

    [JsonPropertyName("models")]
    public ModelsConfig Models { get; set; } = new();

    [JsonPropertyName("particles")]
    public ParticlesConfig Particles { get; set; } = new();

    [JsonPropertyName("panorama")]
    public PanoramaConfig Panorama { get; set; } = new();
}

public sealed class TexturesConfig
{
    [JsonPropertyName("enabled")]
    public bool Enabled { get; set; } = true;

    [JsonPropertyName("world_drop_mips")]
    public int WorldDropMips { get; set; } = 1;

    [JsonPropertyName("world_min_dimension")]
    public int WorldMinDimension { get; set; } = 512;

    [JsonPropertyName("normal_map_drop_mips")]
    public int NormalMapDropMips { get; set; } = 0;

    [JsonPropertyName("normal_map_min_dimension")]
    public int NormalMapMinDimension { get; set; } = 1024;

    [JsonPropertyName("hero_drop_mips")]
    public int HeroDropMips { get; set; } = 0;

    [JsonPropertyName("hero_min_dimension")]
    public int HeroMinDimension { get; set; } = 2048;

    [JsonPropertyName("particle_sheet_min_dimension")]
    public int ParticleSheetMinDimension { get; set; } = 512;

    [JsonPropertyName("exclude_globs")]
    public List<string> ExcludeGlobs { get; set; } = [];
}

public sealed class ModelsConfig
{
    [JsonPropertyName("enabled")]
    public bool Enabled { get; set; } = true;

    [JsonPropertyName("strategy")]
    public string Strategy { get; set; } = "switch_distance_only";

    [JsonPropertyName("distance_multiplier")]
    public float DistanceMultiplier { get; set; } = 0.35f;

    [JsonPropertyName("exclude_globs")]
    public List<string> ExcludeGlobs { get; set; } = [];
}

public sealed class ParticlesConfig
{
    [JsonPropertyName("enabled")]
    public bool Enabled { get; set; } = true;

    [JsonPropertyName("disable_deferred_lights_on_secondary")]
    public bool DisableDeferredLightsOnSecondary { get; set; } = true;

    [JsonPropertyName("disable_deferred_lights_on_ambient")]
    public bool DisableDeferredLightsOnAmbient { get; set; } = true;

    [JsonPropertyName("disable_volumetric_on_non_critical")]
    public bool DisableVolumetricOnNonCritical { get; set; } = true;

    [JsonPropertyName("secondary_max_particles_scale")]
    public float SecondaryMaxParticlesScale { get; set; } = 0.75f;

    [JsonPropertyName("secondary_min_particles_floor")]
    public int SecondaryMinParticlesFloor { get; set; } = 8;

    [JsonPropertyName("ambient_max_particles_scale")]
    public float AmbientMaxParticlesScale { get; set; } = 0.5f;

    [JsonPropertyName("ambient_disable_non_essential_children")]
    public bool AmbientDisableNonEssentialChildren { get; set; } = true;

    [JsonPropertyName("protected_renderers")]
    public List<string> ProtectedRenderers { get; set; } =
    [
        "C_OP_RenderSound",
        "C_OP_RenderStatusEffectCitadel",
        "C_OP_RenderStatusEffect"
    ];

    [JsonPropertyName("critical_vdata_keys")]
    public List<string> CriticalVdataKeys { get; set; } = [];
}

public sealed class PanoramaConfig
{
    [JsonPropertyName("enabled")]
    public bool Enabled { get; set; } = true;

    [JsonPropertyName("strip_source_map_srma")]
    public bool StripSourceMapSrma { get; set; } = false;

    [JsonPropertyName("blur_policy")]
    public string BlurPolicy { get; set; } = "mipmapgaussian";

    [JsonPropertyName("remove_box_shadow_in_keyframes")]
    public bool RemoveBoxShadowInKeyframes { get; set; } = true;

    [JsonPropertyName("remove_box_shadow_non_focus")]
    public bool RemoveBoxShadowNonFocus { get; set; } = false;

    [JsonPropertyName("remove_decorative_opacity_masks")]
    public List<string> RemoveDecorativeOpacityMasks { get; set; } = [];

    [JsonPropertyName("preserve_structural_masks")]
    public List<string> PreserveStructuralMasks { get; set; } = [];

    [JsonPropertyName("zero_transition_duration")]
    public bool ZeroTransitionDuration { get; set; } = false;

    [JsonPropertyName("disable_decorative_infinite_animations")]
    public bool DisableDecorativeInfiniteAnimations { get; set; } = true;

    [JsonPropertyName("preserve_critical_animation_names")]
    public List<string> PreserveCriticalAnimationNames { get; set; } = [];
}

public sealed class EngineFacts
{
    [JsonPropertyName("selectorListBytes")]
    public int SelectorListBytes { get; set; } = 2047;

    [JsonPropertyName("selectorChars")]
    public int SelectorChars { get; set; } = 256;

    [JsonPropertyName("propertyValueBytes")]
    public int PropertyValueBytes { get; set; } = 4095;

    [JsonPropertyName("defineBytes")]
    public int DefineBytes { get; set; } = 1023;

    [JsonPropertyName("forbidOpacityMaskNone")]
    public bool ForbidOpacityMaskNone { get; set; } = true;

    [JsonPropertyName("forbidCombinators")]
    public List<string> ForbidCombinators { get; set; } = ["+", "~"];

    [JsonPropertyName("allowedAtRules")]
    public List<string> AllowedAtRules { get; set; } = ["@define", "@keyframes", "@import"];
}

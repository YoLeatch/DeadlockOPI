using System.Text.Json.Serialization;

namespace DeadlockOPI.VpkTool.Models;

public sealed class OpiBuildManifest
{
    [JsonPropertyName("pipeline_version")]
    public string PipelineVersion { get; set; } = "0.2.0";

    [JsonPropertyName("steam_app_id")]
    public int SteamAppId { get; set; } = 1422450;

    [JsonPropertyName("steam_build_id")]
    public string SteamBuildId { get; set; } = "";

    [JsonPropertyName("gameinfo_pgi_version")]
    public string GameinfoPgiVersion { get; set; } = "";

    [JsonPropertyName("source_vpk_size")]
    public long SourceVpkSize { get; set; }

    [JsonPropertyName("profile_id")]
    public string ProfileId { get; set; } = "";

    [JsonPropertyName("profile_sha256")]
    public string ProfileSha256 { get; set; } = "";

    [JsonPropertyName("effective_vpk_mip_strip_k")]
    public int EffectiveVpkMipStripK { get; set; }

    [JsonPropertyName("stats")]
    public BuildStats Stats { get; set; } = new();

    [JsonPropertyName("entries")]
    public Dictionary<string, IncrementalEntryRecord> Entries { get; set; } = new(StringComparer.OrdinalIgnoreCase);
}

public sealed class BuildStats
{
    [JsonPropertyName("vtex_stripped")]
    public int VtexStripped { get; set; }

    [JsonPropertyName("vtex_vram_saved_bytes_est")]
    public long VtexVramSavedBytesEst { get; set; }

    [JsonPropertyName("vmdl_lod_shifted")]
    public int VmdlLodShifted { get; set; }

    [JsonPropertyName("vpcf_pruned")]
    public int VpcfPruned { get; set; }

    [JsonPropertyName("vcss_patched")]
    public int VcssPatched { get; set; }

    [JsonPropertyName("cache_hits")]
    public int CacheHits { get; set; }

    [JsonPropertyName("cache_misses")]
    public int CacheMisses { get; set; }

    [JsonPropertyName("skipped_fail_closed")]
    public int SkippedFailClosed { get; set; }

    [JsonPropertyName("build_duration_ms")]
    public long BuildDurationMs { get; set; }
}

public sealed class IncrementalEntryRecord
{
    [JsonPropertyName("src_crc32")]
    public uint SrcCrc32 { get; set; }

    [JsonPropertyName("src_len")]
    public long SrcLen { get; set; }

    [JsonPropertyName("action")]
    public string Action { get; set; } = "";

    [JsonPropertyName("out_crc32")]
    public uint OutCrc32 { get; set; }

    [JsonPropertyName("out_len")]
    public long OutLen { get; set; }

    [JsonPropertyName("tier")]
    public string Tier { get; set; } = "";
}

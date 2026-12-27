using System.Text.Json;

namespace DeadlockOPI.VpkTool.Models;

public sealed class ProgressEmitter
{
    private readonly TextWriter _writer;
    private readonly bool _enabled;

    public ProgressEmitter(TextWriter? writer = null, bool enabled = true)
    {
        _writer = writer ?? Console.Out;
        _enabled = enabled;
    }

    public void EmitStage(string stage, string message)
    {
        Emit(new { @event = "stage", stage, message });
    }

    public void EmitEntry(string path, string action, bool cacheHit, string detail = "")
    {
        Emit(new { @event = "entry", path, action, cache_hit = cacheHit, detail });
    }

    public void EmitSummary(OpiBuildManifest manifest)
    {
        Emit(new
        {
            @event = "summary",
            profile_id = manifest.ProfileId,
            effective_vpk_mip_strip_k = manifest.EffectiveVpkMipStripK,
            vtex_stripped = manifest.Stats.VtexStripped,
            vtex_vram_saved_bytes_est = manifest.Stats.VtexVramSavedBytesEst,
            vmdl_lod_shifted = manifest.Stats.VmdlLodShifted,
            vpcf_pruned = manifest.Stats.VpcfPruned,
            vcss_patched = manifest.Stats.VcssPatched,
            cache_hits = manifest.Stats.CacheHits,
            cache_misses = manifest.Stats.CacheMisses,
            skipped_fail_closed = manifest.Stats.SkippedFailClosed,
            build_duration_ms = manifest.Stats.BuildDurationMs
        });
    }

    public void EmitError(string message)
    {
        Emit(new { @event = "error", message });
    }

    private void Emit(object payload)
    {
        if (!_enabled) return;
        _writer.WriteLine(JsonSerializer.Serialize(payload));
        _writer.Flush();
    }
}

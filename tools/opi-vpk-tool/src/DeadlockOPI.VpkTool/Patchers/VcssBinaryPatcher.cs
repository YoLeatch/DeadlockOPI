using System.Text;
using DeadlockOPI.VpkTool.Binary;
using DeadlockOPI.VpkTool.Models;
using ValveResourceFormat;
using ValveResourceFormat.ResourceTypes;

namespace DeadlockOPI.VpkTool.Patchers;

public sealed record VcssPatchResult(
    bool Modified,
    byte[] Bytes,
    string Action,
    List<string> AppliedTransforms,
    string Reason);

/// <summary>
/// Standalone .vcss_c binary patcher using VRF Panorama(byte[], Images) + Panorama.Serialize()
/// and Source2ContainerRebuilder (no resourcecompiler.exe / CSDK 3 GB required).
/// </summary>
public static class VcssBinaryPatcher
{
    public static VcssPatchResult Patch(
        string virtualPath,
        byte[] rawBytes,
        PanoramaConfig config,
        EngineFacts facts)
    {
        if (!config.Enabled)
        {
            return Skip(rawBytes, "panorama_disabled");
        }

        Panorama pano;
        try
        {
            using var res = new Resource();
            using var ms = new MemoryStream(rawBytes, writable: false);
            res.Read(ms);
            if (res.DataBlock is not Panorama p)
            {
                return Skip(rawBytes, "not_panorama_resource");
            }
            pano = p;
        }
        catch (Exception ex)
        {
            return Skip(rawBytes, $"vrf_parse_error:{ex.GetType().Name}");
        }

        string css = Encoding.UTF8.GetString(pano.Data);
        var patched = SemanticCssPatcher.Patch(css, config);
        if (!patched.Modified)
        {
            return Skip(rawBytes, "no_css_changes");
        }

        var validation = EngineLimitsValidator.Validate(patched.Css, facts);
        if (!validation.IsValid)
        {
            return Skip(rawBytes, $"engine_limit_rejected:{validation.Errors[0]}");
        }

        byte[] newUtf8 = Encoding.UTF8.GetBytes(patched.Css);
        var rebuiltPano = new Panorama(newUtf8, pano.Images)
        {
            Resource = pano.Resource
        };
        byte[] newDataBlock;
        using (var dataMs = new MemoryStream())
        {
            rebuiltPano.Serialize(dataMs);
            newDataBlock = dataMs.ToArray();
        }

        var container = Source2ContainerRebuilder.Parse(rawBytes);
        IReadOnlySet<string>? drop = config.StripSourceMapSrma
            ? new HashSet<string>(StringComparer.Ordinal) { "SrMa" }
            : null;
        byte[] rebuilt = Source2ContainerRebuilder.Rebuild(
            container,
            replacements: new Dictionary<string, byte[]>(StringComparer.Ordinal) { ["DATA"] = newDataBlock },
            dropBlocks: drop);

        // Fail-closed re-parse verification.
        try
        {
            using var verifyRes = new Resource();
            using var verifyMs = new MemoryStream(rebuilt, writable: false);
            verifyRes.Read(verifyMs);
            if (verifyRes.DataBlock is not Panorama verifyPano)
            {
                return Skip(rawBytes, "post_rebuild_not_panorama");
            }
            string checkCss = Encoding.UTF8.GetString(verifyPano.Data);
            if (checkCss != patched.Css)
            {
                return Skip(rawBytes, "post_rebuild_css_mismatch");
            }
        }
        catch (Exception ex)
        {
            return Skip(rawBytes, $"post_rebuild_vrf_error:{ex.GetType().Name}");
        }

        return new VcssPatchResult(true, rebuilt, "patch_vcss", patched.AppliedTransforms, "ok");
    }

    private static VcssPatchResult Skip(byte[] raw, string reason) =>
        new(false, raw, "skip", [], reason);
}

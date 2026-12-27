using DeadlockOPI.VpkTool.Binary;
using DeadlockOPI.VpkTool.Models;
using ValveKeyValue;
using ValveResourceFormat;
using ValveResourceFormat.ResourceTypes;

namespace DeadlockOPI.VpkTool.Patchers;

public sealed record VmdlShiftResult(
    bool Modified,
    byte[] Bytes,
    string Action,
    int LodCount,
    string Reason);

/// <summary>
/// Shifts m_lodGroupSwitchDistances in .vmdl_c DATA KV3 block while keeping MVTX/MIDX/MDAT/CTRL/RERL/RED2/PHYS/ANIM
/// byte-for-byte intact. NEVER zeroes m_refLODGroupMasks (mask == 0 means always visible in all LODs!).
/// </summary>
public static class VmdlLodShifter
{
    private static readonly string[] AlwaysExcludedGlobs =
    [
        "models/heroes/**",
        "models/npc/**",
        "models/props_gameplay/**",
        "models/objectives/**"
    ];

    public static VmdlShiftResult Shift(
        string virtualPath,
        byte[] rawBytes,
        ModelsConfig config,
        string kv3Encoding = "v4_uncompressed")
    {
        if (!config.Enabled)
        {
            return Skip(rawBytes, "models_disabled");
        }

        string norm = PathGlobMatcher.Normalize(virtualPath);
        if (PathGlobMatcher.MatchesAny(norm, AlwaysExcludedGlobs) ||
            PathGlobMatcher.MatchesAny(norm, config.ExcludeGlobs))
        {
            return Skip(rawBytes, "excluded_model_path");
        }

        if (config.DistanceMultiplier <= 0.0f || config.DistanceMultiplier >= 1.0f)
        {
            return Skip(rawBytes, "invalid_distance_multiplier");
        }

        var container = Source2ContainerRebuilder.Parse(rawBytes);
        if (!Source2ContainerRebuilder.TryGetBlock(container, "DATA", out var rawDataBlock) || rawDataBlock == null)
        {
            return Skip(rawBytes, "missing_data_block");
        }

        // Parse original DATA BinaryKV3 header directly so Format GUID & Flags are preserved verbatim.
        BinaryKV3 dataKv3;
        byte[] newDataBytes;
        int lodCount = 0;
        try
        {
            using var res = new Resource();
            using var ms = new MemoryStream(rawBytes, writable: false);
            res.Read(ms);
            if (res.DataBlock is not Model model)
            {
                return Skip(rawBytes, "not_model_resource");
            }
            if (model.KeyValues == null)
            {
                return Skip(rawBytes, "missing_model_kv3");
            }

            dataKv3 = new BinaryKV3(BlockType.DATA)
            {
                Resource = res,
                Size = (uint)rawDataBlock.Bytes.Length
            };
            using var dms = new MemoryStream(rawDataBlock.Bytes, writable: false);
            using var br = new BinaryReader(dms);
            dataKv3.Read(br);
            if ((int)dataKv3.SerializationCompressionMethod == 4)
            {
                return Skip(rawBytes, "unsupported_kv3_z3");
            }

            var root = dataKv3.Data.Root;
            if (root.ValueType != KVValueType.Collection || !root.ContainsKey("m_lodGroupSwitchDistances"))
            {
                return Skip(rawBytes, "no_lod_switch_distances");
            }

            var arr = root["m_lodGroupSwitchDistances"];
            if (arr.ValueType != KVValueType.Array)
            {
                return Skip(rawBytes, "lod_switch_not_array");
            }

            var dists = arr.Values.ToList();
            if (dists.Count < 2)
            {
                return Skip(rawBytes, "insufficient_lods");
            }

            // Build new strictly monotonically increasing switch distances (ModelLodInfo.cs: lower = switches earlier).
            var newDists = new List<KVObject>(dists.Count);
            double prev = -1.0;
            for (int i = 0; i < dists.Count; i++)
            {
                double cur = dists[i].ToDouble();
                double scaled = i == 0 ? 0.0 : cur * config.DistanceMultiplier;
                if (scaled <= prev)
                {
                    scaled = prev + 0.001;
                }
                newDists.Add(new KVObject((float)scaled));
                prev = scaled;
            }

            root["m_lodGroupSwitchDistances"] = KVObject.Array(newDists);

            // Preserve original encoding or emit v4 uncompressed (proven in-game by vpkmerge).
            if (kv3Encoding.Equals("v4_uncompressed", StringComparison.OrdinalIgnoreCase))
            {
                dataKv3.SerializationVersion = 4;
                dataKv3.SerializationCompressionMethod = KV3BinaryCompressionMethod.Uncompressed;
            }

            using var outMs = new MemoryStream();
            dataKv3.Serialize(outMs);
            newDataBytes = outMs.ToArray();
            lodCount = dists.Count;
        }
        catch (Exception ex)
        {
            return Skip(rawBytes, $"vrf_or_kv3_error:{ex.GetType().Name}");
        }

        byte[] rebuilt = Source2ContainerRebuilder.Rebuild(
            container,
            replacements: new Dictionary<string, byte[]>(StringComparer.Ordinal) { ["DATA"] = newDataBytes });

        try
        {
            using var verifyRes = new Resource();
            using var verifyMs = new MemoryStream(rebuilt, writable: false);
            verifyRes.Read(verifyMs);
            if (verifyRes.DataBlock is not Model)
            {
                return Skip(rawBytes, "post_rebuild_not_model");
            }
        }
        catch (Exception ex)
        {
            return Skip(rawBytes, $"post_rebuild_vrf_error:{ex.GetType().Name}");
        }

        return new VmdlShiftResult(true, rebuilt, "lod_switch_shift", lodCount, "ok");
    }

    private static VmdlShiftResult Skip(byte[] raw, string reason) =>
        new(false, raw, "skip", 0, reason);
}

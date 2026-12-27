using System.Buffers.Binary;
using DeadlockOPI.VpkTool.Binary;
using DeadlockOPI.VpkTool.Classifiers;
using DeadlockOPI.VpkTool.Models;
using ValveKeyValue;
using ValveResourceFormat;
using ValveResourceFormat.ResourceTypes;

namespace DeadlockOPI.VpkTool.Patchers;

public sealed record VpcfPruneResult(
    bool Modified,
    byte[] Bytes,
    string Action,
    ParticleTier Tier,
    int DisabledOperators,
    int DisabledChildren,
    int BehaviorVersion,
    string Reason);

/// <summary>
/// Semantic .vpcf_c pruner using VRF BinaryKV3.Serialize() and Source2ContainerRebuilder.
/// Keeps RED2/RERL verbatim, protects CRITICAL/PROTECTED particles, never disables audio or status effects,
/// and honors m_nBehaviorVersion >= 5 before setting m_bDisableChild.
/// </summary>
public static class VpcfSemanticPruner
{
    private static readonly HashSet<string> LightAndVolumetricRenderers = new(StringComparer.OrdinalIgnoreCase)
    {
        "C_OP_RenderDeferredLight",
        "C_OP_RenderOmni2Light",
        "C_OP_RenderStandardLight",
        "C_OP_RenderVolumetricEmitter",
        "C_OP_RenderPostProcessing",
        "C_OP_RenderTreeShake",
        "C_OP_RenderFlattenGrass"
    };

    public static VpcfPruneResult Prune(
        string virtualPath,
        byte[] rawBytes,
        ParticleTier tier,
        ParticlesConfig config,
        string kv3Encoding = "v4_uncompressed")
    {
        if (!config.Enabled)
        {
            return Skip(rawBytes, tier, "particles_disabled");
        }
        if (tier is ParticleTier.Critical or ParticleTier.Protected)
        {
            return Skip(rawBytes, tier, $"tier_{tier.ToString().ToLowerInvariant()}_protected");
        }

        var container = Source2ContainerRebuilder.Parse(rawBytes);
        if (!Source2ContainerRebuilder.TryGetBlock(container, "DATA", out var rawDataBlock) || rawDataBlock == null)
        {
            return Skip(rawBytes, tier, "missing_data_block");
        }
        if (rawDataBlock.Bytes.Length < 4 ||
            !BinaryKV3.IsBinaryKV3(BinaryPrimitives.ReadUInt32LittleEndian(rawDataBlock.Bytes)))
        {
            return Skip(rawBytes, tier, "data_not_binary_kv3");
        }

        int behaviorVersion = 0;
        int disabledOps = 0;
        int disabledChildren = 0;
        byte[] newDataBytes;

        try
        {
            using var res = new Resource();
            using var ms = new MemoryStream(rawBytes, writable: false);
            res.Read(ms);
            if (res.DataBlock is not (ParticleSystem or KeyValuesOrNTRO or BinaryKV3))
            {
                return Skip(rawBytes, tier, "data_not_binary_kv3");
            }

            var kv3 = new BinaryKV3(BlockType.DATA)
            {
                Resource = res,
                Size = (uint)rawDataBlock.Bytes.Length
            };
            using var dms = new MemoryStream(rawDataBlock.Bytes, writable: false);
            using var br = new BinaryReader(dms);
            kv3.Read(br);

            // Safety guard: skip Z3 compression method (4) if ever encountered.
            if ((int)kv3.SerializationCompressionMethod == 4)
            {
                return Skip(rawBytes, tier, "unsupported_kv3_z3");
            }

            var root = kv3.Data.Root;
            if (root.ValueType != KVValueType.Collection)
            {
                return Skip(rawBytes, tier, "root_not_collection");
            }

            behaviorVersion = GetInt(root, "m_nBehaviorVersion", 0);
            bool changed = false;

            var protectedRenderers = new HashSet<string>(config.ProtectedRenderers, StringComparer.OrdinalIgnoreCase);

            // Scale m_nMaxParticles safely.
            if (root.ContainsKey("m_nMaxParticles"))
            {
                int curMax = GetInt(root, "m_nMaxParticles", 1000);
                float scale = tier == ParticleTier.Ambient ? config.AmbientMaxParticlesScale : config.SecondaryMaxParticlesScale;
                int floorVal = tier == ParticleTier.Ambient ? 4 : Math.Max(4, config.SecondaryMinParticlesFloor);
                int nextMax = Math.Max(floorVal, (int)MathF.Round(curMax * scale));
                if (nextMax < curMax)
                {
                    root["m_nMaxParticles"] = nextMax;
                    changed = true;
                }
            }

            // Disable expensive lights/volumetrics inside m_Renderers without deleting array slots.
            bool disableLights = tier == ParticleTier.Ambient
                ? config.DisableDeferredLightsOnAmbient
                : config.DisableDeferredLightsOnSecondary;

            if (TryGetArray(root, "m_Renderers", out var renderers))
            {
                foreach (var elem in renderers)
                {
                    if (elem.ValueType != KVValueType.Collection) continue;
                    string className = GetString(elem, "_class");
                    if (protectedRenderers.Contains(className)) continue;

                    bool isVolumetric = className.Equals("C_OP_RenderVolumetricEmitter", StringComparison.OrdinalIgnoreCase);
                    bool shouldDisable = (disableLights && LightAndVolumetricRenderers.Contains(className)) ||
                                         (config.DisableVolumetricOnNonCritical && isVolumetric);

                    if (shouldDisable && !GetBool(elem, "m_bDisableOperator"))
                    {
                        elem["m_bDisableOperator"] = true;
                        disabledOps++;
                        changed = true;
                    }
                }
            }

            // Disable non-essential children strictly when m_nBehaviorVersion >= 5 (ParticleSystem.cs#L130-L141).
            if (tier == ParticleTier.Ambient &&
                config.AmbientDisableNonEssentialChildren &&
                behaviorVersion >= 5 &&
                TryGetArray(root, "m_Children", out var children))
            {
                foreach (var child in children)
                {
                    if (child.ValueType != KVValueType.Collection) continue;
                    if (!GetBool(child, "m_bDisableChild"))
                    {
                        child["m_bDisableChild"] = true;
                        disabledChildren++;
                        changed = true;
                    }
                }
            }

            if (!changed)
            {
                return Skip(rawBytes, tier, "no_applicable_pruning");
            }

            if (kv3Encoding.Equals("v4_uncompressed", StringComparison.OrdinalIgnoreCase))
            {
                kv3.SerializationVersion = 4;
                kv3.SerializationCompressionMethod = KV3BinaryCompressionMethod.Uncompressed;
            }

            using var outMs = new MemoryStream();
            kv3.Serialize(outMs);
            newDataBytes = outMs.ToArray();
        }
        catch (Exception ex)
        {
            return Skip(rawBytes, tier, $"vrf_parse_error:{ex.GetType().Name}");
        }

        byte[] rebuilt = Source2ContainerRebuilder.Rebuild(
            container,
            replacements: new Dictionary<string, byte[]>(StringComparer.Ordinal) { ["DATA"] = newDataBytes });

        // Fail-closed re-parse verification.
        try
        {
            using var verifyRes = new Resource();
            using var verifyMs = new MemoryStream(rebuilt, writable: false);
            verifyRes.Read(verifyMs);
            if (verifyRes.DataBlock is not (ParticleSystem or KeyValuesOrNTRO or BinaryKV3))
            {
                return Skip(rawBytes, tier, "post_rebuild_invalid_kv3");
            }
        }
        catch (Exception ex)
        {
            return Skip(rawBytes, tier, $"post_rebuild_vrf_error:{ex.GetType().Name}");
        }

        return new VpcfPruneResult(
            Modified: true,
            Bytes: rebuilt,
            Action: $"prune_{tier.ToString().ToLowerInvariant()}",
            Tier: tier,
            DisabledOperators: disabledOps,
            DisabledChildren: disabledChildren,
            BehaviorVersion: behaviorVersion,
            Reason: "ok");
    }

    public static IEnumerable<string> ExtractChildRefs(byte[] rawBytes)
    {
        var refs = new List<string>();
        try
        {
            using var res = new Resource();
            using var ms = new MemoryStream(rawBytes, writable: false);
            res.Read(ms);
            KVObject? root = res.DataBlock switch
            {
                KeyValuesOrNTRO kvn => kvn.Data,
                BinaryKV3 b => b.Data.Root,
                _ => null
            };
            if (root == null || root.ValueType != KVValueType.Collection)
            {
                return refs;
            }
            if (TryGetArray(root, "m_Children", out var children))
            {
                foreach (var child in children)
                {
                    if (child.ValueType != KVValueType.Collection) continue;
                    string r = GetString(child, "m_ChildRef");
                    if (!string.IsNullOrEmpty(r)) refs.Add(r);
                }
            }
            string fallback = GetString(root, "m_hFallback");
            if (!string.IsNullOrEmpty(fallback)) refs.Add(fallback);
        }
        catch
        {
            // Ignore unreadable particles; fail-closed classifier keeps unknown assets PROTECTED.
        }
        return refs;
    }

    private static VpcfPruneResult Skip(byte[] raw, ParticleTier tier, string reason) =>
        new(false, raw, "skip", tier, 0, 0, 0, reason);

    private static bool TryGetArray(KVObject obj, string key, out List<KVObject> items)
    {
        items = [];
        if (!obj.ContainsKey(key)) return false;
        var val = obj[key];
        if (val.ValueType != KVValueType.Array) return false;
        items = val.Values.ToList();
        return true;
    }

    private static string GetString(KVObject obj, string key) =>
        obj.ContainsKey(key) && obj[key].ValueType == KVValueType.String ? (string)obj[key] : string.Empty;

    private static int GetInt(KVObject obj, string key, int fallback)
    {
        if (!obj.ContainsKey(key)) return fallback;
        var v = obj[key];
        return v.ValueType is KVValueType.Int32 or KVValueType.Int64 or KVValueType.UInt32 or KVValueType.UInt64
            ? (int)v
            : fallback;
    }

    private static bool GetBool(KVObject obj, string key) =>
        obj.ContainsKey(key) && obj[key].ValueType == KVValueType.Boolean && (bool)obj[key];
}

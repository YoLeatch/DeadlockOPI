using System.Security.Cryptography;
using DeadlockOPI.VpkTool.Binary;
using DeadlockOPI.VpkTool.Classifiers;
using DeadlockOPI.VpkTool.Models;
using DeadlockOPI.VpkTool.Patchers;
using ValveKeyValue;
using ValveKeyValue.KeyValues3;
using ValveResourceFormat;
using ValveResourceFormat.ResourceTypes;
using Xunit;
using Xunit.Abstractions;

namespace DeadlockOPI.VpkTool.Tests;

public sealed class VpcfSemanticPrunerTests(ITestOutputHelper output)
{
    private static byte[] LoadFixture(string name) =>
        File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, "Fixtures", name));

    [Fact]
    public void Classifier_IndexesVdataSampleAndFailsClosedOnUnknown()
    {
        string vdata = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "Fixtures", "deadlock_vdata_sample.vdata"));
        var classifier = new VdataSemanticClassifier(
        [
            "m_ActiveParryParticle",
            "m_SuccessfulParryParticle",
            "m_PreviewPathParticle",
            "m_strParticleStatusEffect"
        ]);
        classifier.IndexVdataText(vdata);
        output.WriteLine($"Indexed {classifier.KnownCount} particle references from deadlock_vdata_sample.vdata");
        Assert.True(classifier.KnownCount >= 5);

        // Critical gameplay particles must never be classified as Secondary/Ambient.
        Assert.Equal(ParticleTier.Critical, classifier.Classify("particles/generic/parry_active.vpcf_c"));
        Assert.Equal(ParticleTier.Critical, classifier.Classify("particles/abilities/demo_preview_path.vpcf_c"));
        Assert.Equal(ParticleTier.Critical, classifier.Classify("particles/abilities/demo_status_effect.vpcf_c"));
        Assert.Equal(ParticleTier.Secondary, classifier.Classify("particles/abilities/demo_secondary_smoke.vpcf_c"));
        Assert.Equal(ParticleTier.Ambient, classifier.Classify("particles/ambient/hero_ambient_embers.vpcf_c"));

        // Unknown gameplay particle must fail closed to Protected.
        Assert.Equal(ParticleTier.Protected, classifier.Classify("particles/mystery/new_hero_mechanic.vpcf_c"));

        // Ambient path falls into Ambient.
        Assert.Equal(ParticleTier.Ambient, classifier.Classify("particles/ambient/city_dust.vpcf_c"));
    }

    [Fact]
    public void Prune_FlameDashLight_DisablesLightRendererAndPreservesRed2()
    {
        byte[] raw = LoadFixture("flame_dash_light.vpcf_c");
        var origContainer = Source2ContainerRebuilder.Parse(raw);
        var origNonDataHashes = origContainer.Blocks
            .Where(b => b.TypeFourCc != "DATA")
            .ToDictionary(b => b.TypeFourCc, b => Convert.ToHexString(SHA256.HashData(b.Bytes)));

        var cfg = new ParticlesConfig
        {
            Enabled = true,
            DisableDeferredLightsOnSecondary = true,
            DisableDeferredLightsOnAmbient = true,
            DisableVolumetricOnNonCritical = true,
            SecondaryMaxParticlesScale = 0.75f,
            SecondaryMinParticlesFloor = 8,
            AmbientMaxParticlesScale = 0.5f,
            AmbientDisableNonEssentialChildren = true
        };

        // Must never modify Critical or Protected tiers.
        var protRes = VpcfSemanticPruner.Prune("particles/heroes/flame_dash_light.vpcf_c", raw, ParticleTier.Protected, cfg);
        Assert.False(protRes.Modified);
        Assert.Equal(raw, protRes.Bytes);

        var critRes = VpcfSemanticPruner.Prune("particles/heroes/flame_dash_light.vpcf_c", raw, ParticleTier.Critical, cfg);
        Assert.False(critRes.Modified);
        Assert.Equal(raw, critRes.Bytes);

        var secRes = VpcfSemanticPruner.Prune("particles/ambient/flame_dash_light.vpcf_c", raw, ParticleTier.Secondary, cfg);
        Assert.True(secRes.Modified, $"Expected modified=true, got reason={secRes.Reason}");
        Assert.True(secRes.DisabledOperators >= 1, $"Expected >=1 disabled light renderer, got {secRes.DisabledOperators}");
        output.WriteLine($"flame_dash_light.vpcf_c: disabledOps={secRes.DisabledOperators}, disabledChildren={secRes.DisabledChildren}, behaviorVer={secRes.BehaviorVersion}");

        var newContainer = Source2ContainerRebuilder.Parse(secRes.Bytes);
        foreach (var (fourCc, hash) in origNonDataHashes)
        {
            Assert.True(Source2ContainerRebuilder.TryGetBlock(newContainer, fourCc, out var nb) && nb != null);
            Assert.Equal(hash, Convert.ToHexString(SHA256.HashData(nb.Bytes)));
            output.WriteLine($"Block {fourCc}: SHA-256 preserved ({hash[..12]}...)");
        }

        // Re-parse and verify m_bDisableOperator=true on light renderer.
        using var verifyRes = new Resource();
        verifyRes.Read(new MemoryStream(secRes.Bytes, writable: false));
        var kvn = Assert.IsAssignableFrom<KeyValuesOrNTRO>(verifyRes.DataBlock);
        var renderers = kvn.Data["m_Renderers"].Values.ToList();
        Assert.Contains(renderers, r =>
            r.ContainsKey("m_bDisableOperator") && (bool)r["m_bDisableOperator"]);
    }

    [Fact]
    public void Prune_ProtectsSoundAndStatusEffect_AndSkipsDisableChildWhenBehaviorVersionLt5()
    {
        byte[] template = LoadFixture("flame_dash_light.vpcf_c");
        var container = Source2ContainerRebuilder.Parse(template);

        var root = KVObject.Collection();
        root.Add("m_nBehaviorVersion", 4);
        root.Add("m_nMaxParticles", 10);
        root.Add("m_Renderers", KVObject.Array(
        [
            BuildRenderer("C_OP_RenderSound"),
            BuildRenderer("C_OP_RenderStatusEffectCitadel"),
            BuildRenderer("C_OP_RenderDeferredLight")
        ]));
        var child = KVObject.Collection();
        child.Add("m_ChildRef", "particles/test/sub.vpcf");
        root.Add("m_Children", KVObject.Array([child]));

        using var templateRes = new Resource();
        templateRes.Read(new MemoryStream(template, writable: false));
        var kv3 = new BinaryKV3(root, new KV3ID("vpcf", Guid.NewGuid()), BlockType.DATA)
        {
            Resource = templateRes,
            SerializationVersion = 4,
            SerializationCompressionMethod = KV3BinaryCompressionMethod.Uncompressed
        };
        using var ms = new MemoryStream();
        kv3.Serialize(ms);
        byte[] synthetic = Source2ContainerRebuilder.Rebuild(container,
            new Dictionary<string, byte[]>(StringComparer.Ordinal) { ["DATA"] = ms.ToArray() });

        var cfg = new ParticlesConfig { Enabled = true, AmbientDisableNonEssentialChildren = true };
        var res = VpcfSemanticPruner.Prune("particles/ambient/test_v4.vpcf_c", synthetic, ParticleTier.Ambient, cfg);
        Assert.True(res.Modified, $"Expected modified=true, got {res.Reason}");
        Assert.Equal(1, res.DisabledOperators);
        Assert.Equal(0, res.DisabledChildren); // m_nBehaviorVersion=4 < 5 MUST NOT set m_bDisableChild!

        using var check = new Resource();
        check.Read(new MemoryStream(res.Bytes, writable: false));
        var checkRoot = Assert.IsAssignableFrom<KeyValuesOrNTRO>(check.DataBlock).Data;
        var checkRenderers = checkRoot["m_Renderers"].Values.ToList();
        Assert.False(checkRenderers[0].ContainsKey("m_bDisableOperator"));
        Assert.False(checkRenderers[1].ContainsKey("m_bDisableOperator"));
        Assert.True((bool)checkRenderers[2]["m_bDisableOperator"]);
        Assert.False(checkRoot["m_Children"].Values.First().ContainsKey("m_bDisableChild"));
    }

    private static KVObject BuildRenderer(string cls)
    {
        var o = KVObject.Collection();
        o.Add("_class", cls);
        return o;
    }
}

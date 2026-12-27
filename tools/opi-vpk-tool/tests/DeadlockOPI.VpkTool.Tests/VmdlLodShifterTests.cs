using System.Security.Cryptography;
using DeadlockOPI.VpkTool.Binary;
using DeadlockOPI.VpkTool.Models;
using DeadlockOPI.VpkTool.Patchers;
using ValveKeyValue;
using ValveResourceFormat;
using ValveResourceFormat.ResourceTypes;
using Xunit;
using Xunit.Abstractions;

namespace DeadlockOPI.VpkTool.Tests;

public sealed class VmdlLodShifterTests(ITestOutputHelper output)
{
    private static byte[] LoadFixture(string name) =>
        File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, "Fixtures", name));

    [Fact]
    public void Shift_LodTestModel_ScalesDistancesMonotonicallyAndPreservesRawBlocks()
    {
        byte[] raw = LoadFixture("lod_test.vmdl_c");
        var origContainer = Source2ContainerRebuilder.Parse(raw);
        var origNonData = origContainer.Blocks
            .Where(b => b.TypeFourCc != "DATA")
            .Select(b => (b.TypeFourCc, Hash: Convert.ToHexString(SHA256.HashData(b.Bytes))))
            .ToList();

        var cfg = new ModelsConfig
        {
            Enabled = true,
            Strategy = "switch_distance_only",
            DistanceMultiplier = 0.35f,
            ExcludeGlobs = ["models/heroes/**"]
        };

        var result = VmdlLodShifter.Shift("models/props_world/lod_test.vmdl_c", raw, cfg);
        Assert.True(result.Modified, $"Expected modified=true, got reason={result.Reason}");
        Assert.True(result.LodCount >= 2);

        var newContainer = Source2ContainerRebuilder.Parse(result.Bytes);
        var newNonData = newContainer.Blocks
            .Where(b => b.TypeFourCc != "DATA")
            .Select(b => (b.TypeFourCc, Hash: Convert.ToHexString(SHA256.HashData(b.Bytes))))
            .ToList();

        Assert.Equal(origNonData, newNonData);
        foreach (var (fourCc, hash) in newNonData)
        {
            output.WriteLine($"Block {fourCc}: SHA-256 preserved ({hash[..12]}...)");
        }

        // Verify VRF re-parses model and switch distances are strictly monotonically ascending and m_refLODGroupMasks never zeroed.
        var origRoot = ReadDataKv3Root(raw, origContainer);
        var newRoot = ReadDataKv3Root(result.Bytes, newContainer);

        var origDists = origRoot["m_lodGroupSwitchDistances"].Values.Select(v => v.ToDouble()).ToList();
        var newDists = newRoot["m_lodGroupSwitchDistances"].Values.Select(v => v.ToDouble()).ToList();
        Assert.Equal(origDists.Count, newDists.Count);

        output.WriteLine($"Switch distances: [{string.Join(", ", origDists.Select(d => d.ToString("F2")))}] -> [{string.Join(", ", newDists.Select(d => d.ToString("F2")))}]");

        for (int i = 1; i < newDists.Count; i++)
        {
            Assert.True(newDists[i] > newDists[i - 1], "m_lodGroupSwitchDistances must remain strictly ascending");
            Assert.True(newDists[i] <= origDists[i] + 0.01, "Shifted distance should be smaller than or equal to original");
        }

        // Ensure m_refLODGroupMasks (if present) was never turned into 0.
        if (origRoot.ContainsKey("m_refLODGroupMasks"))
        {
            var origMasks = origRoot["m_refLODGroupMasks"].Values.Select(v => v.ToInt64()).ToList();
            var newMasks = newRoot["m_refLODGroupMasks"].Values.Select(v => v.ToInt64()).ToList();
            Assert.Equal(origMasks, newMasks);
            output.WriteLine($"m_refLODGroupMasks preserved verbatim ({origMasks.Count} entries)");
        }
    }

    private static KVObject ReadDataKv3Root(byte[] vmdlBytes, ParsedSource2Container container)
    {
        Assert.True(Source2ContainerRebuilder.TryGetBlock(container, "DATA", out var dataBlock) && dataBlock != null);
        using var res = new Resource();
        res.Read(new MemoryStream(vmdlBytes, writable: false));
        Assert.IsType<Model>(res.DataBlock);
        var kv3 = new BinaryKV3(BlockType.DATA)
        {
            Resource = res,
            Size = (uint)dataBlock.Bytes.Length
        };
        using var dms = new MemoryStream(dataBlock.Bytes, writable: false);
        using var br = new BinaryReader(dms);
        kv3.Read(br);
        return kv3.Data.Root;
    }

    [Theory]
    [InlineData("models/heroes/abrams/abrams.vmdl_c")]
    [InlineData("models/npc/trooper/trooper.vmdl_c")]
    [InlineData("models/props_gameplay/urn.vmdl_c")]
    [InlineData("models/objectives/guardian.vmdl_c")]
    public void Shift_ExcludesCriticalGameplayPaths(string path)
    {
        byte[] raw = LoadFixture("lod_test.vmdl_c");
        var cfg = new ModelsConfig { Enabled = true, DistanceMultiplier = 0.25f };
        var result = VmdlLodShifter.Shift(path, raw, cfg);
        Assert.False(result.Modified);
        Assert.Equal("excluded_model_path", result.Reason);
        Assert.Equal(raw, result.Bytes);
    }
}

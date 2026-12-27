using System.Security.Cryptography;
using DeadlockOPI.VpkTool.Binary;
using DeadlockOPI.VpkTool.Models;
using DeadlockOPI.VpkTool.Patchers;
using SkiaSharp;
using ValveResourceFormat;
using ValveResourceFormat.ResourceTypes;
using Xunit;
using Xunit.Abstractions;

namespace DeadlockOPI.VpkTool.Tests;

public sealed class VtexMipStripperTests(ITestOutputHelper output)
{
    private static byte[] LoadFixture(string name) =>
        File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, "Fixtures", name));

    private static byte[] BitmapPixels(SKBitmap bmp)
    {
        var copy = new byte[bmp.ByteCount];
        bmp.GetPixelSpan().CopyTo(copy);
        return copy;
    }

    private static byte[] GetFallbackBits(byte[] vtexBytes)
    {
        using var res = new Resource();
        using var ms = new MemoryStream(vtexBytes, writable: false);
        res.Read(ms);
        var tex = Assert.IsType<Texture>(res.DataBlock);
        return tex.ExtraData.TryGetValue(VTexExtraData.FALLBACK_BITS, out var bytes) ? bytes : [];
    }

    [Theory]
    [InlineData(1, 0.75)]
    [InlineData(2, 0.9375)]
    public void Strip_Bc7Uncompressed_ProducesPixelExactTopMip(int k, double expectedVramRatio)
    {
        byte[] raw = LoadFixture("BC7_testgrid_color_tga_2d6cc34.vtex_c");
        var cfg = new TexturesConfig
        {
            Enabled = true,
            WorldDropMips = k,
            WorldMinDimension = 128,
            NormalMapDropMips = 0,
            HeroDropMips = 0
        };

        var result = VtexMipStripper.Strip("materials/world/testgrid_color.vtex_c", raw, cfg);
        Assert.True(result.Modified, $"Expected modified=true, got reason={result.Reason}");
        Assert.Equal(k, result.OldMips - result.NewMips);

        double actualDiskReduction = 1.0 - (double)result.Bytes.Length / raw.Length;
        output.WriteLine($"BC7 K={k}: {raw.Length} -> {result.Bytes.Length} bytes (disk -{actualDiskReduction * 100:F2}%), est VRAM saved={result.EstimatedVramSavedBytes} bytes");

        using var origRes = new Resource();
        origRes.Read(new MemoryStream(raw, writable: false));
        var origTex = Assert.IsType<Texture>(origRes.DataBlock);

        using var newRes = new Resource();
        newRes.Read(new MemoryStream(result.Bytes, writable: false));
        var newTex = Assert.IsType<Texture>(newRes.DataBlock);

        Assert.Equal(origTex.Width >> k, newTex.Width);
        Assert.Equal(origTex.Height >> k, newTex.Height);
        Assert.Equal(origTex.NumMipLevels - k, newTex.NumMipLevels);

        using SKBitmap origMipK = origTex.GenerateBitmap(mipLevel: (uint)k);
        using SKBitmap newMip0 = newTex.GenerateBitmap(mipLevel: 0);
        Assert.Equal(origMipK.Width, newMip0.Width);
        Assert.Equal(origMipK.Height, newMip0.Height);
        Assert.Equal(BitmapPixels(origMipK), BitmapPixels(newMip0));

        // Verify approximate 75% / 93.75% VRAM reduction for full mip chain.
        double origBytes = origTex.CalculateTextureDataSize();
        double newBytes = newTex.CalculateTextureDataSize();
        double actualVramRatio = 1.0 - newBytes / origBytes;
        output.WriteLine($"BC7 K={k} VRAM chain: {origBytes:F0} -> {newBytes:F0} bytes (-{actualVramRatio * 100:F2}%)");
        Assert.InRange(actualVramRatio, expectedVramRatio - 0.02, expectedVramRatio + 0.02);
    }

    [Theory]
    [InlineData(1, 0.71)]
    [InlineData(2, 0.917)]
    public void Strip_Ati2nLz4WithFallbackBits_PixelExactAndPreservesFallbackSha256(int k, double expectedVramRatio)
    {
        byte[] raw = LoadFixture("ATI2N_hotel_tarp_001_freedom_psd_993397bd.vtex_c");
        byte[] origFallback = GetFallbackBits(raw);
        byte[] origFallbackHash = SHA256.HashData(origFallback);

        var cfg = new TexturesConfig
        {
            Enabled = true,
            WorldDropMips = k,
            WorldMinDimension = 128,
            NormalMapDropMips = k,
            NormalMapMinDimension = 128,
            HeroDropMips = 0
        };

        var result = VtexMipStripper.Strip("materials/world/hotel_tarp_normal.vtex_c", raw, cfg);
        Assert.True(result.Modified, $"Expected modified=true, got reason={result.Reason}");
        Assert.Equal(k, result.OldMips - result.NewMips);

        double actualDiskReduction = 1.0 - (double)result.Bytes.Length / raw.Length;
        output.WriteLine($"ATI2N (LZ4) K={k}: {raw.Length} -> {result.Bytes.Length} bytes (disk -{actualDiskReduction * 100:F2}%), est VRAM saved={result.EstimatedVramSavedBytes} bytes");
        Assert.True(result.Bytes.Length < raw.Length);

        byte[] newFallback = GetFallbackBits(result.Bytes);
        Assert.Equal(origFallbackHash, SHA256.HashData(newFallback));

        using var origRes = new Resource();
        origRes.Read(new MemoryStream(raw, writable: false));
        var origTex = Assert.IsType<Texture>(origRes.DataBlock);

        using var newRes = new Resource();
        newRes.Read(new MemoryStream(result.Bytes, writable: false));
        var newTex = Assert.IsType<Texture>(newRes.DataBlock);

        Assert.Equal(origTex.Width >> k, newTex.Width);
        Assert.Equal(origTex.Height >> k, newTex.Height);

        using SKBitmap origMipK = origTex.GenerateBitmap(mipLevel: (uint)k);
        using SKBitmap newMip0 = newTex.GenerateBitmap(mipLevel: 0);
        Assert.Equal(BitmapPixels(origMipK), BitmapPixels(newMip0));

        // Note: CalculateTextureDataSize() returns LZ4-compressed byte count for compressed mips (~71.0% / ~91.7%).
        double origChain = origTex.CalculateTextureDataSize();
        double newChain = newTex.CalculateTextureDataSize();
        double chainRatio = 1.0 - newChain / origChain;
        output.WriteLine($"ATI2N K={k} compressed chain: {origChain:F0} -> {newChain:F0} bytes (-{chainRatio * 100:F2}%)");
        Assert.InRange(chainRatio, expectedVramRatio - 0.03, expectedVramRatio + 0.03);
    }

    [Fact]
    public void Strip_RejectsCubemap_OneMip_AndPanoramaPaths()
    {
        var cfg = new TexturesConfig
        {
            Enabled = true,
            WorldDropMips = 2,
            WorldMinDimension = 64,
            ExcludeGlobs = ["panorama/**"]
        };

        byte[] cubemap = LoadFixture("DXT1_dota_default_cube_tga_c95513b9.vtex_c");
        var cubeRes = VtexMipStripper.Strip("materials/sky/default_cube.vtex_c", cubemap, cfg);
        Assert.False(cubeRes.Modified);
        Assert.Equal(cubemap, cubeRes.Bytes);

        byte[] singleMip = LoadFixture("HemiOct_dark_grey_bk_tnormal.vtex_c");
        var oneMipRes = VtexMipStripper.Strip("materials/world/dark_grey_nrm.vtex_c", singleMip, cfg);
        Assert.False(oneMipRes.Modified);
        Assert.Equal(singleMip, oneMipRes.Bytes);

        byte[] bc7 = LoadFixture("BC7_testgrid_color_tga_2d6cc34.vtex_c");
        var panoRes = VtexMipStripper.Strip("panorama/images/foo.vtex_c", bc7, cfg);
        Assert.False(panoRes.Modified);
        Assert.Equal("excluded_glob", panoRes.Reason);
    }

    [Fact]
    public void Strip_RejectsCouplingViolationWait_EnforcesMinDimension()
    {
        byte[] bc7 = LoadFixture("BC7_testgrid_color_tga_2d6cc34.vtex_c");
        var cfg = new TexturesConfig
        {
            Enabled = true,
            WorldDropMips = 2,
            WorldMinDimension = 4096
        };
        var res = VtexMipStripper.Strip("materials/world/testgrid.vtex_c", bc7, cfg);
        Assert.False(res.Modified);
        Assert.Equal(bc7, res.Bytes);
        Assert.NotNull(Source2ContainerRebuilder.Parse(res.Bytes));
    }
}

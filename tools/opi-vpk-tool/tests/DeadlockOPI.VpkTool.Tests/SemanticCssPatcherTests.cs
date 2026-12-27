using System.Text;
using DeadlockOPI.VpkTool.Models;
using DeadlockOPI.VpkTool.Patchers;
using ValveResourceFormat;
using ValveResourceFormat.ResourceTypes;
using Xunit;
using Xunit.Abstractions;

namespace DeadlockOPI.VpkTool.Tests;

public sealed class SemanticCssPatcherTests(ITestOutputHelper output)
{
    private static string LoadTextFixture(string name) =>
        File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "Fixtures", name));

    private static byte[] LoadBinaryFixture(string name) =>
        File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, "Fixtures", name));

    private static PanoramaConfig ConservativePanorama() => new()
    {
        Enabled = true,
        BlurPolicy = "mipmapgaussian",
        RemoveBoxShadowInKeyframes = true,
        RemoveBoxShadowNonFocus = true,
        RemoveDecorativeOpacityMasks = ["text_speckle_mask_main_psd.vtex"],
        PreserveStructuralMasks =
        [
            "healthbar_backer_mask.vsvg",
            "healthbar_backer_horiz_mask.vsvg",
            "healthbar_backer_vert_mask.vsvg",
            "healthbar_mask_png.vtex",
            "hero_image_mask_psd.vtex"
        ],
        ZeroTransitionDuration = false,
        DisableDecorativeInfiniteAnimations = true,
        PreserveCriticalAnimationNames = ["health_pulse", "low_health", "stun", "silence"]
    };

    [Theory]
    [InlineData("citadel_base_styles.css")]
    [InlineData("hud_quickbuy.css")]
    [InlineData("hud_health.css")]
    public void Patch_RealDeadlockCss_IsIdempotentAndPassesEngineLimits(string fixture)
    {
        string raw = LoadTextFixture(fixture);
        var cfg = ConservativePanorama();
        var facts = new EngineFacts();

        var first = SemanticCssPatcher.Patch(raw, cfg);
        var second = SemanticCssPatcher.Patch(first.Css, cfg);

        output.WriteLine($"{fixture}: modified={first.Modified}, transforms=[{string.Join(", ", first.AppliedTransforms)}]");

        // Strict idempotency.
        Assert.Equal(first.Css, second.Css);
        Assert.False(second.Modified);

        // Critical invariant: NEVER emit opacity-mask: none;
        Assert.DoesNotContain("opacity-mask: none", first.Css, StringComparison.OrdinalIgnoreCase);
        Assert.DoesNotContain("opacity-mask:none", first.Css, StringComparison.OrdinalIgnoreCase);

        // Structural healthbar masks must remain untouched if present in original.
        if (raw.Contains("healthbar_mask_png.vtex", StringComparison.OrdinalIgnoreCase))
        {
            Assert.Contains("healthbar_mask_png.vtex", first.Css, StringComparison.OrdinalIgnoreCase);
        }
        if (raw.Contains("healthbar_backer_mask.vsvg", StringComparison.OrdinalIgnoreCase))
        {
            Assert.Contains("healthbar_backer_mask.vsvg", first.Css, StringComparison.OrdinalIgnoreCase);
        }

        // Engine limits validation must accept patched output.
        var validation = EngineLimitsValidator.Validate(first.Css, facts);
        Assert.True(validation.IsValid, string.Join("; ", validation.Errors));
    }

    [Fact]
    public void Patch_RewritesGaussian_DropsDecorativeMaskWithoutNone_PreservesFocusShadowAndHealthMask()
    {
        const string css = """
        @define ingameHudBlur: gaussian(2, 2, 2);
        .Panel {
            blur: gaussian(6, 6, 4);
            box-shadow: fill #000000aa 0px 0px 8px 0px;
            opacity-mask: url("s2r://panorama/images/masks/text_speckle_mask_main_psd.vtex");
            opacity-mask-opacity: 0.5;
        }
        .Panel:focus {
            box-shadow: fill #ffffffaa 0px 0px 4px 0px;
        }
        .HealthBar {
            opacity-mask: url("s2r://panorama/images/hud/healthbar_mask_png.vtex");
        }
        """;

        var res = SemanticCssPatcher.Patch(css, ConservativePanorama());
        Assert.True(res.Modified);
        Assert.Contains("mipmapgaussian(2, 2, 2)", res.Css);
        Assert.Contains("mipmapgaussian(6, 6, 4)", res.Css);
        Assert.DoesNotContain("text_speckle_mask_main_psd.vtex", res.Css);
        Assert.DoesNotContain("opacity-mask-opacity", res.Css);
        Assert.DoesNotContain("opacity-mask: none", res.Css, StringComparison.OrdinalIgnoreCase);
        Assert.Contains("healthbar_mask_png.vtex", res.Css);
        Assert.Contains("#ffffffaa", res.Css); // :focus preserved
        Assert.DoesNotContain("#000000aa", res.Css); // non-focus removed
    }

    [Fact]
    public void EngineLimitsValidator_RejectsOversizeSelector_PlusCombinator_AndOpacityMaskNone()
    {
        var facts = new EngineFacts();

        Assert.False(EngineLimitsValidator.Validate(".A { opacity-mask: none; }", facts).IsValid);
        Assert.False(EngineLimitsValidator.Validate(".A + .B { color: red; }", facts).IsValid);
        string longSel = "." + new string('a', 300) + " { color: red; }";
        Assert.False(EngineLimitsValidator.Validate(longSel, facts).IsValid);
    }

    [Theory]
    [InlineData("achievement.vcss_c")]
    [InlineData("tooltip_spidergraph.vcss_c")]
    public void VcssBinaryPatcher_RoundTripsRealCompiledVcss(string fixture)
    {
        byte[] raw = LoadBinaryFixture(fixture);
        var cfg = new PanoramaConfig
        {
            Enabled = true,
            BlurPolicy = "mipmapgaussian",
            RemoveBoxShadowInKeyframes = true,
            RemoveBoxShadowNonFocus = true,
            ZeroTransitionDuration = true,
            DisableDecorativeInfiniteAnimations = true
        };

        var result = VcssBinaryPatcher.Patch($"panorama/styles/{fixture}", raw, cfg, new EngineFacts());
        output.WriteLine($"{fixture}: modified={result.Modified}, reason={result.Reason}, transforms=[{string.Join(", ", result.AppliedTransforms)}]");
        if (fixture == "achievement.vcss_c")
        {
            Assert.True(result.Modified);
        }

        using var checkRes = new Resource();
        checkRes.Read(new MemoryStream(result.Bytes, writable: false));
        var pano = Assert.IsAssignableFrom<Panorama>(checkRes.DataBlock);
        string css = Encoding.UTF8.GetString(pano.Data);
        Assert.DoesNotContain("opacity-mask: none", css, StringComparison.OrdinalIgnoreCase);
        Assert.True(EngineLimitsValidator.Validate(css, new EngineFacts()).IsValid);
    }
}

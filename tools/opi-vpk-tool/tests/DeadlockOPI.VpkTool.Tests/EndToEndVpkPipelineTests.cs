using System.Text.Json;
using DeadlockOPI.VpkTool.Models;
using DeadlockOPI.VpkTool.Pipeline;
using ValvePak;
using Xunit;
using Xunit.Abstractions;

namespace DeadlockOPI.VpkTool.Tests;

public sealed class EndToEndVpkPipelineTests(ITestOutputHelper output)
{
    private static byte[] LoadFixture(string name) =>
        File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, "Fixtures", name));

    [Fact]
    public void Pipeline_BuildsVerifiedVpkAndAchievesFullIncrementalCacheHitsOnRerun()
    {
        string tempRoot = Path.Combine(Path.GetTempPath(), $"opi_vpk_e2e_{Guid.NewGuid():N}");
        string srcDir = Path.Combine(tempRoot, "src");
        string outDir = Path.Combine(tempRoot, "opi_addons");
        string cacheDir = Path.Combine(tempRoot, "cache");
        Directory.CreateDirectory(srcDir);

        try
        {
            string srcVpk = Path.Combine(srcDir, "pak01_dir.vpk");
            using (var pkg = new Package())
            {
                pkg.Version = 2;
                pkg.WriteChunkSize = 10 * 1024 * 1024;
                pkg.SetFileName(srcVpk);
                pkg.AddFile("materials/world/testgrid_color.vtex_c", LoadFixture("BC7_testgrid_color_tga_2d6cc34.vtex_c"), multiChunk: true);
                pkg.AddFile("materials/world/hotel_tarp_normal.vtex_c", LoadFixture("ATI2N_hotel_tarp_001_freedom_psd_993397bd.vtex_c"), multiChunk: true);
                pkg.AddFile("models/props_world/lod_test.vmdl_c", LoadFixture("lod_test.vmdl_c"), multiChunk: true);
                pkg.AddFile("models/heroes/abrams/abrams.vmdl_c", LoadFixture("lod_test.vmdl_c"), multiChunk: true);
                pkg.AddFile("particles/ambient/flame_dash_light.vpcf_c", LoadFixture("flame_dash_light.vpcf_c"), multiChunk: true);
                pkg.AddFile("panorama/styles/achievement.vcss_c", LoadFixture("achievement.vcss_c"), multiChunk: true);
                pkg.AddFile("scripts/abilities.vdata", LoadFixture("deadlock_vdata_sample.vdata"), multiChunk: true);
                pkg.Write(srcVpk);
            }

            var profile = new OptimizerProfile
            {
                ProfileId = "e2e_test",
                Textures = new TexturesConfig
                {
                    Enabled = true,
                    WorldDropMips = 1,
                    WorldMinDimension = 128,
                    NormalMapDropMips = 1,
                    NormalMapMinDimension = 128,
                    HeroDropMips = 0,
                    ExcludeGlobs = ["panorama/**"]
                },
                Models = new ModelsConfig
                {
                    Enabled = true,
                    DistanceMultiplier = 0.35f,
                    ExcludeGlobs = ["models/heroes/**"]
                },
                Particles = new ParticlesConfig
                {
                    Enabled = true,
                    DisableDeferredLightsOnAmbient = true,
                    DisableDeferredLightsOnSecondary = true
                },
                Panorama = new PanoramaConfig
                {
                    Enabled = true,
                    BlurPolicy = "mipmapgaussian",
                    RemoveBoxShadowNonFocus = true,
                    ZeroTransitionDuration = true
                }
            };

            var runner = new PipelineRunner();
            var opts = new PipelineOptions(
                SourceVpkPath: srcVpk,
                OutputDir: outDir,
                Profile: profile,
                EngineFacts: new EngineFacts(),
                CacheDir: cacheDir,
                SteamBuildId: "6965",
                GameinfoPgiVersion: "11368517",
                DryRun: false,
                EmitJsonl: false);

            var run1 = runner.Run(opts);
            output.WriteLine($"Run 1: vtex={run1.Stats.VtexStripped}, vmdl={run1.Stats.VmdlLodShifted}, vpcf={run1.Stats.VpcfPruned}, vcss={run1.Stats.VcssPatched}, hits={run1.Stats.CacheHits}, misses={run1.Stats.CacheMisses}, skipped={run1.Stats.SkippedFailClosed}");
            Assert.Equal(2, run1.Stats.VtexStripped);
            Assert.Equal(1, run1.Stats.VmdlLodShifted);
            Assert.Equal(1, run1.Stats.VpcfPruned);
            Assert.Equal(0, run1.Stats.CacheHits);
            Assert.Equal(6, run1.Stats.CacheMisses);

            string outVpk = Path.Combine(outDir, "pak01_dir.vpk");
            Assert.True(File.Exists(outVpk));
            using (var checkPkg = new Package())
            {
                checkPkg.Read(outVpk);
                checkPkg.VerifyHashes();
                Assert.NotNull(checkPkg.FindEntry("materials/world/testgrid_color.vtex_c"));
                Assert.NotNull(checkPkg.FindEntry("models/props_world/lod_test.vmdl_c"));
                Assert.Null(checkPkg.FindEntry("models/heroes/abrams/abrams.vmdl_c")); // excluded!
                Assert.NotNull(checkPkg.FindEntry("particles/ambient/flame_dash_light.vpcf_c"));
            }

            string manifestPath = Path.Combine(outDir, "opi-manifest.json");
            Assert.True(File.Exists(manifestPath));
            var parsedManifest = JsonSerializer.Deserialize<OpiBuildManifest>(File.ReadAllText(manifestPath));
            Assert.NotNull(parsedManifest);
            Assert.Equal(1, parsedManifest.EffectiveVpkMipStripK);
            Assert.Equal("6965", parsedManifest.SteamBuildId);

            // Second run must hit incremental cache 100%.
            var run2 = runner.Run(opts);
            output.WriteLine($"Run 2: hits={run2.Stats.CacheHits}, misses={run2.Stats.CacheMisses}");
            Assert.Equal(6, run2.Stats.CacheHits);
            Assert.Equal(0, run2.Stats.CacheMisses);
        }
        finally
        {
            if (Directory.Exists(tempRoot))
            {
                Directory.Delete(tempRoot, recursive: true);
            }
        }
    }
}

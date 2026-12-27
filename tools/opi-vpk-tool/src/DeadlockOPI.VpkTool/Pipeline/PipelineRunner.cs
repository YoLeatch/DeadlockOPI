using System.Diagnostics;
using System.IO.Hashing;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using DeadlockOPI.VpkTool.Classifiers;
using DeadlockOPI.VpkTool.Models;
using DeadlockOPI.VpkTool.Patchers;
using ValvePak;

namespace DeadlockOPI.VpkTool.Pipeline;

public sealed record PipelineOptions(
    string SourceVpkPath,
    string OutputDir,
    OptimizerProfile Profile,
    EngineFacts EngineFacts,
    string CacheDir,
    string SteamBuildId = "",
    string GameinfoPgiVersion = "",
    bool DryRun = false,
    bool EmitJsonl = true);

public sealed class PipelineRunner
{
    public OpiBuildManifest Run(PipelineOptions opts)
    {
        var sw = Stopwatch.StartNew();
        var emitter = new ProgressEmitter(Console.Out, opts.EmitJsonl);
        var cache = new IncrementalCache(opts.CacheDir);

        string profileJson = JsonSerializer.Serialize(opts.Profile);
        string profileSha = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(profileJson))).ToLowerInvariant();

        var manifest = new OpiBuildManifest
        {
            SteamBuildId = opts.SteamBuildId,
            GameinfoPgiVersion = opts.GameinfoPgiVersion,
            SourceVpkSize = new FileInfo(opts.SourceVpkPath).Length,
            ProfileId = opts.Profile.ProfileId,
            ProfileSha256 = profileSha,
            EffectiveVpkMipStripK = opts.Profile.Textures.Enabled ? opts.Profile.Textures.WorldDropMips : 0
        };

        emitter.EmitStage("scan", $"Opening {opts.SourceVpkPath}");

        using var sourcePkg = new Package();
        sourcePkg.Read(opts.SourceVpkPath);

        // 1. Index VData scripts inside source VPK for semantic particle whitelist (fail-closed!).
        var classifier = new VdataSemanticClassifier(opts.Profile.Particles.CriticalVdataKeys);
        var allEntries = EnumerateAllEntries(sourcePkg);
        foreach (var entry in allEntries)
        {
            string fp = entry.GetFullPath().Replace('\\', '/');
            if (fp.EndsWith(".vdata", StringComparison.OrdinalIgnoreCase) &&
                (fp.Contains("abilities.vdata", StringComparison.OrdinalIgnoreCase) ||
                 fp.Contains("heroes.vdata", StringComparison.OrdinalIgnoreCase) ||
                 fp.Contains("npc_units.vdata", StringComparison.OrdinalIgnoreCase)))
            {
                sourcePkg.ReadEntry(entry, out byte[] vdataBytes);
                classifier.IndexVdataText(Encoding.UTF8.GetString(vdataBytes));
            }
        }

        // BFS child propagation across .vpcf_c references present in source VPK.
        var vpcfLookup = new Dictionary<string, PackageEntry>(StringComparer.OrdinalIgnoreCase);
        foreach (var entry in allEntries)
        {
            string fp = entry.GetFullPath().Replace('\\', '/');
            if (fp.EndsWith(".vpcf_c", StringComparison.OrdinalIgnoreCase))
            {
                vpcfLookup[VdataSemanticClassifier.NormalizeVpcfPath(fp)] = entry;
            }
        }
        classifier.PropagateChildrenBfs(parentPath =>
        {
            if (!vpcfLookup.TryGetValue(parentPath, out var e)) return [];
            sourcePkg.ReadEntry(e, out byte[] bytes);
            return VpcfSemanticPruner.ExtractChildRefs(bytes);
        });

        emitter.EmitStage("transform", $"Classified {classifier.KnownCount} particle refs from VData");

        // 2. Transform eligible assets with incremental cache.
        var outputs = new SortedDictionary<string, byte[]>(StringComparer.OrdinalIgnoreCase);
        foreach (var entry in allEntries)
        {
            string fullPath = entry.GetFullPath().Replace('\\', '/');
            string ext = entry.TypeName.ToLowerInvariant();
            if (ext is not ("vtex_c" or "vmdl_c" or "vpcf_c" or "vcss_c"))
            {
                continue;
            }

            string cacheKey = cache.MakeKey(fullPath, entry.CRC32, entry.TotalLength, profileSha);
            if (cache.TryGet(cacheKey, out byte[]? cached) && cached != null)
            {
                if (cached.Length > 0)
                {
                    outputs[fullPath] = cached;
                    manifest.Stats.CacheHits++;
                    emitter.EmitEntry(fullPath, "cache_hit", true);
                }
                else
                {
                    manifest.Stats.CacheHits++;
                }
                continue;
            }

            manifest.Stats.CacheMisses++;
            sourcePkg.ReadEntry(entry, out byte[] rawBytes);

            bool modified = false;
            byte[] outBytes = rawBytes;
            string action = "skip";
            string tier = "";

            switch (ext)
            {
                case "vtex_c":
                {
                    var r = VtexMipStripper.Strip(fullPath, rawBytes, opts.Profile.Textures);
                    modified = r.Modified;
                    outBytes = r.Bytes;
                    action = r.Action;
                    tier = "WORLD";
                    if (modified)
                    {
                        manifest.Stats.VtexStripped++;
                        manifest.Stats.VtexVramSavedBytesEst += r.EstimatedVramSavedBytes;
                    }
                    else
                    {
                        manifest.Stats.SkippedFailClosed++;
                    }
                    break;
                }
                case "vmdl_c":
                {
                    var r = VmdlLodShifter.Shift(fullPath, rawBytes, opts.Profile.Models, opts.Profile.Kv3OutputEncoding);
                    modified = r.Modified;
                    outBytes = r.Bytes;
                    action = r.Action;
                    tier = "MODEL";
                    if (modified) manifest.Stats.VmdlLodShifted++;
                    else manifest.Stats.SkippedFailClosed++;
                    break;
                }
                case "vpcf_c":
                {
                    var pTier = classifier.Classify(fullPath);
                    tier = pTier.ToString().ToUpperInvariant();
                    var r = VpcfSemanticPruner.Prune(fullPath, rawBytes, pTier, opts.Profile.Particles, opts.Profile.Kv3OutputEncoding);
                    modified = r.Modified;
                    outBytes = r.Bytes;
                    action = r.Action;
                    if (modified) manifest.Stats.VpcfPruned++;
                    else manifest.Stats.SkippedFailClosed++;
                    break;
                }
                case "vcss_c":
                {
                    var r = VcssBinaryPatcher.Patch(fullPath, rawBytes, opts.Profile.Panorama, opts.EngineFacts);
                    modified = r.Modified;
                    outBytes = r.Bytes;
                    action = r.Action;
                    tier = "PANORAMA";
                    if (modified) manifest.Stats.VcssPatched++;
                    else manifest.Stats.SkippedFailClosed++;
                    break;
                }
            }

            if (modified)
            {
                outputs[fullPath] = outBytes;
                cache.Put(cacheKey, outBytes);
                uint outCrc = Crc32.HashToUInt32(outBytes);
                manifest.Entries[fullPath] = new IncrementalEntryRecord
                {
                    SrcCrc32 = entry.CRC32,
                    SrcLen = entry.TotalLength,
                    Action = action,
                    OutCrc32 = outCrc,
                    OutLen = outBytes.Length,
                    Tier = tier
                };
                emitter.EmitEntry(fullPath, action, false, tier);
            }
            else
            {
                // Store 0-byte sentinel so unchanged skipped entries are cache hits next run.
                cache.Put(cacheKey, []);
            }
        }

        // 3. Build output VPK v2 atomically (staging dir -> move).
        if (!opts.DryRun)
        {
            emitter.EmitStage("pack", $"Writing {outputs.Count} optimized entries to {opts.OutputDir}");
            Directory.CreateDirectory(opts.OutputDir);
            string stagingDir = Path.Combine(opts.OutputDir, ".opi_staging");
            if (Directory.Exists(stagingDir)) Directory.Delete(stagingDir, recursive: true);
            Directory.CreateDirectory(stagingDir);

            using (var outPkg = new Package())
            {
                string stagedVpk = Path.Combine(stagingDir, "pak01_dir.vpk");
                outPkg.Version = 2;
                outPkg.WriteChunkSize = 100 * 1024 * 1024; // 100 MiB chunks
                outPkg.SetFileName(stagedVpk);
                foreach (var (path, data) in outputs)
                {
                    outPkg.AddFile(path, data, multiChunk: true);
                }
                outPkg.Write(stagedVpk);
            }

            // Atomic replace of old pak01_*.vpk files in OutputDir.
            foreach (string oldChunk in Directory.EnumerateFiles(opts.OutputDir, "pak01_*.vpk"))
            {
                File.Delete(oldChunk);
            }
            foreach (string stagedFile in Directory.EnumerateFiles(stagingDir, "pak01_*.vpk"))
            {
                string dest = Path.Combine(opts.OutputDir, Path.GetFileName(stagedFile));
                File.Move(stagedFile, dest, overwrite: true);
            }
            Directory.Delete(stagingDir, recursive: true);

            sw.Stop();
            manifest.Stats.BuildDurationMs = sw.ElapsedMilliseconds;

            string manifestPath = Path.Combine(opts.OutputDir, "opi-manifest.json");
            string tmpManifest = manifestPath + ".tmp";
            File.WriteAllText(tmpManifest, JsonSerializer.Serialize(manifest, new JsonSerializerOptions { WriteIndented = true }) + "\n");
            File.Move(tmpManifest, manifestPath, overwrite: true);
        }
        else
        {
            sw.Stop();
            manifest.Stats.BuildDurationMs = sw.ElapsedMilliseconds;
        }

        emitter.EmitSummary(manifest);
        return manifest;
    }

    private static List<PackageEntry> EnumerateAllEntries(Package pkg)
    {
        var list = new List<PackageEntry>();
        if (pkg.Entries == null) return list;
        foreach (var kv in pkg.Entries)
        {
            list.AddRange(kv.Value);
        }
        list.Sort((a, b) => string.Compare(a.GetFullPath(), b.GetFullPath(), StringComparison.OrdinalIgnoreCase));
        return list;
    }
}

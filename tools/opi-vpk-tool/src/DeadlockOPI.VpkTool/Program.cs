using System.Text.Json;
using DeadlockOPI.VpkTool.Models;
using DeadlockOPI.VpkTool.Patchers;
using DeadlockOPI.VpkTool.Pipeline;
using ValvePak;
using ValveResourceFormat;
using ValveResourceFormat.ResourceTypes;

namespace DeadlockOPI.VpkTool;

public static class Program
{
    public static int Main(string[] args)
    {
        if (args.Length == 0)
        {
            PrintUsage();
            return 2;
        }

        string cmd = args[0];
        try
        {
            return cmd switch
            {
                "build" => RunBuild(args[1..]),
                "verify" => RunVerify(args[1..]),
                "inspect-vtex" => RunInspectVtex(args[1..]),
                _ => UnknownCommand()
            };
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine($"ERROR: {ex.Message}");
            return 1;
        }
    }

    private static int RunBuild(string[] args)
    {
        string? sourceVpk = GetOpt(args, "--source-vpk");
        string? outDir = GetOpt(args, "--out-dir");
        string? profilePath = GetOpt(args, "--profile");
        string? factsPath = GetOpt(args, "--engine-facts");
        string cacheDir = GetOpt(args, "--cache-dir") ?? Path.Combine(Path.GetTempPath(), "deadlock-opi-vpk-cache");
        string buildId = GetOpt(args, "--build-id") ?? "";
        string pgiVersion = GetOpt(args, "--pgi-version") ?? "";
        bool dryRun = args.Contains("--dry-run", StringComparer.OrdinalIgnoreCase);

        if (string.IsNullOrEmpty(sourceVpk) || string.IsNullOrEmpty(outDir) || string.IsNullOrEmpty(profilePath))
        {
            Console.Error.WriteLine("Missing required flags: --source-vpk, --out-dir, --profile");
            return 2;
        }

        var profile = JsonSerializer.Deserialize<OptimizerProfile>(File.ReadAllText(profilePath))
            ?? throw new InvalidDataException($"Failed to parse profile: {profilePath}");
        var facts = !string.IsNullOrEmpty(factsPath) && File.Exists(factsPath)
            ? (JsonSerializer.Deserialize<EngineFacts>(File.ReadAllText(factsPath)) ?? new EngineFacts())
            : new EngineFacts();

        var runner = new PipelineRunner();
        runner.Run(new PipelineOptions(sourceVpk, outDir, profile, facts, cacheDir, buildId, pgiVersion, dryRun));
        return 0;
    }

    private static int RunVerify(string[] args)
    {
        string? vpkPath = GetOpt(args, "--vpk");
        if (string.IsNullOrEmpty(vpkPath))
        {
            Console.Error.WriteLine("Missing --vpk <path>");
            return 2;
        }
        using var pkg = new Package();
        pkg.Read(vpkPath);
        pkg.VerifyHashes();
        Console.WriteLine(JsonSerializer.Serialize(new { ok = true, vpk = vpkPath, version = pkg.Version }));
        return 0;
    }

    private static int RunInspectVtex(string[] args)
    {
        if (args.Length == 0)
        {
            Console.Error.WriteLine("Missing .vtex_c file path");
            return 2;
        }
        byte[] raw = File.ReadAllBytes(args[0]);
        using var res = new Resource();
        using var ms = new MemoryStream(raw, writable: false);
        res.Read(ms);
        if (res.DataBlock is not Texture tex)
        {
            Console.Error.WriteLine("Not a Texture (.vtex_c) resource");
            return 1;
        }
        Console.WriteLine(JsonSerializer.Serialize(new
        {
            width = tex.Width,
            height = tex.Height,
            depth = tex.Depth,
            format = tex.Format.ToString(),
            mips = tex.NumMipLevels,
            flags = tex.Flags.ToString(),
            disk_bytes = raw.Length,
            uncompressed_bytes = tex.CalculateTextureDataSize()
        }, new JsonSerializerOptions { WriteIndented = true }));
        return 0;
    }

    private static string? GetOpt(string[] args, string flag)
    {
        for (int i = 0; i + 1 < args.Length; i++)
        {
            if (args[i].Equals(flag, StringComparison.OrdinalIgnoreCase))
            {
                return args[i + 1];
            }
        }
        return null;
    }

    private static int UnknownCommand()
    {
        PrintUsage();
        return 2;
    }

    private static void PrintUsage()
    {
        Console.WriteLine("DeadlockOPI.VpkTool (opi-vpk-tool, MIT - .NET 10)");
        Console.WriteLine("Commands:");
        Console.WriteLine("  build --source-vpk <pak01_dir.vpk> --out-dir <opi_addons> --profile <profile.json> [--engine-facts <facts.json>] [--cache-dir <dir>] [--build-id <id>] [--pgi-version <hash>] [--dry-run]");
        Console.WriteLine("  verify --vpk <pak01_dir.vpk>");
        Console.WriteLine("  inspect-vtex <file.vtex_c>");
    }
}

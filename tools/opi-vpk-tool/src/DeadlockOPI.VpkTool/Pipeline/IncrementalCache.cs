using System.Security.Cryptography;
using System.Text;

namespace DeadlockOPI.VpkTool.Pipeline;

public sealed class IncrementalCache
{
    private readonly string _entriesDir;
    public const string PipelineVersion = "0.2.0";

    public IncrementalCache(string cacheDir)
    {
        _entriesDir = Path.Combine(cacheDir, "entries");
        Directory.CreateDirectory(_entriesDir);
    }

    public string MakeKey(string vpkPath, uint srcCrc32, long srcLen, string profileSha256)
    {
        string raw = $"{vpkPath.ToLowerInvariant()}|{srcCrc32}|{srcLen}|{profileSha256}|{PipelineVersion}";
        byte[] hash = SHA256.HashData(Encoding.UTF8.GetBytes(raw));
        return Convert.ToHexString(hash).ToLowerInvariant();
    }

    public bool TryGet(string key, out byte[]? bytes)
    {
        string path = Path.Combine(_entriesDir, key + ".bin");
        if (File.Exists(path))
        {
            bytes = File.ReadAllBytes(path);
            return true;
        }
        bytes = null;
        return false;
    }

    public void Put(string key, byte[] bytes)
    {
        string finalPath = Path.Combine(_entriesDir, key + ".bin");
        string tmpPath = finalPath + ".tmp";
        File.WriteAllBytes(tmpPath, bytes);
        File.Move(tmpPath, finalPath, overwrite: true);
    }
}

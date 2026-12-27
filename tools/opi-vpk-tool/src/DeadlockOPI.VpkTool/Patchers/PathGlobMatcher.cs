using System.Text.RegularExpressions;

namespace DeadlockOPI.VpkTool.Patchers;

public static class PathGlobMatcher
{
    public static bool MatchesAny(string normalizedPath, IEnumerable<string> globs)
    {
        string p = Normalize(normalizedPath);
        foreach (string g in globs)
        {
            if (IsMatch(p, Normalize(g)))
            {
                return true;
            }
        }
        return false;
    }

    public static bool IsMatch(string normalizedPath, string normalizedGlob)
    {
        string escaped = Regex.Escape(normalizedGlob)
            .Replace(@"\*\*", ".*")
            .Replace(@"\*", "[^/]*")
            .Replace(@"\?", ".");
        return Regex.IsMatch(normalizedPath, $"^{escaped}$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    }

    public static string Normalize(string path)
    {
        return path.Replace('\\', '/').TrimStart('/');
    }
}

using System.Text.RegularExpressions;
using DeadlockOPI.VpkTool.Models;

namespace DeadlockOPI.VpkTool.Classifiers;

public enum ParticleTier
{
    Protected,
    Critical,
    Secondary,
    Ambient
}

public sealed partial class VdataSemanticClassifier
{
    private readonly Dictionary<string, ParticleTier> _map = new(StringComparer.OrdinalIgnoreCase);
    private readonly HashSet<string> _criticalKeys;

    private static readonly string[] AmbientPathHints =
    [
        "particles/ambient/",
        "particles/environment/",
        "particles/weather/",
        "_ambient",
        "_leaves",
        "_dust",
        "_birds",
        "_snow",
        "_rain"
    ];

    private static readonly string[] SecondaryPathHints =
    [
        "_smoke",
        "_sparks",
        "_embers",
        "_debris",
        "_spark",
        "_light"
    ];

    [GeneratedRegex("""(?:"(?<key>[^"]+)"|(?<key>[A-Za-z0-9_]+))\s*=\s*resource_name:"(?<path>particles/[^"]+\.vpcf)"?""", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex ResourceRefRegex();

    public VdataSemanticClassifier(IEnumerable<string>? criticalVdataKeys = null)
    {
        _criticalKeys = new HashSet<string>(criticalVdataKeys ?? [], StringComparer.OrdinalIgnoreCase);
    }

    public int KnownCount => _map.Count;

    public void IndexVdataText(string vdataText)
    {
        foreach (Match m in ResourceRefRegex().Matches(vdataText))
        {
            string key = m.Groups["key"].Value;
            string path = NormalizeVpcfPath(m.Groups["path"].Value);

            ParticleTier tier = ParticleTier.Secondary;
            if (_criticalKeys.Contains(key) ||
                key.Contains("Parry", StringComparison.OrdinalIgnoreCase) ||
                key.Contains("Ult", StringComparison.OrdinalIgnoreCase) ||
                key.Contains("Stun", StringComparison.OrdinalIgnoreCase) ||
                key.Contains("PreviewPath", StringComparison.OrdinalIgnoreCase) ||
                key.Contains("StatusEffect", StringComparison.OrdinalIgnoreCase))
            {
                tier = ParticleTier.Critical;
            }
            else if (IsAmbientKeyOrPath(key, path))
            {
                tier = ParticleTier.Ambient;
            }

            RegisterHigherPriority(path, tier);
        }
    }

    public void PropagateChildrenBfs(Func<string, IEnumerable<string>> getChildRefs)
    {
        var queue = new Queue<string>();
        foreach (var kv in _map)
        {
            if (kv.Value is ParticleTier.Critical or ParticleTier.Protected)
            {
                queue.Enqueue(kv.Key);
            }
        }

        var visited = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        while (queue.Count > 0)
        {
            string cur = queue.Dequeue();
            if (!visited.Add(cur)) continue;

            var parentTier = _map.TryGetValue(cur, out var t) ? t : ParticleTier.Protected;
            foreach (string rawChild in getChildRefs(cur))
            {
                string child = NormalizeVpcfPath(rawChild);
                if (string.IsNullOrEmpty(child)) continue;
                RegisterHigherPriority(child, parentTier == ParticleTier.Protected ? ParticleTier.Protected : ParticleTier.Critical);
                queue.Enqueue(child);
            }
        }
    }

    public ParticleTier Classify(string vpcfPath)
    {
        string norm = NormalizeVpcfPath(vpcfPath);
        if (_map.TryGetValue(norm, out var explicitTier))
        {
            return explicitTier;
        }
        // Fail-closed rule: unknown gameplay particles default to PROTECTED unless clearly ambient/environment.
        foreach (string hint in AmbientPathHints)
        {
            if (norm.Contains(hint, StringComparison.OrdinalIgnoreCase))
            {
                return ParticleTier.Ambient;
            }
        }
        return ParticleTier.Protected;
    }

    public void SetExplicitTier(string vpcfPath, ParticleTier tier)
    {
        _map[NormalizeVpcfPath(vpcfPath)] = tier;
    }

    public static string NormalizeVpcfPath(string path)
    {
        string p = path.Replace('\\', '/').Trim().TrimStart('/');
        if (p.EndsWith("_c", StringComparison.OrdinalIgnoreCase))
        {
            p = p[..^2];
        }
        return p;
    }

    public static bool IsCosmeticLeafName(string path)
    {
        foreach (string hint in SecondaryPathHints)
        {
            if (path.Contains(hint, StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
        }
        return false;
    }

    private void RegisterHigherPriority(string path, ParticleTier candidate)
    {
        if (!_map.TryGetValue(path, out var existing) || Priority(candidate) > Priority(existing))
        {
            _map[path] = candidate;
        }
    }

    private static int Priority(ParticleTier tier) => tier switch
    {
        ParticleTier.Protected => 4,
        ParticleTier.Critical => 3,
        ParticleTier.Secondary => 2,
        ParticleTier.Ambient => 1,
        _ => 4
    };

    private static bool IsAmbientKeyOrPath(string key, string path)
    {
        if (key.Contains("Ambient", StringComparison.OrdinalIgnoreCase))
        {
            return true;
        }
        foreach (string hint in AmbientPathHints)
        {
            if (path.Contains(hint, StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
        }
        return false;
    }
}

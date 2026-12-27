using System.Text;
using System.Text.RegularExpressions;
using DeadlockOPI.VpkTool.Models;

namespace DeadlockOPI.VpkTool.Patchers;

public sealed record CssPatchResult(string Css, bool Modified, List<string> AppliedTransforms);

/// <summary>
/// Semantic block-aware Panorama CSS patcher (idempotent).
/// - Rewrites gaussian(...) -> mipmapgaussian(...) or none.
/// - Removes decorative box-shadow (preserving :focus / :keyboardfocus).
/// - Deletes decorative opacity-mask declarations completely (NEVER emits opacity-mask: none;!).
/// - Preserves structural masks (healthbar_*, hero_image_mask*) and critical animations.
/// </summary>
public static partial class SemanticCssPatcher
{
    [GeneratedRegex(@"\bgaussian\s*\(([^)]*)\)", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex GaussianRegex();

    [GeneratedRegex(@"^(@define\s+[^:]+:\s*)(.*)$", RegexOptions.IgnoreCase | RegexOptions.Multiline | RegexOptions.CultureInvariant)]
    private static partial Regex DefineLineRegex();

    public static CssPatchResult Patch(string css, PanoramaConfig config)
    {
        if (!config.Enabled)
        {
            return new CssPatchResult(css, false, []);
        }

        var transforms = new HashSet<string>(StringComparer.Ordinal);
        string updated = css;

        // 1. Rewrite @define blur macros (e.g., ingameHudBlur: gaussian(2,2,2);).
        if (config.BlurPolicy is "mipmapgaussian" or "none")
        {
            updated = DefineLineRegex().Replace(updated, m =>
            {
                string prefix = m.Groups[1].Value;
                string rhs = m.Groups[2].Value;
                string nextRhs = RewriteGaussian(rhs, config.BlurPolicy, transforms);
                return prefix + nextRhs;
            });
        }

        // 2. Transform rule blocks while preserving comments, strings, nesting, and @keyframes structure.
        updated = TransformBlocks(updated, config, transforms);

        bool modified = !string.Equals(updated, css, StringComparison.Ordinal);
        return new CssPatchResult(updated, modified, transforms.OrderBy(x => x, StringComparer.Ordinal).ToList());
    }

    private static string RewriteGaussian(string value, string policy, HashSet<string> transforms)
    {
        return GaussianRegex().Replace(value, m =>
        {
            if (policy == "none")
            {
                transforms.Add("blur:gaussian->none");
                return "none";
            }
            transforms.Add("blur:gaussian->mipmapgaussian");
            return $"mipmapgaussian({m.Groups[1].Value})";
        });
    }

    private static string TransformBlocks(string input, PanoramaConfig config, HashSet<string> transforms)
    {
        var sb = new StringBuilder(input.Length);
        var scopeStack = new Stack<string>();
        int i = 0;

        while (i < input.Length)
        {
            // Preserve comments verbatim.
            if (input[i] == '/' && i + 1 < input.Length && input[i + 1] == '*')
            {
                int start = i;
                i += 2;
                while (i + 1 < input.Length && !(input[i] == '*' && input[i + 1] == '/')) i++;
                i = Math.Min(input.Length, i + 2);
                sb.Append(input, start, i - start);
                continue;
            }
            if (input[i] == '/' && i + 1 < input.Length && input[i + 1] == '/')
            {
                int start = i;
                while (i < input.Length && input[i] != '\n') i++;
                sb.Append(input, start, i - start);
                continue;
            }

            if (input[i] == '{')
            {
                string header = ExtractCurrentSelector(sb);
                scopeStack.Push(header);
                sb.Append('{');
                i++;
                // Check if next nested content is a leaf declaration block (no nested '{' before matching '}').
                int depth = 1;
                int j = i;
                bool hasChildBlock = false;
                while (j < input.Length && depth > 0)
                {
                    char ch = input[j];
                    if (ch == '/' && j + 1 < input.Length && input[j + 1] == '*')
                    {
                        j += 2;
                        while (j + 1 < input.Length && !(input[j] == '*' && input[j + 1] == '/')) j++;
                        j += 2;
                        continue;
                    }
                    if (ch == '/' && j + 1 < input.Length && input[j + 1] == '/')
                    {
                        while (j < input.Length && input[j] != '\n') j++;
                        continue;
                    }
                    if (ch == '"' || ch == '\'')
                    {
                        char q = ch;
                        j++;
                        while (j < input.Length && input[j] != q)
                        {
                            if (input[j] == '\\') j++;
                            j++;
                        }
                        j++;
                        continue;
                    }
                    if (ch == '{') { hasChildBlock = true; depth++; }
                    else if (ch == '}') { depth--; }
                    j++;
                }

                if (!hasChildBlock && depth == 0)
                {
                    string body = input[i..(j - 1)];
                    bool inKeyframes = scopeStack.Any(s => s.StartsWith("@keyframes", StringComparison.OrdinalIgnoreCase));
                    string selector = scopeStack.Peek();
                    string transformedBody = TransformDeclarations(body, selector, inKeyframes, config, transforms);
                    sb.Append(transformedBody);
                    sb.Append('}');
                    scopeStack.Pop();
                    i = j;
                    continue;
                }
                continue;
            }

            if (input[i] == '}')
            {
                if (scopeStack.Count > 0) scopeStack.Pop();
                sb.Append('}');
                i++;
                continue;
            }

            sb.Append(input[i]);
            i++;
        }

        return sb.ToString();
    }

    private static string ExtractCurrentSelector(StringBuilder sb)
    {
        int len = sb.Length;
        int start = len;
        while (start > 0)
        {
            char c = sb[start - 1];
            if (c == '}' || c == '{' || c == ';')
            {
                break;
            }
            start--;
        }
        return EngineLimitsValidator.StripComments(sb.ToString(start, len - start)).Trim();
    }

    private static string TransformDeclarations(
        string body,
        string selector,
        bool inKeyframes,
        PanoramaConfig config,
        HashSet<string> transforms)
    {
        bool isFocusSelector = selector.Contains(":focus", StringComparison.OrdinalIgnoreCase) ||
                               selector.Contains(":keyboardfocus", StringComparison.OrdinalIgnoreCase);

        // First scan declarations inside this block to decide if a decorative opacity-mask is being dropped
        // and whether an animation-name in this block is critical.
        var rawDecls = SplitDeclarationsPreservingTrivia(body);
        bool dropOpacityMaskSiblings = false;
        bool blockHasCriticalAnim = false;

        foreach (var d in rawDecls)
        {
            if (d.Property.Equals("opacity-mask", StringComparison.OrdinalIgnoreCase))
            {
                if (ShouldDropOpacityMask(d.Value, config))
                {
                    dropOpacityMaskSiblings = true;
                }
            }
            else if (d.Property.Equals("animation-name", StringComparison.OrdinalIgnoreCase))
            {
                foreach (string critical in config.PreserveCriticalAnimationNames)
                {
                    if (d.Value.Contains(critical, StringComparison.OrdinalIgnoreCase))
                    {
                        blockHasCriticalAnim = true;
                        break;
                    }
                }
            }
        }

        var outSb = new StringBuilder(body.Length);
        foreach (var d in rawDecls)
        {
            if (string.IsNullOrEmpty(d.Property))
            {
                outSb.Append(d.Raw);
                continue;
            }

            string prop = d.Property;
            string val = d.Value;

            // A) blur / world-blur
            if ((prop.Equals("blur", StringComparison.OrdinalIgnoreCase) ||
                 prop.Equals("world-blur", StringComparison.OrdinalIgnoreCase)) &&
                config.BlurPolicy is "mipmapgaussian" or "none" &&
                GaussianRegex().IsMatch(val))
            {
                string nextVal = RewriteGaussian(val, config.BlurPolicy, transforms);
                outSb.Append(d.Leading).Append(prop).Append(d.ColonAndSpace).Append(nextVal).Append(d.Terminator);
                continue;
            }

            // B) box-shadow (strip inside @keyframes or outside :focus)
            if (prop.Equals("box-shadow", StringComparison.OrdinalIgnoreCase))
            {
                if (inKeyframes && config.RemoveBoxShadowInKeyframes)
                {
                    transforms.Add("drop:box-shadow_keyframe");
                    continue;
                }
                if (!inKeyframes && config.RemoveBoxShadowNonFocus && !isFocusSelector)
                {
                    transforms.Add("drop:box-shadow_non_focus");
                    continue;
                }
            }

            // C) opacity-mask (CRITICAL RULE: delete declaration completely, NEVER emit opacity-mask: none;!)
            if (prop.Equals("opacity-mask", StringComparison.OrdinalIgnoreCase) && dropOpacityMaskSiblings)
            {
                transforms.Add("drop:decorative_opacity_mask");
                continue;
            }
            if (dropOpacityMaskSiblings &&
                (prop.Equals("opacity-mask-scale", StringComparison.OrdinalIgnoreCase) ||
                 prop.Equals("opacity-mask-position", StringComparison.OrdinalIgnoreCase) ||
                 prop.Equals("opacity-mask-opacity", StringComparison.OrdinalIgnoreCase)))
            {
                continue;
            }

            // D) transition-duration -> 0s
            if (config.ZeroTransitionDuration &&
                prop.Equals("transition-duration", StringComparison.OrdinalIgnoreCase) &&
                !val.Trim().Equals("0s", StringComparison.OrdinalIgnoreCase) &&
                !val.Trim().Equals("0ms", StringComparison.OrdinalIgnoreCase))
            {
                transforms.Add("zero:transition-duration");
                outSb.Append(d.Leading).Append(prop).Append(d.ColonAndSpace).Append("0s").Append(d.Terminator);
                continue;
            }

            // E) animation-iteration-count: infinite -> 1 (unless critical animation)
            if (config.DisableDecorativeInfiniteAnimations &&
                !blockHasCriticalAnim &&
                prop.Equals("animation-iteration-count", StringComparison.OrdinalIgnoreCase) &&
                val.Trim().Equals("infinite", StringComparison.OrdinalIgnoreCase))
            {
                transforms.Add("clamp:animation-iteration-count");
                outSb.Append(d.Leading).Append(prop).Append(d.ColonAndSpace).Append('1').Append(d.Terminator);
                continue;
            }

            outSb.Append(d.Raw);
        }

        return outSb.ToString();
    }

    private static bool ShouldDropOpacityMask(string value, PanoramaConfig config)
    {
        // Always keep structural masks (healthbars, hero portraits, objective bars).
        foreach (string keep in config.PreserveStructuralMasks)
        {
            if (value.Contains(keep, StringComparison.OrdinalIgnoreCase))
            {
                return false;
            }
        }
        foreach (string drop in config.RemoveDecorativeOpacityMasks)
        {
            if (value.Contains(drop, StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
        }
        return false;
    }

    private sealed record CssDecl(string Raw, string Leading, string Property, string ColonAndSpace, string Value, string Terminator);

    private static List<CssDecl> SplitDeclarationsPreservingTrivia(string body)
    {
        var list = new List<CssDecl>();
        int start = 0;
        int i = 0;
        while (i < body.Length)
        {
            if (body[i] == '/' && i + 1 < body.Length && body[i + 1] == '*')
            {
                i += 2;
                while (i + 1 < body.Length && !(body[i] == '*' && body[i + 1] == '/')) i++;
                i = Math.Min(body.Length, i + 2);
                continue;
            }
            if (body[i] == '/' && i + 1 < body.Length && body[i + 1] == '/')
            {
                while (i < body.Length && body[i] != '\n') i++;
                continue;
            }
            if (body[i] == '"' || body[i] == '\'')
            {
                char q = body[i++];
                while (i < body.Length && body[i] != q)
                {
                    if (body[i] == '\\') i++;
                    i++;
                }
                if (i < body.Length) i++;
                continue;
            }
            if (body[i] == ';')
            {
                string raw = body[start..(i + 1)];
                list.Add(ParseSingleDeclaration(raw, ";"));
                start = i + 1;
            }
            i++;
        }
        if (start < body.Length)
        {
            list.Add(ParseSingleDeclaration(body[start..], ""));
        }
        return list;
    }

    private static CssDecl ParseSingleDeclaration(string raw, string terminator)
    {
        string noTerm = terminator.Length > 0 ? raw[..^terminator.Length] : raw;
        int idx = 0;
        while (idx < noTerm.Length)
        {
            if (char.IsWhiteSpace(noTerm[idx])) { idx++; continue; }
            if (noTerm[idx] == '/' && idx + 1 < noTerm.Length && noTerm[idx + 1] == '*')
            {
                idx += 2;
                while (idx + 1 < noTerm.Length && !(noTerm[idx] == '*' && noTerm[idx + 1] == '/')) idx++;
                idx = Math.Min(noTerm.Length, idx + 2);
                continue;
            }
            if (noTerm[idx] == '/' && idx + 1 < noTerm.Length && noTerm[idx + 1] == '/')
            {
                while (idx < noTerm.Length && noTerm[idx] != '\n') idx++;
                continue;
            }
            break;
        }

        int colon = noTerm.IndexOf(':', idx);
        if (colon <= idx)
        {
            return new CssDecl(raw, "", "", "", "", terminator);
        }

        string leading = noTerm[..idx];
        string prop = noTerm[idx..colon].Trim();
        if (prop.Length == 0 || prop.Contains('\n') || prop.Contains(' '))
        {
            return new CssDecl(raw, "", "", "", "", terminator);
        }

        int valStart = colon + 1;
        while (valStart < noTerm.Length && (noTerm[valStart] == ' ' || noTerm[valStart] == '\t')) valStart++;
        string colonAndSpace = noTerm[colon..valStart];
        string value = noTerm[valStart..];
        return new CssDecl(raw, leading, prop, colonAndSpace, value, terminator);
    }
}

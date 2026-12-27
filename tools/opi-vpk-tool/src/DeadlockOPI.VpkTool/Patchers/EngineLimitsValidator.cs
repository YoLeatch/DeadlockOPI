using System.Text;
using System.Text.RegularExpressions;
using DeadlockOPI.VpkTool.Models;

namespace DeadlockOPI.VpkTool.Patchers;

public sealed record CssValidationResult(bool IsValid, List<string> Errors);

public static class EngineLimitsValidator
{
    public static CssValidationResult Validate(string css, EngineFacts facts)
    {
        var errors = new List<string>();
        string stripped = StripComments(css);

        if (facts.ForbidOpacityMaskNone &&
            Regex.IsMatch(stripped, @"\bopacity-mask\s*:\s*none\s*(?:;|$|\})", RegexOptions.IgnoreCase))
        {
            errors.Add("Forbidden declaration 'opacity-mask: none;' detected (delete declaration instead).");
        }

        // Check @rules and @define length limits.
        foreach (Match m in Regex.Matches(stripped, @"(@[a-zA-Z_-]+)([^;\{]*)", RegexOptions.CultureInvariant))
        {
            string rule = m.Groups[1].Value;
            if (!facts.AllowedAtRules.Contains(rule, StringComparer.OrdinalIgnoreCase))
            {
                errors.Add($"Disallowed at-rule '{rule}'.");
            }
            if (rule.Equals("@define", StringComparison.OrdinalIgnoreCase))
            {
                int bytes = Encoding.UTF8.GetByteCount(m.Value);
                if (bytes > facts.DefineBytes)
                {
                    errors.Add($"@define exceeds defineBytes limit ({bytes} > {facts.DefineBytes}).");
                }
            }
        }

        // Walk rule blocks for selector list length, selector char limit, forbidden combinators, and property value length.
        int i = 0;
        var stack = new Stack<string>();
        int blockStart = 0;
        while (i < stripped.Length)
        {
            char c = stripped[i];
            if (c == '"' || c == '\'')
            {
                char q = c;
                i++;
                while (i < stripped.Length && stripped[i] != q)
                {
                    if (stripped[i] == '\\') i++;
                    i++;
                }
                i++;
                continue;
            }
            if (c == '{')
            {
                string header = stripped[blockStart..i].Trim();
                int lastSemi = header.LastIndexOf(';');
                if (lastSemi >= 0) header = header[(lastSemi + 1)..].Trim();

                bool insideKeyframes = stack.Any(h => h.StartsWith("@keyframes", StringComparison.OrdinalIgnoreCase));
                if (!header.StartsWith('@') && !insideKeyframes && header.Length > 0)
                {
                    int listBytes = Encoding.UTF8.GetByteCount(header);
                    if (listBytes > facts.SelectorListBytes)
                    {
                        errors.Add($"Selector list exceeds {facts.SelectorListBytes} bytes ({listBytes}).");
                    }
                    foreach (string sel in header.Split(','))
                    {
                        string s = sel.Trim();
                        if (s.Length > facts.SelectorChars)
                        {
                            errors.Add($"Selector exceeds {facts.SelectorChars} chars ({s.Length}).");
                        }
                        foreach (string comb in facts.ForbidCombinators)
                        {
                            if (ContainsUnbracketedCombinator(s, comb[0]))
                            {
                                errors.Add($"Forbidden combinator '{comb}' in selector '{s}'.");
                            }
                        }
                    }
                }
                stack.Push(header);
                blockStart = i + 1;
            }
            else if (c == '}')
            {
                string body = stripped[blockStart..i];
                if (stack.Count > 0) stack.Pop();
                CheckPropertyValueLengths(body, facts.PropertyValueBytes, errors);
                blockStart = i + 1;
            }
            i++;
        }

        return new CssValidationResult(errors.Count == 0, errors);
    }

    private static bool ContainsUnbracketedCombinator(string selector, char comb)
    {
        int paren = 0;
        int bracket = 0;
        foreach (char c in selector)
        {
            if (c == '(') paren++;
            else if (c == ')' && paren > 0) paren--;
            else if (c == '[') bracket++;
            else if (c == ']' && bracket > 0) bracket--;
            else if (paren == 0 && bracket == 0 && c == comb)
            {
                return true;
            }
        }
        return false;
    }

    private static void CheckPropertyValueLengths(string body, int limit, List<string> errors)
    {
        foreach (string decl in body.Split(';'))
        {
            int colon = decl.IndexOf(':');
            if (colon <= 0) continue;
            string val = decl[(colon + 1)..].Trim();
            int bytes = Encoding.UTF8.GetByteCount(val);
            if (bytes > limit)
            {
                errors.Add($"Property value exceeds {limit} bytes ({bytes}).");
            }
        }
    }

    internal static string StripComments(string css)
    {
        var sb = new StringBuilder(css.Length);
        int i = 0;
        while (i < css.Length)
        {
            char c = css[i];
            if (c == '"' || c == '\'')
            {
                char q = c;
                sb.Append(c);
                i++;
                while (i < css.Length)
                {
                    sb.Append(css[i]);
                    if (css[i] == '\\' && i + 1 < css.Length)
                    {
                        i++;
                        sb.Append(css[i]);
                    }
                    else if (css[i] == q)
                    {
                        break;
                    }
                    i++;
                }
                i++;
                continue;
            }
            if (c == '/' && i + 1 < css.Length && css[i + 1] == '*')
            {
                i += 2;
                while (i + 1 < css.Length && !(css[i] == '*' && css[i + 1] == '/')) i++;
                i += 2;
                continue;
            }
            if (c == '/' && i + 1 < css.Length && css[i + 1] == '/')
            {
                i += 2;
                while (i < css.Length && css[i] != '\n') i++;
                continue;
            }
            sb.Append(c);
            i++;
        }
        return sb.ToString();
    }
}

namespace LabPlus.Game;

public sealed record EntityTextSpan(string Name, string Class, int FirstLine, int LastLine);
public sealed record EntityTextSelection(EntityTextSpan? Span, string Status);

// Original source stays intact. Only exact, unique entityDef identifiers are
// eligible for highlighting; comments, strings and references are not declarations.
public sealed class EntityTextDocument
{
    public const int MaximumWindowLines = 1024;
    private readonly string _text;
    private readonly int[] _lines;
    private readonly Dictionary<string, List<EntityTextSpan>> _entities;
    public int LineCount => _lines.Length;
    public int EntityCount => _entities.Values.Sum(spans => spans.Count);
    public string Text => _text;

    internal IReadOnlyList<EntityTextSpan> FindDeclarations(string name) =>
        _entities.TryGetValue(name, out var matches) ? matches.AsReadOnly() : Array.Empty<EntityTextSpan>();

    public int LineAtOffset(int offset)
    {
        int index = Array.BinarySearch(_lines, Math.Clamp(offset, 0, _text.Length));
        return index < 0 ? ~index - 1 : index;
    }

    public int LineOffset(int line) => _lines[Math.Clamp(line, 0, LineCount - 1)];

    private EntityTextDocument(string text, int[] lines, Dictionary<string, List<EntityTextSpan>> entities)
    { _text = text; _lines = lines; _entities = entities; }

    public EntityTextSelection Select(string name, string className)
    {
        if (string.IsNullOrEmpty(name) || !_entities.TryGetValue(name, out var matches))
            return new(null, "No exact entityDef in this source. The entity may be spawned at runtime.");
        if (matches.Count != 1) return new(null, "Entity name is ambiguous in this source; no highlight was selected.");
        var match = matches[0];
        if (match.Class.Length == 0 || !string.Equals(match.Class, className, StringComparison.Ordinal))
            return new(null, "Entity name matched, but its class differs or is missing; no highlight was selected.");
        return new(match, $"Exact entityDef: {match.Name} · lines {match.FirstLine + 1}–{match.LastLine + 1}");
    }

    public string[] Window(int first, int count = 220)
    {
        first = Math.Clamp(first, 0, Math.Max(0, LineCount - 1));
        int length = Math.Min(Math.Clamp(count, 1, MaximumWindowLines), LineCount - first);
        var result = new string[length];
        for (int i = 0; i < length; i++)
        {
            int start = _lines[first + i], end = first + i + 1 < _lines.Length ? _lines[first + i + 1] - 1 : _text.Length;
            if (end > start && _text[end - 1] == '\r') end--;
            result[i] = _text[start..end];
        }
        return result;
    }

    // Raw subsections (for example one eventCall item) have no entityDef of
    // their own. Keep the same text/window bounds without inventing a wrapper.
    public static EntityTextDocument PlainText(string text) =>
        new(text, IndexLines(text).ToArray(), new(StringComparer.Ordinal));

    private static List<int> IndexLines(string text)
    {
        if (text.Length > LevelEntitySourceReader.MaximumBytes || text.IndexOf('\0') >= 0)
            throw new InvalidDataException("Invalid entity source size or embedded NUL.");
        var lines = new List<int> { 0 };
        for (int i = 0, start = 0; i < text.Length; i++)
        {
            if (i - start > 16384) throw new InvalidDataException("Entity source line exceeds 16384 characters.");
            if (text[i] != '\n') continue;
            lines.Add(i + 1); start = i + 1;
        }
        if (lines.Count > 1000000) throw new InvalidDataException("Entity source line limit exceeded.");
        return lines;
    }

    public static EntityTextDocument Parse(string text)
    {
        var lines = IndexLines(text);
        var entities = new Dictionary<string, List<EntityTextSpan>>(StringComparer.Ordinal);
        using var tokens = Tokens(text).GetEnumerator();
        bool Next(out Token token)
        {
            bool result = tokens.MoveNext(); token = result ? tokens.Current : default; return result;
        }
        int Line(int offset)
        {
            int index = lines.BinarySearch(offset);
            return index < 0 ? ~index - 1 : index;
        }
        int depth = 0, entityStart = -1, definitionDepth = -1;
        string name = "", className = "";
        while (Next(out var token))
        {
            if (!token.Quoted && token.Value == "entity" && depth == 0)
            {
                entityStart = token.Start;
                if (!Next(out token) || token.Value != "{" || token.Quoted) throw new InvalidDataException("Malformed entity block.");
                name = className = ""; definitionDepth = -1; depth = 1; continue;
            }
            if (!token.Quoted && token.Value == "entityDef" && depth == 1 && entityStart >= 0)
            {
                if (name.Length > 0 || !Next(out var identifier) || identifier.Value.Length == 0 || identifier.Value is "{" or "}")
                    throw new InvalidDataException("Malformed or multiple entityDef declarations.");
                name = identifier.Value;
                if (!Next(out token) || token.Quoted || token.Value != "{") throw new InvalidDataException("Missing entityDef block.");
                definitionDepth = ++depth; continue;
            }
            if (!token.Quoted && token.Value == "class" && depth == definitionDepth)
            {
                if (className.Length > 0) throw new InvalidDataException("Multiple entity class declarations.");
                if (!Next(out var equals) || equals.Value != "=" || equals.Quoted || !Next(out var value) || !value.Quoted)
                    throw new InvalidDataException("Malformed entity class.");
                className = value.Value; continue;
            }
            if (token.Quoted) continue;
            if (token.Value == "{") depth++;
            if (token.Value != "}") continue;
            if (depth == definitionDepth) definitionDepth = -1;
            if (--depth < 0) throw new InvalidDataException("Unbalanced entity source braces.");
            if (depth != 0 || entityStart < 0) continue;
            if (name.Length > 0)
            {
                if (!entities.TryGetValue(name, out var matches)) entities[name] = matches = [];
                matches.Add(new(name, className, Line(entityStart), Line(token.Start)));
            }
            entityStart = -1;
        }
        if (depth != 0 || entities.Count == 0) throw new InvalidDataException("Incomplete source or no entityDef declarations.");
        return new(text, lines.ToArray(), entities);
    }

    private readonly record struct Token(string Value, int Start, bool Quoted = false);
    private static IEnumerable<Token> Tokens(string text)
    {
        for (int i = 0; i < text.Length;)
        {
            if (char.IsWhiteSpace(text[i])) { i++; continue; }
            if (text[i] == '/' && i + 1 < text.Length && text[i + 1] == '/')
            {
                i += 2; while (i < text.Length && text[i] != '\n') i++; continue;
            }
            if (text[i] == '/' && i + 1 < text.Length && text[i + 1] == '*')
            {
                int end = text.IndexOf("*/", i + 2, StringComparison.Ordinal);
                if (end < 0) throw new InvalidDataException("Unterminated source comment.");
                i = end + 2; continue;
            }
            int start = i;
            if (text[i] == '"')
            {
                i++; var value = new System.Text.StringBuilder(); bool closed = false;
                while (i < text.Length)
                {
                    char c = text[i++];
                    if (c == '"') { closed = true; break; }
                    if (c == '\\' && i < text.Length)
                    {
                        char escaped = text[i++];
                        value.Append(escaped switch { 'n' => '\n', 'r' => '\r', 't' => '\t', _ => escaped });
                    }
                    else value.Append(c);
                }
                if (!closed) throw new InvalidDataException("Unterminated source string.");
                yield return new(value.ToString(), start, true); continue;
            }
            if (text[i] is '{' or '}' or '=' or ';') { yield return new(text[i++].ToString(), start); continue; }
            while (i < text.Length && !char.IsWhiteSpace(text[i]) && text[i] is not ('{' or '}' or '=' or ';' or '"'))
            {
                if (text[i] == '/' && i + 1 < text.Length && text[i + 1] is '/' or '*') break;
                i++;
            }
            yield return new(text[start..i], start);
        }
    }
}

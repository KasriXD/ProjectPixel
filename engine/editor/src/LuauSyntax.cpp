#include "px/editor/LuauSyntax.hpp"

#include "px/scene/ComponentInfo.hpp"
#include "px/scripting/ApiReference.hpp"
#include "px/shading/Shader.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <set>

namespace px::editor::code {

namespace {

constexpr std::array kKeywords = {"and", "break", "do", "else", "elseif", "end", "for", "function", "if", "in",
                                  "local", "not", "or", "repeat", "return", "then", "until", "while", "continue"};
constexpr std::array kConstants = {"true", "false", "nil"};
// Luau's own globals (the API's groups and globals are added from the reference).
constexpr std::array kLuauGlobals = {"self",     "math",     "string",       "table",        "vector", "pairs",
                                     "ipairs",   "tostring", "tonumber",     "type",         "typeof", "select",
                                     "error",    "assert",   "pcall",        "xpcall",       "next",   "unpack",
                                     "setmetatable", "getmetatable", "rawget", "rawset", "rawequal",
                                     "utf8",     "bit32",    "coroutine",    "buffer"};

bool isIdentStart(char c) {
    const auto u = static_cast<unsigned char>(c);
    return std::isalpha(u) != 0 || c == '_' || u >= 0x80;
}

template <std::size_t N>
bool contains(const std::array<const char*, N>& list, std::string_view word) {
    return std::any_of(list.begin(), list.end(), [&](const char* w) { return word == w; });
}

// API groups whose members are reached as Group.name ("Game", "World", ...).
const std::set<std::string, std::less<>>& apiGroups() {
    static const std::set<std::string, std::less<>> groups = [] {
        std::set<std::string, std::less<>> g;
        for (const scripting::ApiMember& m : scripting::apiReference()) {
            if (m.kind == scripting::ApiKind::Function || (m.kind == scripting::ApiKind::Property && m.group != "Entity")) {
                g.insert(std::string(m.group));
            }
        }
        return g;
    }();
    return groups;
}

bool isBuiltin(std::string_view word) {
    if (contains(kLuauGlobals, word) || apiGroups().contains(word)) return true;
    for (const scripting::ApiMember& m : scripting::apiReference()) {
        if (m.kind == scripting::ApiKind::Global && m.name == word) return true;
    }
    return false;
}

// "[[" or "[==[" at i: the number of =, or -1.
int longBracket(std::string_view s, std::size_t i) {
    if (i >= s.size() || s[i] != '[') return -1;
    std::size_t j = i + 1;
    int level = 0;
    while (j < s.size() && s[j] == '=') {
        ++level;
        ++j;
    }
    return j < s.size() && s[j] == '[' ? level : -1;
}

char previousNonSpace(std::string_view s, std::size_t before) {
    while (before > 0) {
        --before;
        if (s[before] != ' ' && s[before] != '\t') return s[before];
    }
    return 0;
}

char nextNonSpace(std::string_view s, std::size_t from) {
    while (from < s.size() && (s[from] == ' ' || s[from] == '\t')) ++from;
    return from < s.size() ? s[from] : 0;
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

} // namespace

bool isIdentifierChar(char c) {
    const auto u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == '_' || u >= 0x80;
}

bool closesBlock(std::string_view t) {
    const auto word = [&](std::string_view w) {
        return t.starts_with(w) && (t.size() == w.size() || !isIdentifierChar(t[w.size()]));
    };
    return word("end") || word("until") || word("else") || word("elseif") || t.starts_with('}') ||
           t.starts_with(')') || t.starts_with(']');
}

std::vector<Token> tokenizeLine(std::string_view s, LineState& state) {
    std::vector<Token> out;
    std::size_t i = 0;
    const std::size_t n = s.size();
    const auto push = [&](std::size_t start, std::size_t end, TokenKind kind) {
        if (end > start) out.push_back({static_cast<int>(start), static_cast<int>(end - start), kind});
    };
    if (state.longLevel >= 0) {
        // Inside a long string or comment from an earlier line.
        const std::string close = "]" + std::string(static_cast<std::size_t>(state.longLevel), '=') + "]";
        const TokenKind kind = state.longComment ? TokenKind::Comment : TokenKind::String;
        const std::size_t at = s.find(close);
        if (at == std::string_view::npos) {
            push(0, n, kind);
            return out;
        }
        i = at + close.size();
        push(0, i, kind);
        state = {};
    }
    while (i < n) {
        const char c = s[i];
        if (c == ' ' || c == '\t') {
            ++i;
            continue;
        }
        if (c == '-' && i + 1 < n && s[i + 1] == '-') {
            const int level = longBracket(s, i + 2);
            if (level >= 0) {
                const std::string close = "]" + std::string(static_cast<std::size_t>(level), '=') + "]";
                const std::size_t at = s.find(close, i + 2 + static_cast<std::size_t>(level) + 2);
                if (at == std::string_view::npos) {
                    push(i, n, TokenKind::Comment);
                    state = {level, true};
                    return out;
                }
                push(i, at + close.size(), TokenKind::Comment);
                i = at + close.size();
                continue;
            }
            push(i, n, TokenKind::Comment);
            return out;
        }
        if (c == '[') {
            const int level = longBracket(s, i);
            if (level >= 0) {
                const std::string close = "]" + std::string(static_cast<std::size_t>(level), '=') + "]";
                const std::size_t at = s.find(close, i + static_cast<std::size_t>(level) + 2);
                if (at == std::string_view::npos) {
                    push(i, n, TokenKind::String);
                    state = {level, false};
                    return out;
                }
                push(i, at + close.size(), TokenKind::String);
                i = at + close.size();
                continue;
            }
        }
        if (c == '"' || c == '\'' || c == '`') {
            std::size_t j = i + 1;
            while (j < n && s[j] != c) j += s[j] == '\\' ? 2 : 1;
            j = std::min(j + 1, n);
            push(i, j, TokenKind::String);
            i = j;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) != 0 ||
            (c == '.' && i + 1 < n && std::isdigit(static_cast<unsigned char>(s[i + 1])) != 0)) {
            std::size_t j = i;
            while (j < n && (isIdentifierChar(s[j]) || s[j] == '.')) {
                if ((s[j] == 'e' || s[j] == 'E') && j + 1 < n && (s[j + 1] == '+' || s[j + 1] == '-') &&
                    !(j > i + 1 && (s[i + 1] == 'x' || s[i + 1] == 'X'))) {
                    j += 2;
                    continue;
                }
                ++j;
            }
            push(i, j, TokenKind::Number);
            i = j;
            continue;
        }
        if (isIdentStart(c)) {
            std::size_t j = i;
            while (j < n && isIdentifierChar(s[j])) ++j;
            const std::string_view word = s.substr(i, j - i);
            TokenKind kind = TokenKind::Plain;
            const char before = previousNonSpace(s, i);
            const bool afterDot = (before == '.' && !(i >= 2 && s[i - 2] == '.')) || before == ':';
            if (contains(kKeywords, word) && !afterDot) {
                kind = TokenKind::Keyword;
            } else if (contains(kConstants, word) && !afterDot) {
                kind = TokenKind::Constant;
            } else if (nextNonSpace(s, j) == '(') {
                kind = TokenKind::Function;
            } else if (afterDot) {
                kind = TokenKind::Field;
            } else if (isBuiltin(word)) {
                kind = TokenKind::Builtin;
            }
            push(i, j, kind);
            i = j;
            continue;
        }
        // Operators: the longest that fits.
        std::size_t len = 1;
        for (const std::string_view op : {"...", "..=", "//=", "..", "==", "~=", "<=", ">=", "+=", "-=", "*=", "/=", "%=",
                                          "^=", "//", "::", "->"}) {
            if (s.substr(i, op.size()) == op) {
                len = op.size();
                break;
            }
        }
        push(i, i + len, TokenKind::Operator);
        i += len;
    }
    return out;
}

std::vector<int> indentLevels(const std::vector<std::string>& lines) {
    std::vector<int> levels(lines.size(), 0);
    // One entry per line that opened blocks still open, with how many: a line that
    // opens two ("Events.on("x", function()") indents what follows only once.
    std::vector<std::pair<std::size_t, int>> open;
    LineState state;
    for (std::size_t l = 0; l < lines.size(); ++l) {
        const LineState startState = state;
        const std::vector<Token> tokens = tokenizeLine(lines[l], state);
        int indent = static_cast<int>(open.size());
        if (startState.longLevel >= 0) {
            // Inside a long string: leave its lines as they are written.
            levels[l] = -1;
            continue;
        }
        bool leading = true;
        const auto close = [&] {
            if (!open.empty() && --open.back().second == 0) open.pop_back();
            if (leading) indent = std::min(indent, static_cast<int>(open.size()));
        };
        const auto opens = [&] {
            if (!open.empty() && open.back().first == l) {
                ++open.back().second;
            } else {
                open.push_back({l, 1});
            }
        };
        for (const Token& t : tokens) {
            const std::string_view text = std::string_view(lines[l]).substr(static_cast<std::size_t>(t.start),
                                                                             static_cast<std::size_t>(t.length));
            if (t.kind == TokenKind::Keyword) {
                if (text == "function" || text == "do" || text == "then" || text == "repeat") {
                    opens();
                    leading = false;
                } else if (text == "end" || text == "until") {
                    close();
                } else if (text == "else") {
                    close();
                    opens();
                    leading = false;
                } else if (text == "elseif") {
                    close();
                    leading = false;
                } else {
                    leading = false;
                }
            } else if (t.kind == TokenKind::Operator && (text == "{" || text == "(" || text == "[")) {
                opens();
                leading = false;
            } else if (t.kind == TokenKind::Operator && (text == "}" || text == ")" || text == "]")) {
                close();
            } else {
                leading = false;
            }
        }
        levels[l] = std::max(indent, 0);
    }
    // Lines inside long strings keep their own indentation (-1 above): use the
    // level of the line before so callers can treat them simply.
    for (std::size_t l = 0; l < levels.size(); ++l) {
        if (levels[l] < 0) {
            const auto spaces = lines[l].find_first_not_of(' ');
            levels[l] = static_cast<int>((spaces == std::string::npos ? 0 : spaces) / CodeText::kIndent.size());
        }
    }
    return levels;
}

// --- Autocomplete ---------------------------------------------------------------------------------------

CompletionSource engineCompletionSource() {
    CompletionSource source;
    for (const scene::ComponentInfo& c : scene::componentTypes()) {
        CompletionSource::Component comp{std::string(c.name), std::string(c.description), {}};
        for (const scene::FieldInfo& f : c.fields) comp.fields.push_back({std::string(f.name), std::string(f.description)});
        source.components.push_back(std::move(comp));
    }
    return source;
}

namespace {

Completion fromMember(const scripting::ApiMember& m) {
    Completion c;
    c.label = std::string(m.name);
    c.detail = std::string(m.signature);
    c.doc = std::string(m.description);
    switch (m.kind) {
        case scripting::ApiKind::Function:
        case scripting::ApiKind::Global:
        case scripting::ApiKind::Method: {
            const scripting::ApiSignature sig = scripting::parseApiSignature(m);
            const bool args = !sig.params.empty() || sig.variadic;
            c.insert = c.label + "()";
            c.cursorBack = args ? 1 : 0;
            c.kind = m.kind == scripting::ApiKind::Method ? CompletionKind::Method
                     : m.kind == scripting::ApiKind::Global ? CompletionKind::Global
                                                            : CompletionKind::Function;
            break;
        }
        case scripting::ApiKind::Property:
            c.insert = c.label;
            c.kind = CompletionKind::Property;
            break;
        case scripting::ApiKind::Event: {
            // "function Behaviour:Tick(dt: number)": the handler with its arguments' names.
            const scripting::ApiSignature sig = scripting::parseApiSignature(m);
            std::string args;
            for (const auto& p : sig.params) args += (args.empty() ? "" : ", ") + p.name;
            c.insert = c.label + "(" + args + ")";
            c.kind = CompletionKind::Event;
            break;
        }
    }
    return c;
}

Completion simple(std::string label, CompletionKind kind, std::string doc = {}) {
    Completion c;
    c.insert = label;
    c.label = std::move(label);
    c.kind = kind;
    c.doc = std::move(doc);
    return c;
}

// Members of Luau's own libraries that scripts use most.
std::vector<Completion> libraryMembers(std::string_view lib) {
    std::vector<std::string_view> names;
    if (lib == "math") {
        names = {"abs", "floor", "ceil", "sqrt", "min", "max", "random", "clamp", "sign", "round", "sin", "cos", "tan",
                 "atan2", "pi", "huge", "noise", "lerp", "fmod", "log", "exp", "pow"};
    } else if (lib == "string") {
        names = {"format", "len", "sub", "upper", "lower", "find", "gsub", "match", "gmatch", "rep", "split", "byte",
                 "char", "reverse"};
    } else if (lib == "table") {
        names = {"insert", "remove", "find", "clear", "sort", "concat", "unpack", "create", "clone", "freeze"};
    } else if (lib == "vector") {
        names = {"create", "magnitude", "normalize", "dot", "cross", "floor", "ceil", "abs", "sign", "clamp", "max",
                 "min", "zero", "one", "angle"};
    }
    std::vector<Completion> out;
    for (const std::string_view n : names) {
        Completion c = simple(std::string(n), CompletionKind::Function);
        const bool value = n == "pi" || n == "huge" || n == "zero" || n == "one";
        if (!value) {
            c.insert += "()";
            c.cursorBack = 1;
        } else {
            c.kind = CompletionKind::Property;
        }
        c.detail = std::string(lib) + "." + std::string(n);
        out.push_back(std::move(c));
    }
    return out;
}

// The names in the script's `properties = { ... }` table (reached as self.name).
std::vector<std::string> scriptProperties(const CodeText& text) {
    std::vector<std::string> out;
    int depth = -1;
    for (int l = 0; l < text.lineCount(); ++l) {
        const std::string& line = text.line(l);
        const std::size_t first = line.find_first_not_of(' ');
        if (first == std::string::npos) continue;
        const std::string_view t = std::string_view(line).substr(first);
        if (depth < 0) {
            const std::size_t at = t.find("properties");
            if (at != std::string_view::npos && t.find('{', at) != std::string_view::npos) depth = 0;
            continue;
        }
        if (t.starts_with('}')) break;
        std::size_t j = 0;
        while (j < t.size() && isIdentifierChar(t[j])) ++j;
        if (j > 0 && t.substr(j).find('=') != std::string_view::npos) out.emplace_back(t.substr(0, j));
    }
    return out;
}

int rank(const std::string& label, std::string_view word) {
    if (word.empty()) return 2;
    if (label.starts_with(word)) return label.size() == word.size() ? 4 : 3;
    const std::string l = lower(label);
    const std::string w = lower(word);
    if (l.starts_with(w)) return 2;
    if (l.find(w) != std::string::npos) return 1;
    return 0;
}

// The identifier ending just before `end` on the line ("Game" in "Game.ad").
std::string_view identifierBefore(std::string_view s, std::size_t end) {
    std::size_t start = end;
    while (start > 0 && isIdentifierChar(s[start - 1])) --start;
    return s.substr(start, end - start);
}

// The names a shader declares: "param name" and "local name".
std::vector<std::pair<std::string, bool>> shaderNames(const CodeText& text) {
    std::vector<std::pair<std::string, bool>> names; // name, is a param
    for (int l = 0; l < text.lineCount(); ++l) {
        std::string_view line = text.line(l);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.remove_prefix(1);
        for (const std::string_view lead : {std::string_view("param "), std::string_view("local ")}) {
            if (!line.starts_with(lead)) continue;
            std::size_t end = lead.size();
            while (end < line.size() && isIdentifierChar(line[end]))
                ++end;
            std::string name(line.substr(lead.size(), end - lead.size()));
            if (name.empty() || std::isdigit(static_cast<unsigned char>(name[0]))) continue;
            const bool param = lead == "param ";
            if (std::none_of(names.begin(), names.end(), [&](const auto& n) { return n.first == name; })) {
                names.emplace_back(std::move(name), param);
            }
        }
    }
    return names;
}

Completion shaderFunction(const shading::NameInfo& f) {
    Completion c = simple(std::string(f.name), CompletionKind::Function, std::string(f.description));
    c.insert = std::string(f.name) + "()";
    c.cursorBack = 1;
    c.detail = std::string(f.signature);
    return c;
}

Completion shaderValue(const shading::NameInfo& v) {
    Completion c = simple(std::string(v.name), CompletionKind::Global, std::string(v.description));
    c.detail = std::string(v.signature);
    return c;
}

LineState stateAt(const CodeText& text, int lineIndex) {
    LineState state;
    for (int l = 0; l < lineIndex; ++l) (void)tokenizeLine(text.line(l), state);
    return state;
}

} // namespace

std::vector<Completion> complete(const CodeText& text, const CompletionSource& source, Position& from) {
    const Position at = text.cursor();
    const std::string& line = text.line(at.line);
    const std::string_view before = std::string_view(line).substr(0, static_cast<std::size_t>(at.column));
    // Not in comments; in strings only where a component or field name goes.
    LineState state = stateAt(text, at.line);
    const std::vector<Token> tokens = tokenizeLine(line, state);
    const Token* inside = nullptr;
    for (const Token& t : tokens) {
        if (t.start < at.column && at.column <= t.start + t.length) inside = &t;
    }
    std::size_t wordStart = static_cast<std::size_t>(at.column);
    while (wordStart > 0 && isIdentifierChar(before[wordStart - 1])) --wordStart;
    const std::string_view word = before.substr(wordStart);
    from = {at.line, static_cast<int>(wordStart)};
    std::vector<Completion> candidates;

    if (inside != nullptr && inside->kind == TokenKind::Comment) return {};
    if (source.shader) {
        // A shader: its keywords, built-in functions and values, and its own names.
        const char sep = wordStart > 0 ? before[wordStart - 1] : 0;
        if (word.empty() || sep == '.' || (inside != nullptr && inside->kind == TokenKind::String)) return {};
        for (const std::string_view k : shading::keywords())
            candidates.push_back(simple(std::string(k), CompletionKind::Keyword));
        for (const shading::NameInfo& f : shading::builtInFunctions())
            candidates.push_back(shaderFunction(f));
        for (const shading::NameInfo& v : shading::builtInValues())
            candidates.push_back(shaderValue(v));
        for (auto& [name, param] : shaderNames(text)) {
            if (from.line == at.line && name == word) continue; // the word being typed
            candidates.push_back(simple(name, param ? CompletionKind::Property : CompletionKind::Variable,
                                        param ? "A param of this shader: each sprite can set it." : ""));
        }
    } else if (inside != nullptr && inside->kind == TokenKind::String) {
        const std::size_t quote = static_cast<std::size_t>(inside->start);
        // require("|: the module scripts (their names may have spaces).
        {
            std::size_t p = quote;
            while (p > 0 && before[p - 1] == ' ') --p;
            if (p > 0 && before[p - 1] == '(' && identifierBefore(before, p - 1) == "require") {
                const std::string_view typed = before.substr(quote + 1);
                from = {at.line, static_cast<int>(quote + 1)};
                for (const std::string& name : source.modules) {
                    if (rank(name, typed) == 0) continue;
                    Completion item = simple(name, CompletionKind::Variable, "A module script of this scene.");
                    item.detail = "require(\"" + name + "\")";
                    candidates.push_back(std::move(item));
                }
                std::stable_sort(candidates.begin(), candidates.end(), [&](const Completion& a, const Completion& b) {
                    return rank(a.label, typed) > rank(b.label, typed);
                });
                return candidates;
            }
        }
        if (wordStart != quote + 1) return {}; // only a name right after the opening quote
        // entity:get("Sprite", "|  -> fields of Sprite; entity:get("|  -> components.
        const std::string_view call = before.substr(0, quote);
        std::size_t p = call.size();
        while (p > 0 && call[p - 1] == ' ') --p;
        if (p > 0 && call[p - 1] == ',') {
            // The second argument: the field of the component named first.
            const std::size_t open = call.rfind('(');
            if (open == std::string_view::npos) return {};
            const std::string_view args = call.substr(open + 1);
            const std::size_t q1 = args.find_first_of("\"'");
            const std::size_t q2 = q1 == std::string_view::npos ? q1 : args.find(args[q1], q1 + 1);
            const std::string_view method = identifierBefore(call, open);
            if (q2 == std::string_view::npos || (method != "get" && method != "set")) return {};
            const std::string_view component = args.substr(q1 + 1, q2 - q1 - 1);
            for (const auto& c : source.components) {
                if (c.name != component) continue;
                for (const auto& f : c.fields) {
                    Completion item = simple(f.name, CompletionKind::Field, f.doc);
                    item.detail = c.name + "." + f.name;
                    candidates.push_back(std::move(item));
                }
            }
        } else if (p > 0 && call[p - 1] == '(') {
            const std::string_view method = identifierBefore(call, p - 1);
            if (method != "get" && method != "set" && method != "hasComponent" && method != "addComponent" &&
                method != "removeComponent") {
                return {};
            }
            for (const auto& c : source.components) {
                Completion item = simple(c.name, CompletionKind::Component, c.doc);
                item.detail = "Component";
                candidates.push_back(std::move(item));
            }
        } else {
            return {};
        }
    } else {
        const char sep = wordStart > 0 ? before[wordStart - 1] : 0;
        const bool dot = sep == '.' && !(wordStart >= 2 && before[wordStart - 2] == '.');
        if (dot || sep == ':') {
            const std::string_view base = identifierBefore(before, wordStart - 1);
            const std::string_view lineStart = std::string_view(line).substr(line.find_first_not_of(' ') == std::string::npos
                                                                                  ? 0
                                                                                  : line.find_first_not_of(' '));
            if (sep == ':' && lineStart.starts_with("function ")) {
                // function MyBehaviour:| -> the events a behaviour can handle.
                for (const scripting::ApiMember& m : scripting::apiReference()) {
                    if (m.kind == scripting::ApiKind::Event) candidates.push_back(fromMember(m));
                }
            } else if (sep == ':') {
                for (const scripting::ApiMember& m : scripting::apiReference()) {
                    if (m.kind == scripting::ApiKind::Method) candidates.push_back(fromMember(m));
                }
            } else if (apiGroups().contains(base)) {
                for (const scripting::ApiMember& m : scripting::apiReference()) {
                    if (m.group == base && (m.kind == scripting::ApiKind::Function || m.kind == scripting::ApiKind::Property)) {
                        candidates.push_back(fromMember(m));
                    }
                }
            } else if (base == "self") {
                for (const std::string& p : scriptProperties(text)) {
                    candidates.push_back(simple(p, CompletionKind::Property, "A property of this script (properties = {...})"));
                }
                Completion e = simple("entity", CompletionKind::Property, "The entity this script is attached to.");
                e.detail = "self.entity: Entity";
                candidates.push_back(std::move(e));
            } else if (base == "math" || base == "string" || base == "table" || base == "vector") {
                candidates = libraryMembers(base);
            } else if (!base.empty()) {
                for (const scripting::ApiMember& m : scripting::apiReference()) {
                    if (m.group == "Entity" && m.kind == scripting::ApiKind::Property) candidates.push_back(fromMember(m));
                }
            }
        } else {
            if (word.empty()) return {}; // nothing typed yet: no list
            for (const char* k : kKeywords) candidates.push_back(simple(k, CompletionKind::Keyword));
            for (const char* k : kConstants) candidates.push_back(simple(k, CompletionKind::Keyword));
            for (const char* g : kLuauGlobals) candidates.push_back(simple(g, CompletionKind::Global));
            for (const std::string& g : apiGroups()) {
                Completion c = simple(g, CompletionKind::Group);
                c.detail = "API: " + g;
                candidates.push_back(std::move(c));
            }
            for (const scripting::ApiMember& m : scripting::apiReference()) {
                if (m.kind == scripting::ApiKind::Global) candidates.push_back(fromMember(m));
            }
            // Names used in this script.
            std::set<std::string, std::less<>> seen;
            for (const auto& c : candidates) seen.insert(c.label);
            LineState s;
            for (int l = 0; l < text.lineCount(); ++l) {
                for (const Token& t : tokenizeLine(text.line(l), s)) {
                    if (t.kind != TokenKind::Plain && t.kind != TokenKind::Function) continue;
                    if (l == at.line && t.start == static_cast<int>(wordStart)) continue; // the word being typed
                    std::string name = text.line(l).substr(static_cast<std::size_t>(t.start), static_cast<std::size_t>(t.length));
                    if (name.size() < 2 || seen.contains(name)) continue;
                    seen.insert(name);
                    candidates.push_back(simple(std::move(name), CompletionKind::Variable));
                }
            }
        }
    }
    // Best first: what starts with the word (same case first), then what contains it.
    std::vector<std::pair<int, Completion>> ranked;
    for (Completion& c : candidates) {
        const int r = rank(c.label, word);
        if (r > 0 && !(r == 4 && word.size() == c.label.size() && c.kind == CompletionKind::Variable)) {
            ranked.push_back({r, std::move(c)});
        }
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first > b.first;
        return a.second.label < b.second.label;
    });
    std::vector<Completion> out;
    for (auto& [r, c] : ranked) {
        if (out.size() >= 60) break;
        out.push_back(std::move(c));
    }
    return out;
}

Completion describeAt(const CodeText& text, Position at, bool shader) {
    const auto [a, b] = text.wordAt(at);
    if (a == b) return {};
    const std::string& line = text.line(a.line);
    const std::string word = line.substr(static_cast<std::size_t>(a.column), static_cast<std::size_t>(b.column - a.column));
    const char sep = a.column > 0 ? line[static_cast<std::size_t>(a.column - 1)] : 0;
    if (shader) {
        if (sep == '.') return {}; // a part of a vector: .x, .rgb, ...
        for (const shading::NameInfo& f : shading::builtInFunctions()) {
            if (f.name == word) return shaderFunction(f);
        }
        for (const shading::NameInfo& v : shading::builtInValues()) {
            if (v.name == word) return shaderValue(v);
        }
        for (const auto& [name, param] : shaderNames(text)) {
            if (name == word && param) {
                Completion c = simple(name, CompletionKind::Property,
                                      "A param of this shader: each sprite can set it "
                                      "(Properties, under Sprite; or from a script with "
                                      "entity:setShaderParam).");
                c.detail = "param " + name;
                return c;
            }
        }
        return {};
    }
    const std::string_view base = sep == '.' || sep == ':' ? identifierBefore(line, static_cast<std::size_t>(a.column - 1))
                                                           : std::string_view();
    for (const scripting::ApiMember& m : scripting::apiReference()) {
        if (m.name != word) continue;
        if (sep == ':' && (m.kind == scripting::ApiKind::Method || m.kind == scripting::ApiKind::Event)) return fromMember(m);
        if (sep == '.' && m.group == base) return fromMember(m);
        if (sep == '.' && !apiGroups().contains(base) && base != "self" && m.group == "Entity" &&
            m.kind == scripting::ApiKind::Property) {
            return fromMember(m);
        }
        if (sep != '.' && sep != ':' && m.kind == scripting::ApiKind::Global) return fromMember(m);
    }
    if (sep != '.' && sep != ':' && apiGroups().contains(word)) {
        std::size_t count = 0;
        for (const scripting::ApiMember& m : scripting::apiReference()) count += m.group == word ? 1 : 0;
        Completion c = simple(word, CompletionKind::Group, "Part of the scripting API: " + std::to_string(count) +
                                                               " functions and values. Type " + word + ". to see them.");
        c.detail = word;
        return c;
    }
    return {};
}

namespace {
std::string_view trimmed(std::string_view s) {
    const std::size_t a = s.find_first_not_of(" \t");
    if (a == std::string_view::npos) return {};
    const std::size_t b = s.find_last_not_of(" \t\r");
    return s.substr(a, b - a + 1);
}
} // namespace

std::string behaviourName(const CodeText& text) {
    const auto identifierAfter = [](std::string_view t, std::size_t at) {
        while (at < t.size() && t[at] == ' ') ++at;
        std::size_t end = at;
        while (end < t.size() && isIdentifierChar(t[end])) ++end;
        return std::string(t.substr(at, end - at));
    };
    for (int i = text.lineCount() - 1; i >= 0; --i) {
        const std::string_view t = trimmed(text.line(i));
        if (t.starts_with("return ")) {
            const std::string name = identifierAfter(t, 7);
            if (!name.empty() && !std::isdigit(static_cast<unsigned char>(name[0])) && t == "return " + name) return name;
        }
    }
    for (int i = 0; i < text.lineCount(); ++i) {
        const std::string_view t = trimmed(text.line(i));
        if (!t.starts_with("local ")) continue;
        const std::string name = identifierAfter(t, 6);
        std::size_t at = t.find('=', 6);
        if (name.empty() || at == std::string_view::npos) continue;
        ++at;
        while (at < t.size() && t[at] == ' ') ++at;
        if (at < t.size() && t[at] == '{') return name;
    }
    return "Behaviour";
}

Completion apiSnippet(const scripting::ApiMember& member, std::string_view behaviour) {
    Completion c = fromMember(member);
    const std::string group(member.group);
    switch (member.kind) {
        case scripting::ApiKind::Function: c.insert = group + "." + c.insert; break;
        case scripting::ApiKind::Global: break;
        case scripting::ApiKind::Method: c.insert = "self.entity:" + c.insert; break;
        case scripting::ApiKind::Property:
            c.insert = (member.group == "Entity" ? std::string("self.entity.") : group + ".") + c.insert;
            break;
        case scripting::ApiKind::Event:
            // A whole handler, the cursor on its empty middle line.
            c.insert = std::format("function {}:{}\n{}\nend\n", behaviour, c.insert, CodeText::kIndent);
            c.cursorBack = 5;
            break;
    }
    return c;
}

int errorLineFor(std::string_view message, std::string_view path) {
    if (path.empty()) return 0;
    for (std::size_t at = message.find(path); at != std::string_view::npos; at = message.find(path, at + 1)) {
        std::size_t p = at + path.size();
        if (p >= message.size() || message[p] != ':') continue;
        int line = 0;
        bool digits = false;
        for (++p; p < message.size() && message[p] >= '0' && message[p] <= '9'; ++p) {
            line = line * 10 + (message[p] - '0');
            digits = true;
        }
        if (digits && line > 0) return line;
    }
    return 0;
}

} // namespace px::editor::code

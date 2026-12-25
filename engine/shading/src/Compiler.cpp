// The shader language's compiler (docs/shaders.md): text -> tokens -> a tree
// -> steps for the shader machine. Problems are reported with their line, in
// words a beginner can act on. No exceptions: the first problem is kept and
// everything after it stops.
#include "px/shading/Shader.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <map>
#include <memory>
#include <string>

namespace px::shading {

namespace {

constexpr std::array<std::string_view, 44> kOpNames{
    "Mov",   "Add",       "Sub",   "Mul",        "Div",    "Mod",  "Pow",  "Min",  "Max",    "Atan2",  "Step",
    "Less",  "LessEqual", "Equal", "NotEqual",   "And",    "Or",   "Not",  "Neg",  "Abs",    "Floor",  "Ceil",
    "Fract", "Round",     "Sign",  "Sqrt",       "Exp",    "Log",  "Sin",  "Cos",  "Tan",    "Asin",   "Acos",
    "Atan",  "Mix",       "Clamp", "Smoothstep", "Select", "Dot2", "Dot3", "Dot4", "Sample", "Random", "Noise"};
static_assert(kOpNames.size() == static_cast<std::size_t>(Op::Count));

constexpr std::array<std::string_view, 18> kKeywords{"param", "margin", "local", "if",   "then", "elseif",
                                                     "else",  "end",    "for",   "do",   "and",  "or",
                                                     "not",   "true",   "false", "from", "to",   "function"};

constexpr NameInfo kValues[] = {
    {"color", "color",
     "The colour of this pixel (red, green, blue, see-through-ness, each 0 to 1). It starts as "
     "the picture's own colour; what it holds at the end is drawn."},
    {"uv", "uv",
     "Where this pixel is in the sprite's frame: 0 to 1 across (x) and down (y). Below 0 or above 1 in "
     "the margin."},
    {"pixel", "pixel",
     "Where this pixel is in picture pixels, from the frame's top left (the middle of the first "
     "pixel is 0.5, 0.5)."},
    {"size", "size", "The frame's size in picture pixels."},
    {"texel", "texel", "One picture pixel in uv units (1 / size): add it to uv to read the next pixel."},
    {"time", "time", "Seconds the game has been running on this screen (for effects that move)."},
    {"pi", "pi", "3.14159..., half a turn in radians."},
};

constexpr NameInfo kFunctions[] = {
    {"sample", "sample(uv)", "The picture's colour at uv (0 to 1 across the frame); transparent outside the frame."},
    {"vec2", "vec2(x, y)", "Two numbers together. vec2(n) repeats one number."},
    {"vec3", "vec3(x, y, z)", "Three numbers together (a colour without see-through-ness)."},
    {"vec4", "vec4(r, g, b, a)", "Four numbers together: a colour. vec4(rgb, a) adds see-through-ness to three."},
    {"abs", "abs(x)", "x without its minus sign."},
    {"floor", "floor(x)", "x rounded down to a whole number."},
    {"ceil", "ceil(x)", "x rounded up to a whole number."},
    {"fract", "fract(x)", "The part of x after the point (x - floor(x))."},
    {"round", "round(x)", "x rounded to the nearest whole number."},
    {"sign", "sign(x)", "-1, 0 or 1: whether x is below, at or above 0."},
    {"sqrt", "sqrt(x)", "The square root of x (0 for numbers below 0)."},
    {"exp", "exp(x)", "e to the power of x."},
    {"log", "log(x)", "The natural logarithm of x (0 for 0 and below)."},
    {"sin", "sin(x)", "The sine of an angle in radians: goes smoothly from -1 to 1 and back."},
    {"cos", "cos(x)", "The cosine of an angle in radians."},
    {"tan", "tan(x)", "The tangent of an angle in radians."},
    {"asin", "asin(x)", "The angle whose sine is x."},
    {"acos", "acos(x)", "The angle whose cosine is x."},
    {"atan", "atan(y, x)", "The angle of the direction (x, y), or with one value the angle whose tangent it is."},
    {"min", "min(a, b)", "The smaller of a and b."},
    {"max", "max(a, b)", "The larger of a and b."},
    {"pow", "pow(x, y)", "x to the power of y (also written x ^ y); 0 when x is 0 or below."},
    {"mod", "mod(x, y)", "What is left after dividing x by y, always between 0 and y (also written x % y)."},
    {"step", "step(edge, x)", "0 when x is below edge, else 1."},
    {"mix", "mix(a, b, amount)", "Between a and b: a at amount 0, b at amount 1."},
    {"clamp", "clamp(x, low, high)", "x kept between low and high."},
    {"smoothstep", "smoothstep(low, high, x)", "0 below low, 1 above high, and a smooth curve between."},
    {"length", "length(v)", "How long a vector is."},
    {"distance", "distance(a, b)", "How far apart two points are."},
    {"dot", "dot(a, b)", "The dot product of two vectors."},
    {"normalize", "normalize(v)", "The vector made 1 long (the same direction)."},
    {"luminance", "luminance(c)", "How bright a colour looks, 0 to 1."},
    {"random", "random(p)", "A random number from 0 to 1 that is always the same for the same whole numbers in p."},
    {"noise", "noise(p)", "Smooth random hills from 0 to 1: random() at whole numbers, blended between."},
};

std::string typeName(int width) {
    switch (width) {
    case 1: return "a number";
    case 2: return "a vec2";
    case 3: return "a vec3";
    default: break;
    }
    return "a vec4 (a colour)";
}

int editDistance(std::string_view a, std::string_view b) {
    std::vector<int> row(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j)
        row[j] = static_cast<int>(j);
    for (std::size_t i = 1; i <= a.size(); ++i) {
        int diagonal = row[0];
        row[0] = static_cast<int>(i);
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const int up = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diagonal = up;
        }
    }
    return row[b.size()];
}

bool isKeyword(std::string_view name) { return std::find(kKeywords.begin(), kKeywords.end(), name) != kKeywords.end(); }

bool isValueName(std::string_view name) {
    for (const NameInfo& v : kValues) {
        if (v.name == name) return true;
    }
    return false;
}

bool isFunctionName(std::string_view name) {
    for (const NameInfo& f : kFunctions) {
        if (f.name == name) return true;
    }
    return name == "atan2";
}

std::uint32_t floatBits(float v) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof bits);
    return bits;
}

float keepValue(float v) {
    v = std::clamp(v, -kLargest, kLargest);
    return std::fabs(v) < kSmallest ? 0.0f : v;
}

// --- Tokens ---

struct Token {
    enum class Kind : std::uint8_t { End, Name, Number, Color, Punct };
    Kind kind = Kind::End;
    std::string_view text;
    float number = 0.0f;
    std::array<float, 4> color{};
    int line = 1;
    int column = 1;
};

// --- The tree ---

struct Expr {
    enum class Kind : std::uint8_t { Number, Color, Name, Unary, Binary, Call, Swizzle };
    Kind kind = Kind::Number;
    int line = 0;
    int column = 0;
    float number = 0.0f;
    std::array<float, 4> color{};
    std::string_view text; // name, operator, function or swizzle letters
    std::vector<std::unique_ptr<Expr>> args;
};

struct Stmt {
    enum class Kind : std::uint8_t { Param, Margin, Local, Assign, If, For };
    Kind kind = Kind::Local;
    int line = 0;
    int column = 0;
    std::string_view name;
    std::string_view swizzle;
    int nameColumn = 0;
    std::unique_ptr<Expr> a, b, c;
    std::vector<std::unique_ptr<Stmt>> body, otherwise;
};

// --- Values while compiling ---

struct Value {
    int width = 1;
    bool constant = false;
    std::array<float, 4> k{}; // a constant's lanes
    std::uint32_t source = 0; // register or param when not constant
    std::array<std::uint8_t, 4> lanes{0, 1, 2, 3};
    int temp = -1;       // a register this value owns, freed once it is used
    int producedBy = -1; // the step that wrote `temp` (lanes 0..width-1, in order)
};

struct Var {
    std::string name;
    int reg = -1;
    int width = 1;
    int depth = 0; // the scope it was made in
    bool loopCounter = false;
    float counter = 0.0f; // a loop counter's value
};

struct Branch {
    std::size_t scopeDepth = 0;   // scopes before the branch's own
    std::map<int, int> overrides; // variable -> its register inside the branch
};

constexpr int kMaxNesting = 64;
constexpr std::size_t kMaxWork = 200000;
constexpr std::size_t kMaxCodeWhileCompiling = 4096;

class Compiler {
public:
    explicit Compiler(std::string_view source) : m_source(source) {}

    CompileResult run();

private:
    // --- Problems ---
    void fail(int line, int column, std::string message) {
        if (m_failed) return;
        m_failed = true;
        m_error.line = line;
        m_error.column = column;
        m_error.message = std::move(message);
    }
    void fail(const Token& t, std::string message) { fail(t.line, t.column, std::move(message)); }
    void fail(const Expr& e, std::string message) { fail(e.line, e.column, std::move(message)); }

    // --- Tokens ---
    void lex();
    [[nodiscard]] const Token& peek(std::size_t ahead = 0) const {
        const std::size_t i = std::min(m_pos + ahead, m_tokens.size() - 1);
        return m_tokens[i];
    }
    const Token& next() {
        const Token& t = peek();
        if (m_pos + 1 < m_tokens.size()) ++m_pos;
        return t;
    }
    [[nodiscard]] bool isPunct(std::string_view p, std::size_t ahead = 0) const {
        const Token& t = peek(ahead);
        return t.kind == Token::Kind::Punct && t.text == p;
    }
    [[nodiscard]] bool isWord(std::string_view w, std::size_t ahead = 0) const {
        const Token& t = peek(ahead);
        return t.kind == Token::Kind::Name && t.text == w;
    }
    bool expectPunct(std::string_view p, std::string_view what) {
        if (isPunct(p)) {
            next();
            return true;
        }
        fail(peek(), std::format("expected '{}' {}", p, what));
        return false;
    }
    bool expectWord(std::string_view w, std::string_view what) {
        if (isWord(w)) {
            next();
            return true;
        }
        fail(peek(), std::format("expected '{}' {}", w, what));
        return false;
    }
    [[nodiscard]] std::string describe(const Token& t) const {
        switch (t.kind) {
        case Token::Kind::End: return "the end of the shader";
        case Token::Kind::Number:
        case Token::Kind::Color:
        case Token::Kind::Name:
        case Token::Kind::Punct: break;
        }
        return std::format("'{}'", t.text);
    }

    // --- Parsing ---
    std::vector<std::unique_ptr<Stmt>> parseBlock(int depth);
    std::unique_ptr<Stmt> parseStatement(int depth);
    std::unique_ptr<Expr> parseExpr(int depth) { return parseOr(depth + 1); }
    std::unique_ptr<Expr> parseOr(int depth);
    std::unique_ptr<Expr> parseAnd(int depth);
    std::unique_ptr<Expr> parseCompare(int depth);
    std::unique_ptr<Expr> parseAdd(int depth);
    std::unique_ptr<Expr> parseMul(int depth);
    std::unique_ptr<Expr> parseUnary(int depth);
    std::unique_ptr<Expr> parsePower(int depth);
    std::unique_ptr<Expr> parsePostfix(int depth);
    std::unique_ptr<Expr> parsePrimary(int depth);
    std::unique_ptr<Expr> binary(std::unique_ptr<Expr> left, const Token& op, std::unique_ptr<Expr> right) {
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::Binary;
        e->line = op.line;
        e->column = op.column;
        e->text = op.text;
        e->args.push_back(std::move(left));
        e->args.push_back(std::move(right));
        return e;
    }
    bool tooDeep(int depth) {
        if (depth <= kMaxNesting) return false;
        fail(peek(), "this is nested too deeply (too many brackets or blocks inside each other)");
        return true;
    }

    // --- Code ---
    void compileBlock(const std::vector<std::unique_ptr<Stmt>>& block);
    void compileStatement(const Stmt& s);
    void compileParam(const Stmt& s);
    void compileMargin(const Stmt& s);
    void compileLocal(const Stmt& s);
    void compileAssign(const Stmt& s);
    void compileIf(const Stmt& s);
    void compileFor(const Stmt& s);
    Value expr(const Expr& e);
    Value call(const Expr& e);
    Value name(const Expr& e);
    Value fixedNumber(const Expr& e, std::string_view what);

    [[nodiscard]] static Value constant(std::array<float, 4> k, int width) {
        Value v;
        v.constant = true;
        v.width = width;
        for (int i = width; i < 4; ++i)
            k[static_cast<std::size_t>(i)] = k[0];
        v.k = k;
        return v;
    }
    [[nodiscard]] static Value scalar(float x) { return constant({x, x, x, x}, 1); }
    [[nodiscard]] static Value inRegister(int reg, int width) {
        Value v;
        v.width = width;
        v.source = static_cast<std::uint32_t>(reg);
        return v;
    }
    [[nodiscard]] static Value broadcast(Value v, int width) {
        for (std::size_t i = 1; i < 4; ++i) {
            v.lanes[i] = v.lanes[0];
            v.k[i] = v.k[0];
        }
        v.width = width;
        v.producedBy = -1;
        return v;
    }
    [[nodiscard]] static Value swizzled(Value v, const std::array<int, 4>& pick, int count) {
        const std::array<std::uint8_t, 4> lanes = v.lanes;
        const std::array<float, 4> k = v.k;
        for (int i = 0; i < 4; ++i) {
            const auto from = static_cast<std::size_t>(pick[static_cast<std::size_t>(i < count ? i : 0)]);
            v.lanes[static_cast<std::size_t>(i)] = lanes[from];
            v.k[static_cast<std::size_t>(i)] = k[from];
        }
        v.width = count;
        v.producedBy = -1;
        return v;
    }
    // The same value read into lanes offset.. (for building vectors).
    [[nodiscard]] static Value shifted(Value v, int offset) {
        const std::array<std::uint8_t, 4> lanes = v.lanes;
        const std::array<float, 4> k = v.k;
        for (int i = 0; i < 4; ++i) {
            const int from = std::clamp(i - offset, 0, v.width - 1);
            v.lanes[static_cast<std::size_t>(i)] = lanes[static_cast<std::size_t>(from)];
            v.k[static_cast<std::size_t>(i)] = k[static_cast<std::size_t>(from)];
        }
        v.producedBy = -1;
        return v;
    }
    // Makes a and b the same size (a single number repeats), or reports why not.
    bool unify(Value& a, Value& b, const Expr& where, std::string_view what);

    int allocRegister(int line, int column) {
        for (int r = kFirstFreeRegister; r < kRegisters; ++r) {
            if (!m_used[static_cast<std::size_t>(r)]) {
                m_used[static_cast<std::size_t>(r)] = true;
                return r;
            }
        }
        fail(line, column,
             std::format("too many values at once: a shader can keep at most {} (local values and the workings "
                         "of a long sum); use fewer locals",
                         kRegisters - kFirstFreeRegister));
        return kFirstFreeRegister;
    }
    void release(const Value& v) {
        if (v.temp >= kFirstFreeRegister) m_used[static_cast<std::size_t>(v.temp)] = false;
    }
    std::uint32_t operand(const Value& v, unsigned need);
    int pushStep(Op op, int dst, unsigned mask, const Value& a, const Value* b, const Value* c, unsigned need);
    // One step on lanes 0..width-1 into a new (or reused) register; worked
    // out now when every input is a fixed number.
    Value emit(Op op, int width, const Value& a, const Value* b = nullptr, const Value* c = nullptr, int line = 0,
               int column = 0);
    // A value that is in a register of its own (for conditions kept over two branches).
    Value owned(Value v, int line, int column);

    // --- Variables ---
    [[nodiscard]] int findVar(std::string_view n) const {
        for (auto scope = m_scopes.rbegin(); scope != m_scopes.rend(); ++scope) {
            for (auto it = scope->rbegin(); it != scope->rend(); ++it) {
                if (m_vars[static_cast<std::size_t>(*it)].name == n) return *it;
            }
        }
        return -1;
    }
    [[nodiscard]] int currentRegister(int id) const {
        for (auto b = m_branches.rbegin(); b != m_branches.rend(); ++b) {
            if (const auto it = b->overrides.find(id); it != b->overrides.end()) return it->second;
        }
        return m_vars[static_cast<std::size_t>(id)].reg;
    }
    // The register a write to variable `id` goes to: inside an if, a copy of
    // its own (chosen between when the if ends), copied first unless the
    // write covers every lane.
    int writableRegister(int id, bool whole, int line, int column);
    int declare(std::string name, int reg, int width) {
        Var v;
        v.name = std::move(name);
        v.reg = reg;
        v.width = width;
        v.depth = static_cast<int>(m_scopes.size()) - 1;
        m_vars.push_back(std::move(v));
        const int id = static_cast<int>(m_vars.size()) - 1;
        m_scopes.back().push_back(id);
        return id;
    }
    void pushScope() { m_scopes.emplace_back(); }
    void popScope() {
        for (const int id : m_scopes.back()) {
            const Var& v = m_vars[static_cast<std::size_t>(id)];
            if (!v.loopCounter && v.reg >= kFirstFreeRegister) m_used[static_cast<std::size_t>(v.reg)] = false;
        }
        m_scopes.pop_back();
    }
    [[nodiscard]] std::string suggestion(std::string_view n) const;
    bool checkNewName(std::string_view n, int line, int column, std::string_view what);

    struct Snapshot {
        std::size_t code = 0;
        std::vector<std::array<float, 4>> constants;
        std::vector<int> used;
        std::array<bool, kRegisters> regs{};
        bool usesTime = false;
    };
    [[nodiscard]] Snapshot snapshot() const {
        Snapshot s;
        s.code = m_code.size();
        s.constants = m_constants;
        s.used.assign(m_constantUsed.begin(), m_constantUsed.end());
        s.regs = m_used;
        s.usesTime = m_usesTime;
        return s;
    }
    void restore(const Snapshot& s) {
        m_code.resize(s.code);
        m_constants = s.constants;
        m_constantUsed = s.used;
        m_used = s.regs;
        m_usesTime = s.usesTime;
    }

    std::string_view m_source;
    std::vector<Token> m_tokens;
    std::size_t m_pos = 0;
    bool m_failed = false;
    CompileError m_error;
    std::size_t m_work = 0;
    int m_nesting = 0; // inside if or for

    std::vector<Instruction> m_code;
    std::vector<std::array<float, 4>> m_constants;
    std::vector<int> m_constantUsed; // lanes used in each group
    std::array<bool, kRegisters> m_used{};
    std::vector<Var> m_vars;
    std::vector<std::vector<int>> m_scopes;
    std::vector<Branch> m_branches;
    std::vector<Param> m_params;
    std::vector<int> m_slotUsed;
    bool m_marginSet = false;
    int m_margin = 0;
    bool m_usesTime = false;
};

// --- Lexing ---

void Compiler::lex() {
    const std::string_view s = m_source;
    std::size_t i = 0;
    int line = 1;
    std::size_t lineStart = 0;
    const auto column = [&](std::size_t at) { return static_cast<int>(at - lineStart) + 1; };
    while (i < s.size() && !m_failed) {
        const char ch = s[i];
        if (ch == '\n') {
            ++line;
            ++i;
            lineStart = i;
            continue;
        }
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == ';') {
            ++i;
            continue;
        }
        if (ch == '-' && i + 1 < s.size() && s[i + 1] == '-') {
            // A comment: to the end of the line, or --[[ ... ]] over several.
            if (s.substr(i + 2, 2) == "[[") {
                const std::size_t close = s.find("]]", i + 4);
                const std::size_t stop = close == std::string_view::npos ? s.size() : close + 2;
                for (std::size_t j = i; j < stop; ++j) {
                    if (s[j] == '\n') {
                        ++line;
                        lineStart = j + 1;
                    }
                }
                i = stop;
                continue;
            }
            while (i < s.size() && s[i] != '\n')
                ++i;
            continue;
        }
        Token t;
        t.line = line;
        t.column = column(i);
        const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
        const auto isNameStart = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
        if (isDigit(ch) || (ch == '.' && i + 1 < s.size() && isDigit(s[i + 1]))) {
            std::size_t j = i;
            while (j < s.size() && isDigit(s[j]))
                ++j;
            if (j < s.size() && s[j] == '.') {
                ++j;
                while (j < s.size() && isDigit(s[j]))
                    ++j;
            }
            if (j < s.size() && (s[j] == 'e' || s[j] == 'E')) {
                std::size_t k = j + 1;
                if (k < s.size() && (s[k] == '+' || s[k] == '-')) ++k;
                if (k < s.size() && isDigit(s[k])) {
                    while (k < s.size() && isDigit(s[k]))
                        ++k;
                    j = k;
                }
            }
            t.kind = Token::Kind::Number;
            t.text = s.substr(i, j - i);
            const std::string copy(t.text);
            const double value = std::strtod(copy.c_str(), nullptr);
            if (!(value <= 1e18)) {
                fail(t, std::format("the number {} is too big (at most 1e18)", t.text));
                return;
            }
            t.number = static_cast<float>(value);
            i = j;
            m_tokens.push_back(t);
            continue;
        }
        if (isNameStart(ch)) {
            std::size_t j = i;
            while (j < s.size() && (isNameStart(s[j]) || isDigit(s[j])))
                ++j;
            t.kind = Token::Kind::Name;
            t.text = s.substr(i, j - i);
            if (t.text.size() > static_cast<std::size_t>(kMaxNameLength)) {
                fail(t, std::format("the name '{}...' is too long (at most {} letters)", t.text.substr(0, 12),
                                    kMaxNameLength));
                return;
            }
            i = j;
            m_tokens.push_back(t);
            continue;
        }
        if (ch == '#') {
            std::size_t j = i + 1;
            const auto hexValue = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            while (j < s.size() && hexValue(s[j]) >= 0)
                ++j;
            const std::size_t digits = j - i - 1;
            if ((digits != 6 && digits != 8) || (j < s.size() && (isNameStart(s[j])))) {
                fail(t, "a colour is written # and 6 or 8 hexadecimal digits, like #ff8800 or #ff880080");
                return;
            }
            t.kind = Token::Kind::Color;
            t.text = s.substr(i, j - i);
            t.color = {0.0f, 0.0f, 0.0f, 1.0f};
            for (std::size_t c = 0; c < digits / 2; ++c) {
                const int v = hexValue(s[i + 1 + c * 2]) * 16 + hexValue(s[i + 2 + c * 2]);
                t.color[c] = static_cast<float>(v) / 255.0f;
            }
            i = j;
            m_tokens.push_back(t);
            continue;
        }
        static constexpr std::string_view kTwo[] = {"<=", ">=", "==", "~=", "!="};
        bool matched = false;
        for (const std::string_view p : kTwo) {
            if (s.substr(i, 2) == p) {
                t.kind = Token::Kind::Punct;
                t.text = s.substr(i, 2);
                i += 2;
                matched = true;
                break;
            }
        }
        if (!matched) {
            static constexpr std::string_view kOne = "+-*/%^(),.=<>";
            if (kOne.find(ch) == std::string_view::npos) {
                const unsigned char u = static_cast<unsigned char>(ch);
                if (u >= 0x80) {
                    fail(t, "only plain letters, digits and signs can be used outside comments");
                } else if (ch == '{' || ch == '[' || ch == '"' || ch == '\'') {
                    fail(t, std::format("'{}' is not part of the shader language (there are no tables or text)", ch));
                } else {
                    fail(t, std::format("unexpected sign '{}'", ch));
                }
                return;
            }
            t.kind = Token::Kind::Punct;
            t.text = s.substr(i, 1);
            ++i;
        }
        m_tokens.push_back(t);
    }
    Token end;
    end.line = line;
    end.column = column(std::min(i, s.size()));
    m_tokens.push_back(end);
}

// --- Parsing ---

std::vector<std::unique_ptr<Stmt>> Compiler::parseBlock(int depth) {
    std::vector<std::unique_ptr<Stmt>> block;
    if (tooDeep(depth)) return block;
    while (!m_failed) {
        const Token& t = peek();
        if (t.kind == Token::Kind::End) break;
        if (isWord("end") || isWord("else") || isWord("elseif")) break;
        const std::size_t before = m_pos;
        auto s = parseStatement(depth);
        if (s) block.push_back(std::move(s));
        if (m_pos == before && !m_failed) fail(peek(), std::format("unexpected {}", describe(peek())));
    }
    return block;
}

std::unique_ptr<Stmt> Compiler::parseStatement(int depth) {
    const Token& t = peek();
    auto s = std::make_unique<Stmt>();
    s->line = t.line;
    s->column = t.column;
    if (t.kind != Token::Kind::Name) {
        fail(t, std::format("expected a statement (local, if, for, param or a name = value), not {}", describe(t)));
        return nullptr;
    }
    const std::string_view word = t.text;
    if (word == "param") {
        next();
        s->kind = Stmt::Kind::Param;
        const Token& n = next();
        if (n.kind != Token::Kind::Name) {
            fail(n, "expected the param's name after 'param'");
            return nullptr;
        }
        // Told here, on its own line, not where the name is used later.
        if (isKeyword(n.text)) {
            fail(n, std::format("'{}' is a word of the language and cannot name a param", n.text));
            return nullptr;
        }
        s->name = n.text;
        s->nameColumn = n.column;
        if (!expectPunct("=", "and the param's starting value after its name")) return nullptr;
        s->a = parseExpr(depth);
        if (isWord("from")) {
            next();
            s->b = parseExpr(depth);
            if (!expectWord("to", "in 'from low to high'")) return nullptr;
            s->c = parseExpr(depth);
        }
        return s;
    }
    if (word == "margin") {
        next();
        s->kind = Stmt::Kind::Margin;
        s->a = parseExpr(depth);
        return s;
    }
    if (word == "local") {
        next();
        s->kind = Stmt::Kind::Local;
        const Token& n = next();
        if (n.kind != Token::Kind::Name) {
            fail(n, "expected a name after 'local'");
            return nullptr;
        }
        if (n.text == "function") {
            fail(n, "a shader cannot make functions of its own: write the sum out, or use a local");
            return nullptr;
        }
        s->name = n.text;
        s->nameColumn = n.column;
        if (!expectPunct("=", std::format("after 'local {}': a local needs a starting value", n.text))) return nullptr;
        s->a = parseExpr(depth);
        return s;
    }
    if (word == "if") {
        next();
        s->kind = Stmt::Kind::If;
        s->a = parseExpr(depth);
        if (!expectWord("then", "after the if's condition")) return nullptr;
        s->body = parseBlock(depth + 1);
        if (m_failed) return nullptr;
        if (isWord("elseif")) {
            // elseif is an if inside the else.
            auto inner = parseStatement(depth + 1); // reads "elseif" as "if" below
            if (!inner) return nullptr;
            s->otherwise.push_back(std::move(inner));
            return s;
        }
        if (isWord("else")) {
            next();
            s->otherwise = parseBlock(depth + 1);
        }
        if (!m_failed && !isWord("end")) {
            fail(peek(), std::format("'end' is missing for the 'if' on line {}", s->line));
            return nullptr;
        }
        next();
        return s;
    }
    if (word == "elseif") {
        // Only reached from the if above.
        next();
        s->kind = Stmt::Kind::If;
        s->a = parseExpr(depth);
        if (!expectWord("then", "after the elseif's condition")) return nullptr;
        s->body = parseBlock(depth + 1);
        if (m_failed) return nullptr;
        if (isWord("elseif")) {
            auto inner = parseStatement(depth + 1);
            if (!inner) return nullptr;
            s->otherwise.push_back(std::move(inner));
            return s;
        }
        if (isWord("else")) {
            next();
            s->otherwise = parseBlock(depth + 1);
        }
        if (!m_failed && !isWord("end")) {
            fail(peek(), std::format("'end' is missing for the 'elseif' on line {}", s->line));
            return nullptr;
        }
        next();
        return s;
    }
    if (word == "for") {
        next();
        s->kind = Stmt::Kind::For;
        const Token& n = next();
        if (n.kind != Token::Kind::Name) {
            fail(n, "expected the counter's name after 'for' (for i = 1, 4 do ... end)");
            return nullptr;
        }
        s->name = n.text;
        s->nameColumn = n.column;
        if (!expectPunct("=", "after the counter's name (for i = 1, 4 do ... end)")) return nullptr;
        s->a = parseExpr(depth);
        if (!expectPunct(",", "between the first and last number (for i = 1, 4 do ... end)")) return nullptr;
        s->b = parseExpr(depth);
        if (isPunct(",")) {
            next();
            s->c = parseExpr(depth);
        }
        if (!expectWord("do", "after the for loop's numbers")) return nullptr;
        s->body = parseBlock(depth + 1);
        if (!m_failed && !isWord("end")) {
            fail(peek(), std::format("'end' is missing for the 'for' on line {}", s->line));
            return nullptr;
        }
        next();
        return s;
    }
    if (word == "while" || word == "repeat") {
        fail(t, "only 'for' loops with fixed numbers can be used (for i = 1, 4 do ... end): a shader must always "
                "finish quickly");
        return nullptr;
    }
    if (word == "function") {
        fail(t, "a shader cannot make functions of its own: write the sum out, or use a local");
        return nullptr;
    }
    if (word == "return" || word == "break") {
        fail(t, std::format("'{}' cannot be used in a shader: the colour in 'color' at the end is drawn", word));
        return nullptr;
    }
    if (isKeyword(word)) {
        fail(t, std::format("'{}' cannot start a statement", word));
        return nullptr;
    }
    // name [. swizzle] = value
    next();
    s->kind = Stmt::Kind::Assign;
    s->name = word;
    s->nameColumn = t.column;
    if (isPunct(".")) {
        next();
        const Token& sw = next();
        if (sw.kind != Token::Kind::Name) {
            fail(sw, "expected letters after '.' (like .rgb or .x)");
            return nullptr;
        }
        s->swizzle = sw.text;
    }
    if (isPunct("(")) {
        fail(t, std::format("calling {}(...) on its own does nothing: give its answer to a name (local x = {}(...))",
                            word, word));
        return nullptr;
    }
    if (!expectPunct("=", std::format("after '{}' (to change it: {} = ...)", word, word))) return nullptr;
    s->a = parseExpr(depth);
    return s;
}

std::unique_ptr<Expr> Compiler::parseOr(int depth) {
    if (tooDeep(depth)) return nullptr;
    auto left = parseAnd(depth);
    while (!m_failed && isWord("or")) {
        const Token op = next();
        left = binary(std::move(left), op, parseAnd(depth));
    }
    return left;
}

std::unique_ptr<Expr> Compiler::parseAnd(int depth) {
    auto left = parseCompare(depth);
    while (!m_failed && isWord("and")) {
        const Token op = next();
        left = binary(std::move(left), op, parseCompare(depth));
    }
    return left;
}

std::unique_ptr<Expr> Compiler::parseCompare(int depth) {
    auto left = parseAdd(depth);
    while (!m_failed && (isPunct("<") || isPunct(">") || isPunct("<=") || isPunct(">=") || isPunct("==") ||
                         isPunct("~=") || isPunct("!="))) {
        const Token op = next();
        left = binary(std::move(left), op, parseAdd(depth));
    }
    return left;
}

std::unique_ptr<Expr> Compiler::parseAdd(int depth) {
    auto left = parseMul(depth);
    while (!m_failed && (isPunct("+") || isPunct("-"))) {
        const Token op = next();
        left = binary(std::move(left), op, parseMul(depth));
    }
    return left;
}

std::unique_ptr<Expr> Compiler::parseMul(int depth) {
    auto left = parseUnary(depth);
    while (!m_failed && (isPunct("*") || isPunct("/") || isPunct("%"))) {
        const Token op = next();
        left = binary(std::move(left), op, parseUnary(depth));
    }
    return left;
}

std::unique_ptr<Expr> Compiler::parseUnary(int depth) {
    if (tooDeep(depth)) return nullptr;
    if (isPunct("-") || isWord("not")) {
        const Token op = next();
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Kind::Unary;
        e->line = op.line;
        e->column = op.column;
        e->text = op.text;
        e->args.push_back(parseUnary(depth + 1));
        return e;
    }
    return parsePower(depth);
}

std::unique_ptr<Expr> Compiler::parsePower(int depth) {
    auto base = parsePostfix(depth);
    if (!m_failed && isPunct("^")) {
        const Token op = next();
        return binary(std::move(base), op, parseUnary(depth + 1));
    }
    return base;
}

std::unique_ptr<Expr> Compiler::parsePostfix(int depth) {
    auto e = parsePrimary(depth);
    while (!m_failed && isPunct(".")) {
        const Token dot = next();
        const Token& letters = next();
        if (letters.kind != Token::Kind::Name) {
            fail(letters, "expected letters after '.' (like .rgb, .a or .xy)");
            return nullptr;
        }
        auto s = std::make_unique<Expr>();
        s->kind = Expr::Kind::Swizzle;
        s->line = dot.line;
        s->column = dot.column;
        s->text = letters.text;
        s->args.push_back(std::move(e));
        e = std::move(s);
    }
    return e;
}

std::unique_ptr<Expr> Compiler::parsePrimary(int depth) {
    const Token& t = peek();
    auto e = std::make_unique<Expr>();
    e->line = t.line;
    e->column = t.column;
    switch (t.kind) {
    case Token::Kind::Number:
        next();
        e->kind = Expr::Kind::Number;
        e->number = t.number;
        return e;
    case Token::Kind::Color:
        next();
        e->kind = Expr::Kind::Color;
        e->color = t.color;
        return e;
    case Token::Kind::Name:
        if (t.text == "true" || t.text == "false") {
            next();
            e->kind = Expr::Kind::Number;
            e->number = t.text == "true" ? 1.0f : 0.0f;
            return e;
        }
        if (isKeyword(t.text)) {
            fail(t, std::format("expected a value, not '{}'", t.text));
            return nullptr;
        }
        next();
        e->text = t.text;
        if (isPunct("(")) {
            next();
            e->kind = Expr::Kind::Call;
            if (!isPunct(")")) {
                while (!m_failed) {
                    e->args.push_back(parseExpr(depth + 1));
                    if (isPunct(",")) {
                        next();
                        continue;
                    }
                    break;
                }
            }
            if (!expectPunct(")", std::format("to close {}(", t.text))) return nullptr;
            return e;
        }
        e->kind = Expr::Kind::Name;
        return e;
    case Token::Kind::Punct:
        if (t.text == "(") {
            next();
            auto inner = parseExpr(depth + 1);
            if (!expectPunct(")", "to close the bracket")) return nullptr;
            return inner;
        }
        break;
    case Token::Kind::End: break;
    }
    fail(t, std::format("expected a value, not {}", describe(t)));
    return nullptr;
}

// --- Code ---

std::uint32_t Compiler::operand(const Value& v, unsigned need) {
    std::uint32_t index = v.source;
    std::array<std::uint8_t, 4> lanes = v.lanes;
    if (v.constant) {
        // Fixed numbers share groups of four: find (or make room for) every
        // number this operand reads in one group.
        if (need == 0) need = 1;
        std::size_t group = m_constants.size();
        for (std::size_t g = 0; g < m_constants.size() && group == m_constants.size(); ++g) {
            int free = 4 - m_constantUsed[g];
            bool fits = true;
            std::array<float, 4> trial = m_constants[g];
            int used = m_constantUsed[g];
            for (int i = 0; i < 4 && fits; ++i) {
                if ((need & (1u << i)) == 0) continue;
                const float x = v.k[static_cast<std::size_t>(i)];
                bool found = false;
                for (int j = 0; j < used; ++j) {
                    if (floatBits(trial[static_cast<std::size_t>(j)]) == floatBits(x)) found = true;
                }
                if (!found) {
                    if (free == 0) {
                        fits = false;
                    } else {
                        trial[static_cast<std::size_t>(used++)] = x;
                        --free;
                    }
                }
            }
            if (fits) {
                m_constants[g] = trial;
                m_constantUsed[g] = used;
                group = g;
            }
        }
        if (group == m_constants.size()) {
            if (m_constants.size() >= static_cast<std::size_t>(kMaxConstants)) {
                fail(1, 0, std::format("too many different fixed numbers (at most {})", kMaxConstants * 4));
                return 0;
            }
            std::array<float, 4> slot{};
            int used = 0;
            for (int i = 0; i < 4; ++i) {
                if ((need & (1u << i)) == 0) continue;
                const float x = v.k[static_cast<std::size_t>(i)];
                bool found = false;
                for (int j = 0; j < used; ++j) {
                    if (floatBits(slot[static_cast<std::size_t>(j)]) == floatBits(x)) found = true;
                }
                if (!found) slot[static_cast<std::size_t>(used++)] = x;
            }
            m_constants.push_back(slot);
            m_constantUsed.push_back(used);
        }
        const std::array<float, 4>& slot = m_constants[group];
        for (int i = 0; i < 4; ++i) {
            const float x = v.k[static_cast<std::size_t>((need & (1u << i)) != 0 ? i : 0)];
            std::uint8_t lane = 0;
            for (int j = 0; j < m_constantUsed[group]; ++j) {
                if (floatBits(slot[static_cast<std::size_t>(j)]) == floatBits(x)) {
                    lane = static_cast<std::uint8_t>(j);
                    break;
                }
            }
            lanes[static_cast<std::size_t>(i)] = lane;
        }
        index = kConstantBase + static_cast<std::uint32_t>(group);
    }
    std::uint32_t swizzle = 0;
    for (int i = 0; i < 4; ++i)
        swizzle |= static_cast<std::uint32_t>(lanes[static_cast<std::size_t>(i)] & 3u) << (2 * i);
    return index | (swizzle << 8);
}

int Compiler::pushStep(Op op, int dst, unsigned mask, const Value& a, const Value* b, const Value* c, unsigned need) {
    Instruction step{};
    step[0] = static_cast<std::uint32_t>(op) | (static_cast<std::uint32_t>(dst) << 8) | ((mask & 0xfu) << 16);
    step[1] = operand(a, need);
    step[2] = b != nullptr ? operand(*b, need) : step[1];
    step[3] = c != nullptr ? operand(*c, need) : step[1];
    if (m_code.size() >= kMaxCodeWhileCompiling) {
        fail(1, 0, std::format("the shader is far too long (at most {} steps)", kMaxSteps));
        return 0;
    }
    m_code.push_back(step);
    return static_cast<int>(m_code.size()) - 1;
}

Value Compiler::emit(Op op, int width, const Value& a, const Value* b, const Value* c, int line, int column) {
    const bool allFixed = a.constant && (b == nullptr || b->constant) && (c == nullptr || c->constant);
    if (allFixed && op != Op::Sample) {
        std::array<float, 4> out{};
        applyOp(op, a.k.data(), b != nullptr ? b->k.data() : a.k.data(), c != nullptr ? c->k.data() : a.k.data(),
                out.data());
        for (float& x : out)
            x = keepValue(x);
        return constant(out, width);
    }
    // Reuse a register an input owns (inputs are read before the step writes).
    int dst = -1;
    for (const Value* v : {&a, b, c}) {
        if (v != nullptr && v->temp >= kFirstFreeRegister && dst < 0) dst = v->temp;
    }
    for (const Value* v : {&a, b, c}) {
        if (v != nullptr && v->temp != dst) release(*v);
    }
    if (dst < 0) dst = allocRegister(line, column);
    unsigned need = (1u << width) - 1;
    switch (op) {
    case Op::Dot2: need = 3; break;
    case Op::Dot3: need = 7; break;
    case Op::Dot4: need = 15; break;
    case Op::Sample:
    case Op::Random:
    case Op::Noise: need = 3; break;
    default: break;
    }
    const unsigned mask = (1u << width) - 1;
    Value out = inRegister(dst, width);
    out.temp = dst;
    out.producedBy = pushStep(op, dst, mask, a, b, c, need);
    return out;
}

Value Compiler::owned(Value v, int line, int column) {
    if (v.constant || v.temp >= kFirstFreeRegister) return v;
    const int reg = allocRegister(line, column);
    Value out = inRegister(reg, v.width);
    out.temp = reg;
    out.producedBy = pushStep(Op::Mov, reg, (1u << v.width) - 1, v, nullptr, nullptr, (1u << v.width) - 1);
    return out;
}

bool Compiler::unify(Value& a, Value& b, const Expr& where, std::string_view what) {
    if (a.width == b.width) return true;
    if (a.width == 1) {
        a = broadcast(a, b.width);
        return true;
    }
    if (b.width == 1) {
        b = broadcast(b, a.width);
        return true;
    }
    fail(where, std::format("{}: {} and {} cannot be used together: both need the same size, or one of them a single "
                            "number",
                            what, typeName(a.width), typeName(b.width)));
    return false;
}

int Compiler::writableRegister(int id, bool whole, int line, int column) {
    const Var& v = m_vars[static_cast<std::size_t>(id)];
    if (m_branches.empty() || static_cast<std::size_t>(v.depth) >= m_branches.back().scopeDepth) {
        return currentRegister(id);
    }
    Branch& branch = m_branches.back();
    if (const auto it = branch.overrides.find(id); it != branch.overrides.end()) return it->second;
    const int before = currentRegister(id);
    const int copy = allocRegister(line, column);
    if (!whole) {
        pushStep(Op::Mov, copy, (1u << v.width) - 1, inRegister(before, v.width), nullptr, nullptr,
                 (1u << v.width) - 1);
    }
    m_branches.back().overrides[id] = copy;
    return copy;
}

std::string Compiler::suggestion(std::string_view n) const {
    std::string best;
    int bestDistance = 3;
    const auto consider = [&](std::string_view candidate) {
        const int d = editDistance(n, candidate);
        if (d < bestDistance) {
            bestDistance = d;
            best = std::string(candidate);
        }
    };
    for (const NameInfo& v : kValues)
        consider(v.name);
    for (const NameInfo& f : kFunctions)
        consider(f.name);
    for (const Param& p : m_params)
        consider(p.name);
    for (const auto& scope : m_scopes) {
        for (const int id : scope)
            consider(m_vars[static_cast<std::size_t>(id)].name);
    }
    return best.empty() ? std::string() : std::format(". Did you mean '{}'?", best);
}

bool Compiler::checkNewName(std::string_view n, int line, int column, std::string_view what) {
    if (isKeyword(n)) {
        fail(line, column, std::format("'{}' is a word of the language and cannot name {}", n, what));
        return false;
    }
    if (isValueName(n)) {
        fail(line, column, std::format("'{}' is a name the shader already has and cannot name {}", n, what));
        return false;
    }
    if (isFunctionName(n)) {
        fail(line, column, std::format("'{}' is a function's name and cannot name {}", n, what));
        return false;
    }
    for (const Param& p : m_params) {
        if (p.name == n) {
            fail(line, column, std::format("'{}' is already a param (line {})", n, p.line));
            return false;
        }
    }
    return true;
}

Value Compiler::fixedNumber(const Expr& e, std::string_view what) {
    const Snapshot before = snapshot();
    Value v = expr(e);
    if (m_failed) return scalar(0.0f);
    if (!v.constant) {
        restore(before);
        fail(e, std::format("{} must be a fixed number written in the shader", what));
        return scalar(0.0f);
    }
    return v;
}

void Compiler::compileBlock(const std::vector<std::unique_ptr<Stmt>>& block) {
    for (const auto& s : block) {
        if (m_failed) return;
        if (++m_work > kMaxWork) {
            fail(s->line, s->column, "the shader takes too long to compile (loops inside loops?)");
            return;
        }
        compileStatement(*s);
    }
}

void Compiler::compileStatement(const Stmt& s) {
    switch (s.kind) {
    case Stmt::Kind::Param: compileParam(s); return;
    case Stmt::Kind::Margin: compileMargin(s); return;
    case Stmt::Kind::Local: compileLocal(s); return;
    case Stmt::Kind::Assign: compileAssign(s); return;
    case Stmt::Kind::If: compileIf(s); return;
    case Stmt::Kind::For: compileFor(s); return;
    }
}

void Compiler::compileParam(const Stmt& s) {
    if (m_nesting > 0) {
        fail(s.line, s.column, "a param must be at the top of the shader, not inside an if or a for");
        return;
    }
    if (!checkNewName(s.name, s.line, s.nameColumn, "a param")) return;
    if (findVar(s.name) >= 0) {
        fail(s.line, s.nameColumn, std::format("'{}' is already a local", s.name));
        return;
    }
    if (static_cast<int>(m_params.size()) >= kMaxParams) {
        fail(s.line, s.column, std::format("too many params (at most {})", kMaxParams));
        return;
    }
    const Value v = fixedNumber(*s.a, "a param's starting value");
    if (m_failed) return;
    Param p;
    p.name = std::string(s.name);
    p.width = v.width;
    p.line = s.line;
    for (int i = 0; i < v.width; ++i)
        p.value[static_cast<std::size_t>(i)] = v.k[static_cast<std::size_t>(i)];
    if (s.b) {
        if (v.width != 1) {
            fail(s.line, s.column, "'from ... to ...' is only for params that are one number");
            return;
        }
        const Value lo = fixedNumber(*s.b, "'from'");
        const Value hi = fixedNumber(*s.c, "'to'");
        if (m_failed) return;
        if (lo.width != 1 || hi.width != 1 || !(lo.k[0] < hi.k[0])) {
            fail(s.line, s.column, "'from low to high' needs two numbers, the first smaller");
            return;
        }
        p.ranged = true;
        p.from = lo.k[0];
        p.to = hi.k[0];
    }
    // Into the first group of four with room for all its numbers.
    int slot = -1;
    for (std::size_t g = 0; g < m_slotUsed.size(); ++g) {
        if (m_slotUsed[g] + p.width <= 4) {
            slot = static_cast<int>(g);
            break;
        }
    }
    if (slot < 0) {
        if (static_cast<int>(m_slotUsed.size()) >= kParamSlots) {
            fail(s.line, s.column,
                 std::format("the params need too many numbers (at most {} in all, a colour is 4)", kParamFloats));
            return;
        }
        m_slotUsed.push_back(0);
        slot = static_cast<int>(m_slotUsed.size()) - 1;
    }
    p.slot = slot;
    p.lane = m_slotUsed[static_cast<std::size_t>(slot)];
    m_slotUsed[static_cast<std::size_t>(slot)] += p.width;
    m_params.push_back(std::move(p));
}

void Compiler::compileMargin(const Stmt& s) {
    if (m_nesting > 0) {
        fail(s.line, s.column, "margin must be at the top of the shader, not inside an if or a for");
        return;
    }
    if (m_marginSet) {
        fail(s.line, s.column, "the margin is set twice");
        return;
    }
    const Value v = fixedNumber(*s.a, "the margin");
    if (m_failed) return;
    const float m = v.k[0];
    if (v.width != 1 || m < 0.0f || m > static_cast<float>(kMaxMargin) || std::floor(m) != m) {
        fail(s.line, s.column, std::format("the margin is a whole number of picture pixels from 0 to {}", kMaxMargin));
        return;
    }
    m_marginSet = true;
    m_margin = static_cast<int>(m);
}

void Compiler::compileLocal(const Stmt& s) {
    if (!checkNewName(s.name, s.line, s.nameColumn, "a local")) return;
    Value v = expr(*s.a);
    if (m_failed) return;
    int reg = -1;
    bool identity = true;
    for (int i = 0; i < v.width; ++i) {
        if (v.lanes[static_cast<std::size_t>(i)] != i) identity = false;
    }
    if (v.temp >= kFirstFreeRegister && identity) {
        reg = v.temp;
    } else {
        reg = v.temp >= kFirstFreeRegister ? v.temp : allocRegister(s.line, s.column);
        pushStep(Op::Mov, reg, (1u << v.width) - 1, v, nullptr, nullptr, (1u << v.width) - 1);
    }
    if (m_failed) return;
    declare(std::string(s.name), reg, v.width);
}

namespace {
// Lane numbers for swizzle letters; empty with a reason when they are not valid.
std::string swizzleLanes(std::string_view letters, int width, std::array<int, 4>& lanes, int& count) {
    static constexpr std::string_view kXyzw = "xyzw";
    static constexpr std::string_view kRgba = "rgba";
    if (letters.empty() || letters.size() > 4) return "use 1 to 4 letters after '.' (like .rgb or .x)";
    const bool xyzw = kXyzw.find(letters[0]) != std::string_view::npos;
    const std::string_view set = xyzw ? kXyzw : kRgba;
    count = static_cast<int>(letters.size());
    for (std::size_t i = 0; i < letters.size(); ++i) {
        const std::size_t at = set.find(letters[i]);
        if (at == std::string_view::npos) {
            if (kXyzw.find(letters[i]) != std::string_view::npos || kRgba.find(letters[i]) != std::string_view::npos) {
                return std::format("'.{}' mixes xyzw and rgba letters: use one kind", letters);
            }
            return std::format("'.{}' is not valid: the letters are x, y, z, w (or r, g, b, a)", letters);
        }
        if (static_cast<int>(at) >= width) {
            return std::format("'.{}' reads past the end of {}", letters, typeName(width));
        }
        lanes[i] = static_cast<int>(at);
    }
    return {};
}
} // namespace

void Compiler::compileAssign(const Stmt& s) {
    const int id = findVar(s.name);
    if (id < 0) {
        if (isValueName(s.name)) {
            fail(s.line, s.nameColumn,
                 std::format("'{}' is given to the shader and cannot be changed (only color can)", s.name));
            return;
        }
        for (const Param& p : m_params) {
            if (p.name == s.name) {
                fail(s.line, s.nameColumn,
                     std::format("'{}' is a param, set by the sprite: copy it into a local to change it", s.name));
                return;
            }
        }
        fail(s.line, s.nameColumn,
             std::format("unknown name '{}': make it first with 'local {} = ...'{}", s.name, s.name,
                         suggestion(s.name)));
        return;
    }
    const Var& var = m_vars[static_cast<std::size_t>(id)];
    if (var.loopCounter) {
        fail(s.line, s.nameColumn, std::format("'{}' counts the loop's rounds and cannot be changed", s.name));
        return;
    }
    const int varWidth = var.width;
    std::array<int, 4> target{0, 1, 2, 3};
    int count = varWidth;
    if (!s.swizzle.empty()) {
        const std::string why = swizzleLanes(s.swizzle, varWidth, target, count);
        if (!why.empty()) {
            fail(s.line, s.nameColumn, why);
            return;
        }
        for (int i = 0; i < count; ++i) {
            for (int j = 0; j < i; ++j) {
                if (target[static_cast<std::size_t>(i)] == target[static_cast<std::size_t>(j)]) {
                    fail(s.line, s.nameColumn,
                         std::format("'.{}' changes a lane twice: use each letter once", s.swizzle));
                    return;
                }
            }
        }
    }
    Value v = expr(*s.a);
    if (m_failed) return;
    if (v.width == 1 && count > 1) v = broadcast(v, count);
    if (v.width != count) {
        fail(s.line, s.nameColumn,
             std::format("'{}{}{}' is {}, but the value is {}", s.name, s.swizzle.empty() ? "" : ".", s.swizzle,
                         typeName(count), typeName(v.width)));
        return;
    }
    unsigned mask = 0;
    bool inOrder = true;
    for (int i = 0; i < count; ++i) {
        mask |= 1u << target[static_cast<std::size_t>(i)];
        if (target[static_cast<std::size_t>(i)] != i) inOrder = false;
    }
    const bool whole = mask == (1u << varWidth) - 1;
    const int dst = writableRegister(id, whole, s.line, s.column);
    if (m_failed) return;
    // The step that made the value can write straight into the variable.
    bool identity = true;
    for (int i = 0; i < count; ++i) {
        if (v.lanes[static_cast<std::size_t>(i)] != i) identity = false;
    }
    if (v.temp >= kFirstFreeRegister && v.producedBy >= 0 && v.producedBy == static_cast<int>(m_code.size()) - 1 &&
        identity && inOrder) {
        Instruction& step = m_code.back();
        step[0] = (step[0] & 0xffu) | (static_cast<std::uint32_t>(dst) << 8) | (mask << 16);
        release(v);
        return;
    }
    // Lane target[i] reads the value's lane i.
    Value placed = v;
    for (int i = 0; i < 4; ++i)
        placed.lanes[static_cast<std::size_t>(i)] = v.lanes[0];
    for (int i = 0; i < count; ++i) {
        placed.lanes[static_cast<std::size_t>(target[static_cast<std::size_t>(i)])] =
            v.lanes[static_cast<std::size_t>(i)];
        placed.k[static_cast<std::size_t>(target[static_cast<std::size_t>(i)])] = v.k[static_cast<std::size_t>(i)];
    }
    pushStep(Op::Mov, dst, mask, placed, nullptr, nullptr, mask);
    release(v);
}

void Compiler::compileIf(const Stmt& s) {
    Value cond = expr(*s.a);
    if (m_failed) return;
    if (cond.width != 1) {
        fail(*s.a, std::format("an if needs a single number (true when not 0), not {}", typeName(cond.width)));
        return;
    }
    ++m_nesting;
    if (cond.constant) {
        // Known while compiling (often a loop counter): only the branch taken
        // becomes steps; the other is checked for mistakes, then dropped.
        const bool taken = cond.k[0] != 0.0f;
        const auto& dead = taken ? s.otherwise : s.body;
        const auto& live = taken ? s.body : s.otherwise;
        const Snapshot before = snapshot();
        m_branches.push_back(Branch{m_scopes.size() + 1, {}});
        pushScope();
        compileBlock(dead);
        popScope();
        m_branches.pop_back();
        restore(before);
        pushScope();
        compileBlock(live);
        popScope();
        --m_nesting;
        return;
    }
    cond = owned(cond, s.line, s.column);
    m_branches.push_back(Branch{m_scopes.size() + 1, {}});
    pushScope();
    compileBlock(s.body);
    popScope();
    const std::map<int, int> thenWrites = m_branches.back().overrides;
    m_branches.pop_back();
    m_branches.push_back(Branch{m_scopes.size() + 1, {}});
    pushScope();
    compileBlock(s.otherwise);
    popScope();
    const std::map<int, int> elseWrites = m_branches.back().overrides;
    m_branches.pop_back();
    --m_nesting;
    if (m_failed) return;
    std::vector<int> changed;
    for (const auto& [id, reg] : thenWrites)
        changed.push_back(id);
    for (const auto& [id, reg] : elseWrites) {
        if (!thenWrites.contains(id)) changed.push_back(id);
    }
    for (const int id : changed) {
        const int width = m_vars[static_cast<std::size_t>(id)].width;
        const int before = currentRegister(id);
        const auto t = thenWrites.find(id);
        const auto e = elseWrites.find(id);
        const Value a = inRegister(t != thenWrites.end() ? t->second : before, width);
        const Value b = inRegister(e != elseWrites.end() ? e->second : before, width);
        const int dst = writableRegister(id, true, s.line, s.column);
        const Value c = broadcast(cond, width);
        pushStep(Op::Select, dst, (1u << width) - 1, c, &a, &b, (1u << width) - 1);
        if (t != thenWrites.end()) m_used[static_cast<std::size_t>(t->second)] = false;
        if (e != elseWrites.end()) m_used[static_cast<std::size_t>(e->second)] = false;
    }
    release(cond);
}

void Compiler::compileFor(const Stmt& s) {
    if (!checkNewName(s.name, s.line, s.nameColumn, "a loop counter")) return;
    const Value first = fixedNumber(*s.a, "a for loop's first number");
    const Value last = fixedNumber(*s.b, "a for loop's last number");
    const Value step = s.c ? fixedNumber(*s.c, "a for loop's step") : scalar(1.0f);
    if (m_failed) return;
    if (first.width != 1 || last.width != 1 || step.width != 1) {
        fail(s.line, s.column, "a for loop counts with single numbers (for i = 1, 4 do ... end)");
        return;
    }
    if (step.k[0] == 0.0f) {
        fail(s.line, s.column, "a for loop's step cannot be 0");
        return;
    }
    const double rounds = std::floor((static_cast<double>(last.k[0]) - first.k[0]) / step.k[0]) + 1.0;
    if (rounds > kMaxLoopRounds) {
        fail(s.line, s.column,
             std::format("a for loop can go round at most {} times (this one {})", kMaxLoopRounds,
                         static_cast<long long>(rounds)));
        return;
    }
    ++m_nesting;
    for (int r = 0; r < static_cast<int>(rounds) && !m_failed; ++r) {
        pushScope();
        const int id = declare(std::string(s.name), -1, 1);
        m_vars[static_cast<std::size_t>(id)].loopCounter = true;
        m_vars[static_cast<std::size_t>(id)].counter = first.k[0] + static_cast<float>(r) * step.k[0];
        compileBlock(s.body);
        popScope();
    }
    --m_nesting;
}

Value Compiler::name(const Expr& e) {
    const std::string_view n = e.text;
    if (const int id = findVar(n); id >= 0) {
        const Var& v = m_vars[static_cast<std::size_t>(id)];
        if (v.loopCounter) return scalar(v.counter);
        return inRegister(currentRegister(id), v.width);
    }
    for (const Param& p : m_params) {
        if (p.name == n) {
            Value v = inRegister(static_cast<int>(kParamBase) + p.slot, p.width);
            for (int i = 0; i < 4; ++i)
                v.lanes[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(p.lane + std::min(i, p.width - 1));
            return v;
        }
    }
    const auto input = [](int reg, int width, std::uint8_t firstLane) {
        Value v = inRegister(reg, width);
        for (int i = 0; i < 4; ++i)
            v.lanes[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(firstLane + std::min(i, width - 1));
        return v;
    };
    if (n == "uv") return input(1, 2, 0);
    if (n == "pixel") return input(1, 2, 2);
    if (n == "size") return input(2, 2, 0);
    if (n == "texel") return input(2, 2, 2);
    if (n == "time") {
        m_usesTime = true;
        return input(3, 1, 0);
    }
    if (n == "pi") return scalar(3.14159265358979323846f);
    if (isFunctionName(n)) {
        fail(e, std::format("'{}' is a function: call it with brackets, like {}(...)", n, n));
        return scalar(0.0f);
    }
    fail(e, std::format("unknown name '{}'{}", n, suggestion(n)));
    return scalar(0.0f);
}

Value Compiler::expr(const Expr& e) {
    switch (e.kind) {
    case Expr::Kind::Number: return scalar(e.number);
    case Expr::Kind::Color: return constant(e.color, 4);
    case Expr::Kind::Name: return name(e);
    case Expr::Kind::Swizzle: {
        Value v = expr(*e.args[0]);
        if (m_failed) return v;
        std::array<int, 4> pick{0, 1, 2, 3};
        int count = 0;
        const std::string why = swizzleLanes(e.text, v.width, pick, count);
        if (!why.empty()) {
            fail(e, why);
            return v;
        }
        return swizzled(v, pick, count);
    }
    case Expr::Kind::Unary: {
        Value v = expr(*e.args[0]);
        if (m_failed) return v;
        return emit(e.text == "-" ? Op::Neg : Op::Not, v.width, v, nullptr, nullptr, e.line, e.column);
    }
    case Expr::Kind::Binary: {
        Value a = expr(*e.args[0]);
        Value b = expr(*e.args[1]);
        if (m_failed) return a;
        const std::string_view op = e.text;
        if (!unify(a, b, e, std::format("'{}'", op))) return a;
        const int w = a.width;
        if (op == "+") return emit(Op::Add, w, a, &b, nullptr, e.line, e.column);
        if (op == "-") return emit(Op::Sub, w, a, &b, nullptr, e.line, e.column);
        if (op == "*") return emit(Op::Mul, w, a, &b, nullptr, e.line, e.column);
        if (op == "/") return emit(Op::Div, w, a, &b, nullptr, e.line, e.column);
        if (op == "%") return emit(Op::Mod, w, a, &b, nullptr, e.line, e.column);
        if (op == "^") return emit(Op::Pow, w, a, &b, nullptr, e.line, e.column);
        if (op == "<") return emit(Op::Less, w, a, &b, nullptr, e.line, e.column);
        if (op == ">") return emit(Op::Less, w, b, &a, nullptr, e.line, e.column);
        if (op == "<=") return emit(Op::LessEqual, w, a, &b, nullptr, e.line, e.column);
        if (op == ">=") return emit(Op::LessEqual, w, b, &a, nullptr, e.line, e.column);
        if (op == "==") return emit(Op::Equal, w, a, &b, nullptr, e.line, e.column);
        if (op == "~=" || op == "!=") return emit(Op::NotEqual, w, a, &b, nullptr, e.line, e.column);
        if (op == "and") return emit(Op::And, w, a, &b, nullptr, e.line, e.column);
        if (op == "or") return emit(Op::Or, w, a, &b, nullptr, e.line, e.column);
        fail(e, std::format("unknown sign '{}'", op));
        return a;
    }
    case Expr::Kind::Call: return call(e);
    }
    return scalar(0.0f);
}

Value Compiler::call(const Expr& e) {
    const std::string_view f = e.text;
    if (!isFunctionName(f)) {
        if (findVar(f) >= 0 || isValueName(f)) {
            fail(e, std::format("'{}' is a value, not a function: it cannot be called with brackets", f));
        } else {
            fail(e, std::format("unknown function '{}'{}", f, suggestion(f)));
        }
        return scalar(0.0f);
    }
    std::vector<Value> args;
    args.reserve(e.args.size());
    for (const auto& a : e.args) {
        args.push_back(expr(*a));
        if (m_failed) return scalar(0.0f);
    }
    const auto count = [&](std::size_t n, std::string_view what) {
        if (args.size() == n) return true;
        fail(e, std::format("{} needs {} ({}), not {}", f,
                            n == 1 ? std::string("1 value") : std::format("{} values", n), what, args.size()));
        return false;
    };
    const auto widthIs = [&](const Value& v, int lo, int hi, std::string_view what) {
        if (v.width >= lo && v.width <= hi) return true;
        fail(e, std::format("{}: {} must be {}{}, not {}", f, what, typeName(lo),
                            hi > lo ? std::format(" to {}", typeName(hi)) : std::string(), typeName(v.width)));
        return false;
    };
    const int L = e.line;
    const int C = e.column;
    // A vec2 from a number for random() and noise(): (x, 0).
    const auto asPoint = [&](Value v) -> Value {
        if (v.width == 2) return v;
        const Value zero = scalar(0.0f);
        if (v.constant) return constant({v.k[0], 0.0f, 0.0f, 0.0f}, 2);
        const int reg = allocRegister(L, C);
        pushStep(Op::Mov, reg, 1, v, nullptr, nullptr, 1);
        pushStep(Op::Mov, reg, 2, shifted(zero, 1), nullptr, nullptr, 2);
        release(v);
        Value out = inRegister(reg, 2);
        out.temp = reg;
        return out;
    };
    if (f == "vec2" || f == "vec3" || f == "vec4") {
        const int n = f[3] - '0';
        if (args.empty()) {
            fail(e, std::format("{} needs numbers, like {}", f, f == "vec2" ? "vec2(1, 0)" : "vec4(1, 0.5, 0, 1)"));
            return scalar(0.0f);
        }
        if (args.size() == 1) {
            if (args[0].width == 1) return broadcast(args[0], n);
            if (args[0].width >= n) return swizzled(args[0], {0, 1, 2, 3}, n);
        }
        int total = 0;
        bool fixed = true;
        for (const Value& v : args) {
            total += v.width;
            fixed = fixed && v.constant;
        }
        if (total != n) {
            fail(e, std::format("{} needs {} numbers in all, not {}", f, n, total));
            return scalar(0.0f);
        }
        if (fixed) {
            std::array<float, 4> k{};
            int at = 0;
            for (const Value& v : args) {
                for (int i = 0; i < v.width; ++i)
                    k[static_cast<std::size_t>(at++)] = v.k[static_cast<std::size_t>(i)];
            }
            return constant(k, n);
        }
        // Each part into its lanes of a new register.
        const int reg = allocRegister(L, C);
        int at = 0;
        for (const Value& v : args) {
            const unsigned mask = ((1u << v.width) - 1) << at;
            pushStep(Op::Mov, reg, mask, shifted(v, at), nullptr, nullptr, mask);
            release(v);
            at += v.width;
        }
        Value out = inRegister(reg, n);
        out.temp = reg;
        return out;
    }
    if (f == "sample") {
        if (!count(1, "where to read: a vec2 like uv") || !widthIs(args[0], 2, 2, "where to read")) return scalar(0);
        return emit(Op::Sample, 4, args[0], nullptr, nullptr, L, C);
    }
    static constexpr std::pair<std::string_view, Op> kUnary[] = {
        {"abs", Op::Abs},   {"floor", Op::Floor}, {"ceil", Op::Ceil}, {"fract", Op::Fract}, {"round", Op::Round},
        {"sign", Op::Sign}, {"sqrt", Op::Sqrt},   {"exp", Op::Exp},   {"log", Op::Log},     {"sin", Op::Sin},
        {"cos", Op::Cos},   {"tan", Op::Tan},     {"asin", Op::Asin}, {"acos", Op::Acos}};
    for (const auto& [n, op] : kUnary) {
        if (f == n) {
            if (!count(1, "the number to work on")) return scalar(0.0f);
            return emit(op, args[0].width, args[0], nullptr, nullptr, L, C);
        }
    }
    if (f == "atan" && args.size() == 1) return emit(Op::Atan, args[0].width, args[0], nullptr, nullptr, L, C);
    static constexpr std::pair<std::string_view, Op> kBinary[] = {
        {"min", Op::Min},   {"max", Op::Max},     {"pow", Op::Pow},   {"mod", Op::Mod},
        {"step", Op::Step}, {"atan2", Op::Atan2}, {"atan", Op::Atan2}};
    for (const auto& [n, op] : kBinary) {
        if (f == n) {
            if (!count(2, n == "step" ? "edge and x" : (op == Op::Atan2 ? "y and x" : "a and b"))) return scalar(0);
            if (!unify(args[0], args[1], e, f)) return scalar(0.0f);
            return emit(op, args[0].width, args[0], &args[1], nullptr, L, C);
        }
    }
    if (f == "mix" || f == "clamp" || f == "smoothstep") {
        if (!count(3, f == "mix" ? "a, b and how much of b" : (f == "clamp" ? "x, low and high" : "low, high and x"))) {
            return scalar(0.0f);
        }
        // mix(a, b, t) and clamp(x, lo, hi): the first two (or the first) set the size;
        // smoothstep(lo, hi, x): x does.
        int w = 1;
        for (const Value& v : args)
            w = std::max(w, v.width);
        for (Value& v : args) {
            if (v.width == 1 && w > 1) v = broadcast(v, w);
            if (v.width != w) {
                fail(e, std::format("{}: {} and {} cannot be used together: the values need the same size, or a single "
                                    "number",
                                    f, typeName(v.width), typeName(w)));
                return scalar(0.0f);
            }
        }
        const Op op = f == "mix" ? Op::Mix : (f == "clamp" ? Op::Clamp : Op::Smoothstep);
        return emit(op, w, args[0], &args[1], &args[2], L, C);
    }
    const auto dot = [&](Value a, Value b) -> Value {
        if (a.width == 1) return emit(Op::Mul, 1, a, &b, nullptr, L, C);
        const Op op = a.width == 2 ? Op::Dot2 : (a.width == 3 ? Op::Dot3 : Op::Dot4);
        Value d = emit(op, 1, a, &b, nullptr, L, C);
        return d;
    };
    if (f == "dot") {
        if (!count(2, "two vectors")) return scalar(0.0f);
        if (args[0].width != args[1].width) {
            fail(e,
                 std::format("dot: {} and {} must be the same size", typeName(args[0].width), typeName(args[1].width)));
            return scalar(0.0f);
        }
        return dot(args[0], args[1]);
    }
    const auto length = [&](Value v) -> Value {
        if (v.width == 1) return emit(Op::Abs, 1, v, nullptr, nullptr, L, C);
        // v is read twice by one step: no copy needed.
        Value d = dot(v, v);
        return emit(Op::Sqrt, 1, d, nullptr, nullptr, L, C);
    };
    if (f == "length") {
        if (!count(1, "a vector")) return scalar(0.0f);
        return length(args[0]);
    }
    if (f == "distance") {
        if (!count(2, "two points")) return scalar(0.0f);
        if (!unify(args[0], args[1], e, f)) return scalar(0.0f);
        const Value d = emit(Op::Sub, args[0].width, args[0], &args[1], nullptr, L, C);
        return length(d);
    }
    if (f == "normalize") {
        if (!count(1, "a vector")) return scalar(0.0f);
        Value v = owned(args[0], L, C);
        // The vector is used twice: keep it until both uses are done.
        Value keepV = v;
        keepV.temp = -1;
        Value len = length(keepV);
        len = broadcast(len, v.width);
        Value out = emit(Op::Div, v.width, keepV, &len, nullptr, L, C);
        if (!out.constant && out.temp != v.temp) release(v);
        return out;
    }
    if (f == "luminance") {
        if (!count(1, "a colour") || !widthIs(args[0], 3, 4, "the colour")) return scalar(0.0f);
        const Value weights = constant({0.299f, 0.587f, 0.114f, 0.0f}, 3);
        Value rgb = swizzled(args[0], {0, 1, 2, 0}, 3);
        return emit(Op::Dot3, 1, rgb, &weights, nullptr, L, C);
    }
    if (f == "random" || f == "noise") {
        if (!count(1, "a number or a vec2") || !widthIs(args[0], 1, 2, "the place")) return scalar(0.0f);
        const Value p = asPoint(args[0]);
        return emit(f == "random" ? Op::Random : Op::Noise, 1, p, nullptr, nullptr, L, C);
    }
    fail(e, std::format("unknown function '{}'", f));
    return scalar(0.0f);
}

CompileResult Compiler::run() {
    CompileResult result;
    if (m_source.size() > kMaxSourceBytes) {
        result.error.message = std::format("the shader is too long (at most {} KiB of text)", kMaxSourceBytes / 1024);
        return result;
    }
    lex();
    std::vector<std::unique_ptr<Stmt>> block;
    if (!m_failed) {
        block = parseBlock(0);
        if (!m_failed && peek().kind != Token::Kind::End) {
            fail(peek(), std::format("{} has no 'if' or 'for' to end", describe(peek())));
        }
    }
    if (!m_failed) {
        m_used[0] = m_used[1] = m_used[2] = m_used[3] = true;
        pushScope();
        Var color;
        color.name = "color";
        color.reg = 0;
        color.width = 4;
        m_vars.push_back(color);
        m_scopes.back().push_back(0);
        compileBlock(block);
    }
    if (!m_failed && m_code.size() > static_cast<std::size_t>(kMaxSteps)) {
        fail(0, 0,
             std::format("the shader is too long: it needs {} steps and at most {} fit. Use fewer samples or "
                         "loop rounds",
                         m_code.size(), kMaxSteps));
    }
    if (m_failed) {
        result.error = m_error;
        return result;
    }
    Program p;
    p.code = std::move(m_code);
    p.constants = std::move(m_constants);
    p.params = std::move(m_params);
    p.margin = m_margin;
    p.usesTime = m_usesTime;
    // FNV-1a over the steps, the fixed numbers and the margin.
    std::uint64_t h = 1469598103934665603ULL;
    const auto mixIn = [&h](std::uint32_t word) {
        for (int i = 0; i < 4; ++i) {
            h ^= (word >> (8 * i)) & 0xffu;
            h *= 1099511628211ULL;
        }
    };
    for (const Instruction& step : p.code) {
        for (const std::uint32_t w : step)
            mixIn(w);
    }
    mixIn(0xfeedu);
    for (const auto& k : p.constants) {
        for (const float x : k)
            mixIn(floatBits(x));
    }
    mixIn(static_cast<std::uint32_t>(p.margin));
    p.hash = h;
    result.program = std::move(p);
    return result;
}

} // namespace

std::string_view opName(Op op) {
    const auto i = static_cast<std::size_t>(op);
    return i < kOpNames.size() ? kOpNames[i] : std::string_view("?");
}

const Param* Program::findParam(std::string_view n) const {
    for (const Param& p : params) {
        if (p.name == n) return &p;
    }
    return nullptr;
}

std::string CompileError::describe() const {
    if (line <= 0) return message;
    return std::format("line {}: {}", line, message);
}

CompileResult compile(std::string_view source) { return Compiler(source).run(); }

const Program& plainProgram() {
    static const Program plain = [] {
        CompileResult r = compile("");
        return r.ok() ? std::move(*r.program) : Program{};
    }();
    return plain;
}

std::span<const NameInfo> builtInFunctions() { return kFunctions; }
std::span<const NameInfo> builtInValues() { return kValues; }
std::span<const std::string_view> keywords() { return kKeywords; }

// --- Param settings ---

std::optional<ParamSetting> splitSetting(std::string_view text) {
    const std::size_t eq = text.find('=');
    if (eq == std::string_view::npos || eq == 0) return std::nullopt;
    ParamSetting s;
    s.name = text.substr(0, eq);
    s.value = text.substr(eq + 1);
    while (!s.name.empty() && s.name.back() == ' ')
        s.name.remove_suffix(1);
    while (!s.name.empty() && s.name.front() == ' ')
        s.name.remove_prefix(1);
    if (s.name.empty()) return std::nullopt;
    return s;
}

std::optional<std::array<float, 4>> parseValue(std::string_view text, int width) {
    while (!text.empty() && text.front() == ' ')
        text.remove_prefix(1);
    while (!text.empty() && text.back() == ' ')
        text.remove_suffix(1);
    if (text.empty()) return std::nullopt;
    std::array<float, 4> out{};
    if (text.front() == '#') {
        if (width != 0 && width != 4) return std::nullopt;
        const std::string_view hex = text.substr(1);
        if (hex.size() != 6 && hex.size() != 8) return std::nullopt;
        out[3] = 1.0f;
        for (std::size_t i = 0; i < hex.size() / 2; ++i) {
            int v = 0;
            for (std::size_t j = 0; j < 2; ++j) {
                const char c = hex[i * 2 + j];
                int d = -1;
                if (c >= '0' && c <= '9') d = c - '0';
                if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
                if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
                if (d < 0) return std::nullopt;
                v = v * 16 + d;
            }
            out[i] = static_cast<float>(v) / 255.0f;
        }
        return out;
    }
    int n = 0;
    std::size_t at = 0;
    while (at <= text.size()) {
        const std::size_t comma = text.find(',', at);
        std::string part(text.substr(at, comma == std::string_view::npos ? std::string_view::npos : comma - at));
        while (!part.empty() && part.front() == ' ')
            part.erase(part.begin());
        while (!part.empty() && part.back() == ' ')
            part.pop_back();
        if (part.empty() || n >= 4) return std::nullopt;
        char* end = nullptr;
        const double v = std::strtod(part.c_str(), &end);
        // (compared as the numbers a program keeps: 1e18 itself is a hair more than the nearest of them)
        if (end == part.c_str() || *end != '\0' || !(std::abs(v) <= 2.0 * static_cast<double>(kLargest)) ||
            std::abs(static_cast<float>(v)) > kLargest) {
            return std::nullopt;
        }
        out[static_cast<std::size_t>(n++)] = static_cast<float>(v);
        if (comma == std::string_view::npos) break;
        at = comma + 1;
    }
    if (width != 0) {
        if (n == 1) {
            for (int i = 1; i < 4; ++i)
                out[static_cast<std::size_t>(i)] = out[0];
        } else if (n != width) {
            return std::nullopt;
        }
    }
    return out;
}

std::string formatSetting(std::string_view name, std::span<const float> values) {
    std::string s = std::format("{}=", name);
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) s += ",";
        // What parseValue reads again: numbers the shader language knows.
        const float v = std::isnan(values[i]) ? 0.0f : std::clamp(values[i], -kLargest, kLargest);
        s += std::format("{}", v);
    }
    return s;
}

std::string checkSetting(std::string_view text) {
    const auto s = splitSetting(text);
    if (!s) return std::format("\"{}\" should be name=value, like strength=0.5", text);
    for (std::size_t i = 0; i < s->name.size(); ++i) {
        const char c = s->name[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (i > 0 && c >= '0' && c <= '9');
        if (!ok) return std::format("\"{}\": '{}' is not a param name", text, s->name);
    }
    if (!parseValue(s->value)) {
        return std::format("\"{}\": the value should be 1 to 4 numbers (0.5 or 1,0.5,0) or a colour (#ff8800)", text);
    }
    return {};
}

std::array<float, kParamFloats> paramValues(const Program& program, std::span<const std::string> settings) {
    std::array<float, kParamFloats> out{};
    for (const Param& p : program.params) {
        std::array<float, 4> v = p.value;
        if (const auto text = findSetting(settings, p.name)) {
            if (const auto parsed = parseValue(*text, p.width)) v = *parsed;
        }
        for (int i = 0; i < p.width; ++i) {
            const int at = p.slot * 4 + p.lane + i;
            if (at >= 0 && at < kParamFloats) out[static_cast<std::size_t>(at)] = v[static_cast<std::size_t>(i)];
        }
    }
    return out;
}

std::optional<std::string_view> findSetting(std::span<const std::string> settings, std::string_view name) {
    for (const std::string& s : settings) {
        const auto split = splitSetting(s);
        if (split && split->name == name) return split->value;
    }
    return std::nullopt;
}

void setSetting(std::vector<std::string>& settings, std::string_view name, std::span<const float> values) {
    std::string text = formatSetting(name, values);
    for (std::string& s : settings) {
        const auto split = splitSetting(s);
        if (split && split->name == name) {
            s = std::move(text);
            return;
        }
    }
    settings.push_back(std::move(text));
}

} // namespace px::shading

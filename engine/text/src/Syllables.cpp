#include "Syllables.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The grammars below are HarfBuzz 8.3's (src/hb-ot-shaper-*-machine.rl, Old
// MIT licence, docs/dependencies.md), copied as they are written, so they can
// be compared line by line. HarfBuzz turns them into state tables with Ragel;
// here a small reader turns them into state machines when first needed.
namespace px::text::detail {
namespace {

struct GrammarText {
    std::vector<std::pair<std::string_view, std::uint8_t>> exports; // categories by name
    std::string_view definitions;                                   // "name = expression;" each
    std::vector<std::pair<std::string_view, std::uint8_t>> rules;   // the scanner's rules in order, kinds
};

const GrammarText& grammarText(Grammar g) {
    static const GrammarText indic{{{"X", 0},
                                    {"C", 1},
                                    {"V", 2},
                                    {"N", 3},
                                    {"H", 4},
                                    {"ZWNJ", 5},
                                    {"ZWJ", 6},
                                    {"M", 7},
                                    {"SM", 8},
                                    {"A", 9},
                                    {"VD", 9},
                                    {"PLACEHOLDER", 10},
                                    {"DOTTEDCIRCLE", 11},
                                    {"RS", 12},
                                    {"MPst", 13},
                                    {"Repha", 14},
                                    {"Ra", 15},
                                    {"CM", 16},
                                    {"Symbol", 17},
                                    {"CS", 18}},
                                   R"(
c = (C | Ra);
n = ((ZWNJ?.RS)? (N.N?)?);
z = ZWJ|ZWNJ;
reph = (Ra H | Repha);
cn = c.ZWJ?.n?;
symbol = Symbol.N?;
matra_group = z*.(M | SM? MPst).N?.H?;
syllable_tail = (z?.SM.SM?.ZWNJ?)? (A | VD)*;
halant_group = (z?.H.(ZWJ.N?)?);
final_halant_group = halant_group | H.ZWNJ;
medial_group = CM?;
halant_or_matra_group = (final_halant_group | matra_group*);
complex_syllable_tail = (halant_group.cn)* medial_group halant_or_matra_group syllable_tail;
consonant_syllable = (Repha|CS)? cn complex_syllable_tail;
vowel_syllable = reph? V.n? (ZWJ | complex_syllable_tail);
standalone_cluster = ((Repha|CS)? PLACEHOLDER | reph? DOTTEDCIRCLE).n? complex_syllable_tail;
symbol_cluster = symbol syllable_tail;
broken_cluster = reph? n? complex_syllable_tail;
other = any;
)",
                                   {{"consonant_syllable", 0},
                                    {"vowel_syllable", 1},
                                    {"standalone_cluster", 2},
                                    {"symbol_cluster", 3},
                                    {"broken_cluster", 4},
                                    {"other", 5}}};
    static const GrammarText khmer{{{"C", 1},
                                    {"V", 2},
                                    {"H", 4},
                                    {"ZWNJ", 5},
                                    {"ZWJ", 6},
                                    {"PLACEHOLDER", 10},
                                    {"DOTTEDCIRCLE", 11},
                                    {"Ra", 15},
                                    {"VAbv", 20},
                                    {"VBlw", 21},
                                    {"VPre", 22},
                                    {"VPst", 23},
                                    {"Robatic", 25},
                                    {"Xgroup", 26},
                                    {"Ygroup", 27}},
                                   R"(
c = (C | Ra | V);
cn = c.((ZWJ|ZWNJ)?.Robatic)?;
joiner = (ZWJ | ZWNJ);
xgroup = (joiner*.Xgroup)*;
ygroup = Ygroup*;
matra_group = VPre? xgroup VBlw? xgroup (joiner?.VAbv)? xgroup VPst?;
syllable_tail = xgroup matra_group xgroup (H.c)? ygroup;
broken_cluster = Robatic? (H.cn)* (H | syllable_tail);
consonant_syllable = (cn|PLACEHOLDER|DOTTEDCIRCLE) broken_cluster;
other = any;
)",
                                   {{"consonant_syllable", 0}, {"broken_cluster", 1}, {"other", 2}}};
    static const GrammarText myanmar{{{"C", 1},     {"IV", 2},    {"DB", 3},
                                      {"H", 4},     {"ZWNJ", 5},  {"ZWJ", 6},
                                      {"SM", 8},    {"GB", 10},   {"DOTTEDCIRCLE", 11},
                                      {"A", 9},     {"Ra", 15},   {"CS", 18},
                                      {"VAbv", 20}, {"VBlw", 21}, {"VPre", 22},
                                      {"VPst", 23}, {"As", 32},   {"MH", 35},
                                      {"MR", 36},   {"MW", 37},   {"MY", 38},
                                      {"PT", 39},   {"VS", 40},   {"ML", 41}},
                                     R"(
j = ZWJ|ZWNJ;
k = (Ra As H);
c = C|Ra;
medial_group = MY? As? MR? ((MW MH? ML? | MH ML? | ML) As?)?;
main_vowel_group = (VPre.VS?)* VAbv* VBlw* A* (DB As?)?;
post_vowel_group = VPst MH? ML? As* VAbv* A* (DB As?)?;
pwo_tone_group = PT A* DB? As?;
complex_syllable_tail = As* medial_group main_vowel_group post_vowel_group* pwo_tone_group* SM* j?;
syllable_tail = (H (c|IV).VS?)* (H | complex_syllable_tail);
consonant_syllable = (k|CS)? (c|IV|GB|DOTTEDCIRCLE).VS? syllable_tail;
broken_cluster = k? VS? syllable_tail;
other = any;
)",
                                     {{"consonant_syllable", 0}, {"j", 2}, {"broken_cluster", 1}, {"other", 2}}};
    static const GrammarText use{
        {{"O", 0},      {"B", 1},      {"N", 4},      {"GB", 5},     {"CGJ", 6},    {"SUB", 11},   {"H", 12},
         {"HN", 13},    {"ZWNJ", 14},  {"WJ", 16},    {"R", 18},     {"CS", 43},    {"IS", 44},    {"Sk", 48},
         {"G", 49},     {"J", 50},     {"SB", 51},    {"SE", 52},    {"HVM", 53},   {"HM", 54},    {"HR", 55},
         {"FAbv", 24},  {"FBlw", 25},  {"FPst", 26},  {"MAbv", 27},  {"MBlw", 28},  {"MPst", 29},  {"MPre", 30},
         {"CMAbv", 31}, {"CMBlw", 32}, {"VAbv", 33},  {"VBlw", 34},  {"VPst", 35},  {"VPre", 22},  {"VMAbv", 37},
         {"VMBlw", 38}, {"VMPst", 39}, {"VMPre", 23}, {"SMAbv", 41}, {"SMBlw", 42}, {"FMAbv", 45}, {"FMBlw", 46},
         {"FMPst", 47}},
        R"(
h = H | HVM | IS | Sk;
consonant_modifiers = CMAbv* CMBlw* ((h B | SUB) CMAbv* CMBlw*)*;
medial_consonants = MPre? MAbv? MBlw? MPst?;
dependent_vowels = VPre* VAbv* VBlw* VPst* | H;
vowel_modifiers = HVM? VMPre* VMAbv* VMBlw* VMPst*;
final_consonants = FAbv* FBlw* FPst*;
final_modifiers = FMAbv* FMBlw* | FMPst?;
complex_syllable_start = (R | CS)? (B | GB);
complex_syllable_middle = consonant_modifiers medial_consonants dependent_vowels vowel_modifiers (Sk B)*;
complex_syllable_tail = complex_syllable_middle final_consonants final_modifiers;
number_joiner_terminated_cluster_tail = (HN N)* HN;
numeral_cluster_tail = (HN N)+;
symbol_cluster_tail = SMAbv+ SMBlw* | SMBlw+;
virama_terminated_cluster_tail = consonant_modifiers IS;
virama_terminated_cluster = complex_syllable_start virama_terminated_cluster_tail;
sakot_terminated_cluster_tail = complex_syllable_middle Sk;
sakot_terminated_cluster = complex_syllable_start sakot_terminated_cluster_tail;
standard_cluster = complex_syllable_start complex_syllable_tail;
tail = complex_syllable_tail | sakot_terminated_cluster_tail | symbol_cluster_tail | virama_terminated_cluster_tail;
broken_cluster = R? (tail | number_joiner_terminated_cluster_tail | numeral_cluster_tail);
number_joiner_terminated_cluster = N number_joiner_terminated_cluster_tail;
numeral_cluster = N numeral_cluster_tail?;
symbol_cluster = (O | GB | SB) tail?;
hieroglyph_cluster = SB* G HR? HM? SE* (J SB* (G HR? HM? SE*)?)*;
other = any;
)",
        {{"virama_terminated_cluster ZWNJ?", 0},
         {"sakot_terminated_cluster ZWNJ?", 1},
         {"standard_cluster ZWNJ?", 2},
         {"number_joiner_terminated_cluster ZWNJ?", 3},
         {"numeral_cluster ZWNJ?", 4},
         {"symbol_cluster ZWNJ?", 5},
         {"hieroglyph_cluster ZWNJ?", 6},
         {"broken_cluster ZWNJ?", 7},
         {"other", 8}}};
    switch (g) {
    case Grammar::Indic: return indic;
    case Grammar::Khmer: return khmer;
    case Grammar::Myanmar: return myanmar;
    case Grammar::Use: return use;
    }
    return indic;
}

// --- expressions -----------------------------------------------------------------------------

struct Node {
    enum Kind { Set, Concat, Alt, Star, Plus, Optional } kind = Set;
    std::uint64_t set = 0; // Set: the categories it accepts
    std::vector<std::shared_ptr<const Node>> parts;
};
using NodePtr = std::shared_ptr<const Node>;

class Parser {
public:
    Parser(std::string_view text, const GrammarText& g, const std::map<std::string, NodePtr, std::less<>>& defs)
        : m_s(text), m_g(g), m_defs(defs) {}

    NodePtr parseAll() {
        NodePtr n = alternation();
        skipSpace();
        if (m_at != m_s.size()) fail("unexpected text");
        return n;
    }

private:
    std::string_view m_s;
    std::size_t m_at = 0;
    const GrammarText& m_g;
    const std::map<std::string, NodePtr, std::less<>>& m_defs;

    [[noreturn]] void fail(const char* what) const {
        throw std::logic_error(std::string("syllable grammar: ") + what + " at '" + std::string(m_s.substr(m_at)) +
                               "'");
    }
    void skipSpace() {
        while (m_at < m_s.size() && std::isspace(static_cast<unsigned char>(m_s[m_at])) != 0)
            ++m_at;
    }
    char peek() {
        skipSpace();
        return m_at < m_s.size() ? m_s[m_at] : '\0';
    }
    static NodePtr make(Node::Kind k, std::vector<NodePtr> parts) {
        auto n = std::make_shared<Node>();
        n->kind = k;
        n->parts = std::move(parts);
        return n;
    }
    NodePtr alternation() {
        std::vector<NodePtr> parts{concatenation()};
        while (peek() == '|') {
            ++m_at;
            parts.push_back(concatenation());
        }
        return parts.size() == 1 ? parts[0] : make(Node::Alt, std::move(parts));
    }
    NodePtr concatenation() {
        std::vector<NodePtr> parts{postfix()};
        for (;;) {
            const char c = peek();
            if (c == '.') {
                ++m_at;
                parts.push_back(postfix());
            } else if (c == '(' || std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_') {
                parts.push_back(postfix());
            } else {
                break;
            }
        }
        return parts.size() == 1 ? parts[0] : make(Node::Concat, std::move(parts));
    }
    NodePtr postfix() {
        NodePtr n = atom();
        for (;;) {
            const char c = peek();
            if (c == '*') {
                n = make(Node::Star, {n});
            } else if (c == '+') {
                n = make(Node::Plus, {n});
            } else if (c == '?') {
                n = make(Node::Optional, {n});
            } else {
                break;
            }
            ++m_at;
        }
        return n;
    }
    NodePtr atom() {
        const char c = peek();
        if (c == '(') {
            ++m_at;
            NodePtr n = alternation();
            if (peek() != ')') fail("missing )");
            ++m_at;
            return n;
        }
        const std::size_t start = m_at;
        while (m_at < m_s.size() && (std::isalnum(static_cast<unsigned char>(m_s[m_at])) != 0 || m_s[m_at] == '_'))
            ++m_at;
        const std::string_view name = m_s.substr(start, m_at - start);
        if (name.empty()) fail("expected a name");
        if (name == "any") {
            auto n = std::make_shared<Node>();
            n->set = ~std::uint64_t{0};
            return n;
        }
        for (const auto& [e, v] : m_g.exports) {
            if (e == name) {
                auto n = std::make_shared<Node>();
                n->set = std::uint64_t{1} << v;
                return n;
            }
        }
        if (auto it = m_defs.find(name); it != m_defs.end()) return it->second;
        fail("unknown name");
    }
};

// --- state machines (Thompson's construction; one copy of a definition per use) -------------

struct Machine {
    struct State {
        std::uint64_t set = 0; // letters that lead to `next`
        int next = -1;
        std::vector<int> empty; // moves on no letter
    };
    std::vector<State> states;
    int start = 0;
    int accept = 0;

    int add() {
        states.emplace_back();
        return static_cast<int>(states.size()) - 1;
    }
    // Builds `n` between new states; returns (in, out).
    std::pair<int, int> build(const Node& n) {
        switch (n.kind) {
        case Node::Set: {
            const int a = add(), b = add();
            states[static_cast<std::size_t>(a)].set = n.set;
            states[static_cast<std::size_t>(a)].next = b;
            return {a, b};
        }
        case Node::Concat: {
            std::pair<int, int> whole = build(*n.parts[0]);
            for (std::size_t i = 1; i < n.parts.size(); ++i) {
                const std::pair<int, int> p = build(*n.parts[i]);
                states[static_cast<std::size_t>(whole.second)].empty.push_back(p.first);
                whole.second = p.second;
            }
            return whole;
        }
        case Node::Alt: {
            const int a = add(), b = add();
            for (const NodePtr& part : n.parts) {
                const std::pair<int, int> p = build(*part);
                states[static_cast<std::size_t>(a)].empty.push_back(p.first);
                states[static_cast<std::size_t>(p.second)].empty.push_back(b);
            }
            return {a, b};
        }
        case Node::Star:
        case Node::Plus:
        case Node::Optional: {
            const int a = add(), b = add();
            const std::pair<int, int> p = build(*n.parts[0]);
            states[static_cast<std::size_t>(a)].empty.push_back(p.first);
            states[static_cast<std::size_t>(p.second)].empty.push_back(b);
            if (n.kind != Node::Plus) states[static_cast<std::size_t>(a)].empty.push_back(b);
            if (n.kind != Node::Optional) states[static_cast<std::size_t>(p.second)].empty.push_back(p.first);
            return {a, b};
        }
        }
        return {0, 0};
    }

    void close(std::vector<int>& set, std::vector<std::uint32_t>& seen, std::uint32_t mark) const {
        for (std::size_t i = 0; i < set.size(); ++i) {
            for (int e : states[static_cast<std::size_t>(set[i])].empty) {
                if (seen[static_cast<std::size_t>(e)] == mark) continue;
                seen[static_cast<std::size_t>(e)] = mark;
                set.push_back(e);
            }
        }
    }

    // The length of the longest match from `from` (-1: none).
    long longest(std::span<const std::uint8_t> cats, std::size_t from, std::vector<std::uint32_t>& seen,
                 std::uint32_t& mark) const {
        std::vector<int> cur{start}, next;
        seen.assign(states.size(), 0);
        mark = 1;
        seen[static_cast<std::size_t>(start)] = mark;
        close(cur, seen, mark);
        long best = -1;
        const auto accepts = [&](const std::vector<int>& s) {
            for (int x : s) {
                if (x == accept) return true;
            }
            return false;
        };
        if (accepts(cur)) best = 0;
        for (std::size_t i = from; i < cats.size() && !cur.empty(); ++i) {
            const std::uint64_t bit = std::uint64_t{1} << (cats[i] & 63);
            ++mark;
            next.clear();
            for (int s : cur) {
                const State& st = states[static_cast<std::size_t>(s)];
                if (st.next >= 0 && (st.set & bit) != 0 && seen[static_cast<std::size_t>(st.next)] != mark) {
                    seen[static_cast<std::size_t>(st.next)] = mark;
                    next.push_back(st.next);
                }
            }
            close(next, seen, mark);
            cur.swap(next);
            if (accepts(cur)) best = static_cast<long>(i - from + 1);
        }
        return best;
    }
};

struct Compiled {
    std::vector<Machine> rules;
    std::vector<std::uint8_t> kinds;
};

Compiled compile(const GrammarText& g) {
    std::map<std::string, NodePtr, std::less<>> defs;
    std::string_view text = g.definitions;
    while (!text.empty()) {
        const std::size_t semi = text.find(';');
        if (semi == std::string_view::npos) break;
        const std::string_view line = text.substr(0, semi);
        text.remove_prefix(semi + 1);
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        std::string_view name = line.substr(0, eq);
        while (!name.empty() && std::isspace(static_cast<unsigned char>(name.front())) != 0)
            name.remove_prefix(1);
        while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back())) != 0)
            name.remove_suffix(1);
        defs[std::string(name)] = Parser(line.substr(eq + 1), g, defs).parseAll();
    }
    Compiled c;
    for (const auto& [rule, kind] : g.rules) {
        c.kinds.push_back(kind);
        const NodePtr n = Parser(rule, g, defs).parseAll();
        Machine m;
        const std::pair<int, int> p = m.build(*n);
        m.start = p.first;
        m.accept = p.second;
        c.rules.push_back(std::move(m));
    }
    return c;
}

const Compiled& compiled(Grammar g) {
    static const Compiled indic = compile(grammarText(Grammar::Indic));
    static const Compiled khmer = compile(grammarText(Grammar::Khmer));
    static const Compiled myanmar = compile(grammarText(Grammar::Myanmar));
    static const Compiled use = compile(grammarText(Grammar::Use));
    switch (g) {
    case Grammar::Indic: return indic;
    case Grammar::Khmer: return khmer;
    case Grammar::Myanmar: return myanmar;
    case Grammar::Use: return use;
    }
    return indic;
}

} // namespace

void findSyllables(Grammar grammar, std::span<const std::uint8_t> categories, std::span<std::uint8_t> syllables) {
    const Compiled& c = compiled(grammar);
    std::vector<std::uint32_t> seen;
    std::uint32_t mark = 0;
    unsigned serial = 1;
    std::size_t at = 0;
    while (at < categories.size()) {
        long best = -1;
        std::size_t kind = c.rules.size() - 1;
        for (std::size_t r = 0; r < c.rules.size(); ++r) {
            const long len = c.rules[r].longest(categories, at, seen, mark);
            if (len > best) {
                best = len;
                kind = r;
            }
        }
        const std::size_t end = at + static_cast<std::size_t>(std::max<long>(best, 1));
        for (std::size_t i = at; i < end && i < syllables.size(); ++i)
            syllables[i] = static_cast<std::uint8_t>((serial << 4) | c.kinds[kind]);
        if (++serial == 16) serial = 1;
        at = end;
    }
}

} // namespace px::text::detail

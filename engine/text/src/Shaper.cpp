#include "px/text/Shaper.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <list>
#include <string>
#include <unordered_map>

// The order of everything here follows HarfBuzz (hb-ot-shape.cc,
// hb-ot-layout-gsubgpos.hh, hb-ot-shaper-arabic.cc, hb-ot-shape-normalize.cc),
// so a font's rules do what its maker saw them do in a browser. Where a step
// is simpler than HarfBuzz's, a comment says so.
namespace px::text {
namespace {

using project::GlyphId;
using project::Lookup;
using project::LookupKind;
using project::OutlineFont;
using project::Subtable;

// Glyph properties, as OpenType's GDEF gives them (HarfBuzz's values).
constexpr std::uint16_t kBase = 0x02;
constexpr std::uint16_t kLigature = 0x04;
constexpr std::uint16_t kMark = 0x08;
constexpr std::uint16_t kIgnoreFlags = 0x0E; // lookup flags: skip bases, ligatures, marks
constexpr std::uint16_t kUseMarkFilter = 0x10;
constexpr std::uint16_t kMarkAttachType = 0xFF00;
constexpr std::uint16_t kRightToLeftFlag = 0x01;

// Masks: which features apply to a glyph.
constexpr std::uint32_t kGlobal = 1u << 0;
constexpr std::uint32_t kRtlm = 1u << 8;
// Arabic joining forms (one bit each, in this order).
enum Action : std::uint8_t { None, Isol, Fina, Fin2, Fin3, Medi, Med2, Init };
constexpr std::array<std::uint32_t, 8> kFormTags{0,
                                                 project::tag("isol"),
                                                 project::tag("fina"),
                                                 project::tag("fin2"),
                                                 project::tag("fin3"),
                                                 project::tag("medi"),
                                                 project::tag("med2"),
                                                 project::tag("init")};
std::uint32_t tagOf(std::string_view t) {
    std::uint32_t v = 0;
    for (std::size_t i = 0; i < 4; ++i)
        v = (v << 8) | (i < t.size() ? static_cast<unsigned char>(t[i]) : 0x20u);
    return v;
}
std::uint32_t formMask(std::uint8_t action) { return action == None ? 0 : 1u << action; }

constexpr int kMaxNesting = 16;     // rules calling rules
constexpr std::size_t kMaxRun = 32; // marks reordered at once (HarfBuzz's HB_OT_SHAPE_MAX_COMBINING_MARKS)

struct Item {
    char32_t codepoint = 0; // the character it came from (the first, for a ligature)
    GlyphId glyph = 0;
    std::uint32_t cluster = 0;
    std::uint32_t mask = 0;
    std::uint16_t props = 0; // kBase, kLigature, kMark | mark attachment class << 8
    std::uint8_t ligId = 0;
    std::uint8_t ligComp = 0;  // for marks and components: which part of a ligature
    std::uint8_t ligCount = 1; // for ligatures: how many parts
    bool ligBase = false;      // a ligature glyph (ligCount is its own)
    bool multiplied = false;   // one of several letters one became
    bool ignorable = false;    // drawn as nothing (removed at the end)
    bool zwj = false;
    bool zwnj = false;
    bool hidden = false;
    bool tab = false;
    bool unicodeMark = false; // a mark by its character (Mn, Mc, Me)
    std::uint8_t ccc = 0;     // modified combining class
    std::uint8_t action = None;
    std::int32_t advance = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t chain = 0;  // attached to the glyph this far away
    std::uint8_t attach = 0; // 1: as a mark, 2: cursive
};

std::uint8_t ligComp(const Item& it) { return it.ligBase ? 0 : it.ligComp; }
std::uint8_t ligCount(const Item& it) { return (it.props & kLigature) != 0 && it.ligBase ? it.ligCount : 1; }
void setMarkLig(Item& it, std::uint8_t id, unsigned comp) {
    it.ligId = id;
    it.ligBase = false;
    it.ligComp = static_cast<std::uint8_t>(comp & 0x0F);
}

// HarfBuzz's modified combining classes: Hebrew and Arabic points in the
// order they are drawn, not Unicode's (hb-unicode.cc).
int modifiedClass(char32_t c) {
    const int ccc = combiningClass(c);
    static constexpr std::array<std::uint8_t, 37> kHebrewArabic{
        0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  // 0-9 unchanged
        22, 15, 16, 17, 23, 18, 19, 20, 21, 14, // 10-19
        24, 12, 25, 13, 10, 11, 26,             // 20-26 (Hebrew)
        28, 29, 30, 31, 32, 33, 27, 34, 35,     // 27-35 (Arabic: shadda first)
        36};                                    // 36 (Syriac)
    if (ccc < static_cast<int>(kHebrewArabic.size())) return kHebrewArabic[static_cast<std::size_t>(ccc)];
    switch (ccc) {
    case 84: return 0;  // Telugu length mark
    case 91: return 0;  // Telugu ai length mark
    case 103: return 3; // Thai sara u
    case 130: return 132;
    case 132: return 131;
    default: return ccc;
    }
}

bool isModifierCombiningMark(char32_t c) {
    switch (c) {
    case 0x0654:
    case 0x0655:
    case 0x0658:
    case 0x06DC:
    case 0x06E3:
    case 0x06E7:
    case 0x06E8:
    case 0x08CA:
    case 0x08CB:
    case 0x08CD:
    case 0x08CE:
    case 0x08CF:
    case 0x08D3:
    case 0x08F3: return true;
    default: return false;
    }
}

// Scripts whose letters join (shaped with the Arabic state machine).
bool joiningScript(Script s) {
    const std::string_view code = scriptCode(s);
    static constexpr std::array<std::string_view, 12> kJoining{"Arab", "Syrc", "Mong", "Nkoo", "Phag", "Mand",
                                                               "Mani", "Phlp", "Adlm", "Rohg", "Sogd", "Chrs"};
    return std::find(kJoining.begin(), kJoining.end(), code) != kJoining.end();
}

// --- Arabic joining (hb-ot-shaper-arabic.cc) ------------------------------------------------

enum JoiningColumn : std::uint8_t { JU, JL, JR, JD, JAlaph, JDalathRish, JNone, JT };

JoiningColumn joiningColumn(char32_t c) {
    if (c == 0x0710) return JAlaph;
    if (c == 0x0715 || c == 0x0716 || c == 0x072A || c == 0x072F) return JDalathRish;
    switch (joining(c)) {
    case Joining::None: return JU;
    case Joining::Left: return JL;
    case Joining::Right: return JR;
    case Joining::Dual:
    case Joining::Causing: return JD;
    case Joining::Transparent: return JT;
    }
    return JU;
}

struct JoiningEntry {
    std::uint8_t prevAction;
    std::uint8_t currAction;
    std::uint8_t nextState;
};
// States 0-6 by columns U, L, R, D, ALAPH, DALATH_RISH.
constexpr JoiningEntry kJoiningStates[7][6] = {
    // 0: the letter before does not join
    {{None, None, 0}, {None, Isol, 2}, {None, Isol, 1}, {None, Isol, 2}, {None, Isol, 1}, {None, Isol, 6}},
    // 1: the letter before joins only on its other side (R, or an alaph alone)
    {{None, None, 0}, {None, Isol, 2}, {None, Isol, 1}, {None, Isol, 2}, {None, Fin2, 5}, {None, Isol, 6}},
    // 2: the letter before (D or L) stands alone and would join
    {{None, None, 0}, {None, Isol, 2}, {Init, Fina, 1}, {Init, Fina, 3}, {Init, Fina, 4}, {Init, Fina, 6}},
    // 3: the letter before (D) is final and would join
    {{None, None, 0}, {None, Isol, 2}, {Medi, Fina, 1}, {Medi, Fina, 3}, {Medi, Fina, 4}, {Medi, Fina, 6}},
    // 4: the letter before is a final alaph
    {{None, None, 0}, {None, Isol, 2}, {Med2, Isol, 1}, {Med2, Isol, 2}, {Med2, Fin2, 5}, {Med2, Isol, 6}},
    // 5: the letter before is an alaph in its second or third final form
    {{None, None, 0}, {None, Isol, 2}, {Isol, Isol, 1}, {Isol, Isol, 2}, {Isol, Fin2, 5}, {Isol, Isol, 6}},
    // 6: the letter before is a dalath or rish
    {{None, None, 0}, {None, Isol, 2}, {None, Isol, 1}, {None, Isol, 2}, {None, Fin3, 5}, {None, Isol, 6}},
};

void joinLetters(std::vector<Item>& items, std::span<const char32_t> text, std::size_t start, std::size_t end) {
    unsigned state = 0;
    for (std::size_t i = start; i > 0; --i) { // the letter before the run
        const JoiningColumn c = joiningColumn(text[i - 1]);
        if (c == JT) continue;
        state = kJoiningStates[state][c].nextState;
        break;
    }
    std::size_t prev = items.size();
    for (std::size_t i = 0; i < items.size(); ++i) {
        const JoiningColumn c = joiningColumn(items[i].codepoint);
        if (c == JT) {
            items[i].action = None;
            continue;
        }
        const JoiningEntry& e = kJoiningStates[state][c];
        if (e.prevAction != None && prev != items.size()) items[prev].action = e.prevAction;
        items[i].action = e.currAction;
        prev = i;
        state = e.nextState;
    }
    for (std::size_t i = end; i < text.size(); ++i) { // the letter after the run
        const JoiningColumn c = joiningColumn(text[i]);
        if (c == JT) continue;
        const JoiningEntry& e = kJoiningStates[state][c];
        if (e.prevAction != None && prev != items.size()) items[prev].action = e.prevAction;
        break;
    }
}

// --- The plan: which rules run, in which stages, on which letters ----------------------------

struct PlannedLookup {
    std::uint16_t index = 0;
    std::uint32_t mask = 0;
    bool autoZwj = true;
};

struct FeatureWanted {
    std::uint32_t tag;
    int stage;
    std::uint32_t mask;
    bool manualZwj;
};

const project::ScriptFeatures* chooseScript(const std::vector<project::ScriptFeatures>& scripts, std::uint32_t wanted) {
    // HarfBuzz's order: the script, then the default, then Latin.
    const std::array<std::uint32_t, 4> order{wanted, project::tag("DFLT"), project::tag("dflt"), project::tag("latn")};
    for (std::uint32_t t : order) {
        if (t == 0) continue;
        for (const project::ScriptFeatures& s : scripts) {
            if (s.tag == t) return &s;
        }
    }
    return nullptr;
}

// Indic scripts are tried with their new tags first ("dev2", then "deva").
std::uint32_t newIndicTag(std::string_view code) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 9> kNew{{{"Deva", "dev2"},
                                                                                        {"Beng", "bng2"},
                                                                                        {"Guru", "gur2"},
                                                                                        {"Gujr", "gjr2"},
                                                                                        {"Orya", "ory2"},
                                                                                        {"Taml", "tml2"},
                                                                                        {"Telu", "tel2"},
                                                                                        {"Knda", "knd2"},
                                                                                        {"Mlym", "mlm2"}}};
    for (const auto& [c, t] : kNew) {
        if (c == code)
            return (static_cast<std::uint32_t>(t[0]) << 24) | (static_cast<std::uint32_t>(t[1]) << 16) |
                   (static_cast<std::uint32_t>(t[2]) << 8) | static_cast<std::uint32_t>(t[3]);
    }
    return 0;
}

const project::ScriptFeatures* findScript(const std::vector<project::ScriptFeatures>& scripts, Script script) {
    if (const std::uint32_t t = newIndicTag(scriptCode(script)); t != 0) {
        for (const project::ScriptFeatures& s : scripts) {
            if (s.tag == t) return &s;
        }
    }
    return chooseScript(scripts, scriptTag(script));
}

// The stages of one table: lookups in each, sorted by number.
std::vector<std::vector<PlannedLookup>> planTable(const std::vector<project::ScriptFeatures>& scripts, Script script,
                                                  const std::vector<FeatureWanted>& wanted, std::size_t lookupCount) {
    std::vector<std::vector<PlannedLookup>> stages;
    const project::ScriptFeatures* chosen = findScript(scripts, script);
    if (chosen == nullptr) return stages;
    for (const FeatureWanted& w : wanted) {
        for (const project::FeatureLookups& f : chosen->features) {
            if (f.tag != w.tag) continue;
            if (stages.size() <= static_cast<std::size_t>(w.stage))
                stages.resize(static_cast<std::size_t>(w.stage) + 1);
            std::vector<PlannedLookup>& stage = stages[static_cast<std::size_t>(w.stage)];
            for (std::uint16_t l : f.lookups) {
                if (l >= lookupCount) continue;
                auto it =
                    std::find_if(stage.begin(), stage.end(), [&](const PlannedLookup& p) { return p.index == l; });
                if (it == stage.end()) {
                    stage.push_back({l, w.mask, !w.manualZwj});
                } else {
                    it->mask |= w.mask;
                    it->autoZwj = it->autoZwj && !w.manualZwj;
                }
            }
        }
    }
    for (auto& stage : stages) {
        std::sort(stage.begin(), stage.end(),
                  [](const PlannedLookup& a, const PlannedLookup& b) { return a.index < b.index; });
    }
    return stages;
}

bool hasFeature(const std::vector<project::ScriptFeatures>& scripts, Script script, std::uint32_t tag) {
    const project::ScriptFeatures* chosen = findScript(scripts, script);
    if (chosen == nullptr) return false;
    return std::any_of(chosen->features.begin(), chosen->features.end(),
                       [&](const project::FeatureLookups& f) { return f.tag == tag && !f.lookups.empty(); });
}

// --- Applying rules (hb-ot-layout-gsubgpos.hh) ------------------------------------------------

template <typename T>
const T* findSorted(const std::vector<T>& v, GlyphId g) {
    auto it = std::lower_bound(v.begin(), v.end(), g, [](const T& a, GlyphId b) { return a.glyph < b; });
    return it != v.end() && it->glyph == g ? &*it : nullptr;
}

class Engine {
public:
    Engine(const OutlineFont& font, std::vector<Item>& items, bool rightToLeft)
        : m_font(font), m_t(font.shaping), m_items(items), m_rtl(rightToLeft) {
        m_ops = static_cast<long>(std::max<std::size_t>(16384, items.size() * 64));
        m_maxLength = std::max<std::size_t>(256, items.size() * 8);
    }

    void substitute(const std::vector<std::vector<PlannedLookup>>& stages) {
        m_gpos = false;
        for (const auto& stage : stages) {
            for (const PlannedLookup& p : stage)
                runLookup(p);
        }
    }
    void position(const std::vector<std::vector<PlannedLookup>>& stages) {
        m_gpos = true;
        for (const auto& stage : stages) {
            for (const PlannedLookup& p : stage)
                runLookup(p);
        }
    }

private:
    const OutlineFont& m_font;
    const project::ShapingTables& m_t;
    std::vector<Item>& m_items;
    bool m_rtl;
    bool m_gpos = false;
    long m_ops = 0;
    std::size_t m_maxLength = 0;
    std::uint32_t m_serial = 0;
    // The rule running now.
    std::uint32_t m_mask = 0;
    bool m_autoZwj = true;
    std::uint16_t m_flags = 0;
    std::uint16_t m_filter = project::kNoSet;

    const Lookup& lookup(std::uint16_t i) const { return m_gpos ? m_t.positions[i] : m_t.substitutions[i]; }
    std::size_t lookupCount() const { return m_gpos ? m_t.positions.size() : m_t.substitutions.size(); }
    bool inSet(std::uint16_t set, GlyphId g) const { return set < m_t.sets.size() && m_t.sets[set].contains(g); }

    bool checkProperty(const Item& it, std::uint16_t flags) const {
        if ((it.props & flags & kIgnoreFlags) != 0) return false;
        if ((it.props & kMark) != 0) {
            if ((flags & kUseMarkFilter) != 0) return inSet(m_filter, it.glyph);
            if ((flags & kMarkAttachType) != 0) return (flags & kMarkAttachType) == (it.props & kMarkAttachType);
        }
        return true;
    }

    // A search for the next (or previous) letter a rule looks at.
    struct Matcher {
        std::uint16_t flags = 0;
        std::uint32_t mask = ~0u;
        bool ignoreZwnj = false;
        bool ignoreZwj = true;
    };
    enum class Skip { No, Yes, Maybe };
    Skip maySkip(const Matcher& m, const Item& it) const {
        if (!checkProperty(it, m.flags)) return Skip::Yes;
        if (it.ignorable && (m.ignoreZwnj || !it.zwnj) && (m.ignoreZwj || !it.zwj)) return Skip::Maybe;
        return Skip::No;
    }
    // Context matching (the letters before and after a rule's input) or not
    // (its input: HarfBuzz's iter_input).
    Matcher matcher(bool context) const {
        Matcher m;
        m.flags = m_flags;
        m.mask = context ? ~0u : m_mask;
        m.ignoreZwnj = m_gpos || context; // HarfBuzz: GPOS, or context with automatic ZWNJ
        m.ignoreZwj = context || m_autoZwj;
        return m;
    }
    // The next letter after `i` that `match` accepts (-1: none).
    template <typename F>
    long next(const Matcher& m, std::size_t i, F&& match) const {
        for (std::size_t j = i + 1; j < m_items.size(); ++j) {
            const Skip s = maySkip(m, m_items[j]);
            if (s == Skip::Yes) continue;
            const int r = (m_items[j].mask & m.mask) == 0 ? 0 : match(m_items[j]); // 0 no, 1 yes, 2 maybe
            if (r == 1 || (r == 2 && s == Skip::No)) return static_cast<long>(j);
            if (s == Skip::No) return -1;
        }
        return -1;
    }
    template <typename F>
    long prev(const Matcher& m, std::size_t i, F&& match) const {
        for (std::size_t j = i; j > 0; --j) {
            const Item& it = m_items[j - 1];
            const Skip s = maySkip(m, it);
            if (s == Skip::Yes) continue;
            const int r = (it.mask & m.mask) == 0 ? 0 : match(it);
            if (r == 1 || (r == 2 && s == Skip::No)) return static_cast<long>(j - 1);
            if (s == Skip::No) return -1;
        }
        return -1;
    }

    void runLookup(const PlannedLookup& p) {
        if (p.index >= lookupCount()) return;
        const Lookup& l = lookup(p.index);
        m_mask = p.mask;
        m_autoZwj = p.autoZwj;
        m_flags = l.flags;
        m_filter = l.markFilter;
        if (l.kind == LookupKind::ReverseChain) {
            for (std::size_t i = m_items.size(); i > 0 && m_ops > 0; --i) {
                const Item& it = m_items[i - 1];
                if ((it.mask & m_mask) != 0 && checkProperty(it, m_flags)) (void)reverseChain(l, i - 1);
            }
            return;
        }
        std::size_t i = 0;
        while (i < m_items.size() && m_ops > 0) {
            const Item& it = m_items[i];
            std::size_t after = i;
            if ((it.mask & m_mask) != 0 && checkProperty(it, m_flags) && applyOnce(p.index, i, 0, after)) {
                i = after;
            } else {
                ++i;
            }
        }
    }

    // One rule at one letter (its first subtable that applies).
    bool applyOnce(std::uint16_t index, std::size_t i, int depth, std::size_t& after) {
        if (--m_ops <= 0) return false;
        const Lookup& l = lookup(index);
        for (const Subtable& s : l.subtables) {
            if (applySubtable(l, s, i, depth, after)) return true;
        }
        return false;
    }

    bool applySubtable(const Lookup& l, const Subtable& s, std::size_t i, int depth, std::size_t& after) {
        Item& it = m_items[i];
        switch (l.kind) {
        case LookupKind::Single: {
            auto f = std::lower_bound(s.singles.begin(), s.singles.end(), it.glyph,
                                      [](const auto& a, GlyphId g) { return a.first < g; });
            if (f == s.singles.end() || f->first != it.glyph) return false;
            setGlyph(it, f->second, 0, false, false);
            after = i + 1;
            return true;
        }
        case LookupKind::Multiple: {
            auto f = std::lower_bound(s.sequences.begin(), s.sequences.end(), it.glyph,
                                      [](const auto& a, GlyphId g) { return a.first < g; });
            if (f == s.sequences.end() || f->first != it.glyph) return false;
            const std::vector<GlyphId>& seq = f->second;
            if (seq.size() == 1) {
                setGlyph(it, seq[0], 0, false, false);
                after = i + 1;
                return true;
            }
            if (seq.empty()) { // OpenType forbids it, Uniscribe allows it: the letter goes
                m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(i));
                after = i;
                return true;
            }
            if (m_items.size() + seq.size() > m_maxLength) return false;
            const Item original = it;
            const std::uint16_t guess = (original.props & kLigature) != 0 ? kBase : 0;
            std::vector<Item> out(seq.size(), original);
            for (std::size_t k = 0; k < seq.size(); ++k) {
                if (original.ligId == 0) setMarkLig(out[k], 0, static_cast<unsigned>(k));
                setGlyph(out[k], seq[k], guess, false, true);
            }
            m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(i));
            m_items.insert(m_items.begin() + static_cast<std::ptrdiff_t>(i), out.begin(), out.end());
            after = i + seq.size();
            return true;
        }
        case LookupKind::Ligature: {
            auto range = std::equal_range(s.ligatures.begin(), s.ligatures.end(), it.glyph, LigatureFirst{});
            for (auto r = range.first; r != range.second; ++r) {
                std::vector<std::size_t> positions;
                unsigned total = 0;
                const auto& comps = r->components;
                if (!matchInput(i, comps.size(), false, positions, total,
                                [&](std::size_t k, const Item& x) { return x.glyph == comps[k]; })) {
                    continue;
                }
                after = ligate(positions, total, r->glyph);
                return true;
            }
            return false;
        }
        case LookupKind::Context:
        case LookupKind::ContextPosition: return applyContext(s, i, depth, after);
        case LookupKind::ReverseChain: return false; // only as a rule of its own (runLookup)
        case LookupKind::SinglePosition: {
            auto f = std::lower_bound(s.values.begin(), s.values.end(), it.glyph,
                                      [](const auto& a, GlyphId g) { return a.first < g; });
            if (f == s.values.end() || f->first != it.glyph) return false;
            addValue(it, f->second);
            after = i + 1;
            return true;
        }
        case LookupKind::PairPosition: return applyPair(s, i, after);
        case LookupKind::Cursive: return applyCursive(l, s, i, after);
        case LookupKind::MarkToBase:
        case LookupKind::MarkToLigature:
        case LookupKind::MarkToMark: return applyMark(l, s, i, after);
        }
        return false;
    }

    struct LigatureFirst {
        bool operator()(const project::LigatureRule& a, GlyphId g) const { return a.components.front() < g; }
        bool operator()(GlyphId g, const project::LigatureRule& a) const { return g < a.components.front(); }
    };

    // HarfBuzz's _set_glyph_class: the new letter's kind from the font (its
    // GDEF class), or the old one's when the font does not say.
    void setGlyph(Item& it, GlyphId g, std::uint16_t guess, bool ligature, bool component) {
        it.glyph = g;
        if (ligature) it.multiplied = false;
        if (component) it.multiplied = true;
        const project::OutlineGlyph& og = m_font.glyphs[g];
        switch (og.kind) {
        case project::GlyphKind::Base: it.props = kBase; break;
        case project::GlyphKind::Ligature: it.props = kLigature; break;
        case project::GlyphKind::Mark:
            it.props = static_cast<std::uint16_t>(kMark | (static_cast<std::uint16_t>(og.markClass) << 8));
            break;
        case project::GlyphKind::Component: it.props = 0; break;
        case project::GlyphKind::Unknown:
            if (guess != 0) it.props = guess;
            break;
        }
    }

    std::uint8_t newLigId() {
        std::uint8_t id = static_cast<std::uint8_t>(++m_serial & 7);
        if (id == 0) id = static_cast<std::uint8_t>(++m_serial & 7);
        return id;
    }

    // match_input: the rest of a rule's input after the letter at `i`.
    template <typename F>
    bool matchInput(std::size_t i, std::size_t count, bool context, std::vector<std::size_t>& positions,
                    unsigned& total, F&& match) {
        positions.assign(1, i);
        const Matcher m = matcher(context);
        const std::uint8_t firstId = m_items[i].ligId;
        const std::uint8_t firstComp = ligComp(m_items[i]);
        int ligBase = 0; // 0 not checked, 1 may not skip, 2 may skip
        total = 0;
        std::size_t at = i;
        for (std::size_t k = 1; k < count; ++k) {
            const long j = next(m, at, [&](const Item& x) { return match(k, x) ? 1 : 0; });
            if (j < 0) return false;
            at = static_cast<std::size_t>(j);
            positions.push_back(at);
            const Item& x = m_items[at];
            const std::uint8_t thisId = x.ligId;
            const std::uint8_t thisComp = ligComp(x);
            if (firstId != 0 && firstComp != 0) {
                // Parts of a ligature ligate only with parts of the same ligature component...
                if (firstId != thisId || firstComp != thisComp) {
                    // ...unless they hang on a ligature this rule skips.
                    if (ligBase == 0) {
                        bool found = false;
                        std::size_t b = i;
                        while (b > 0 && m_items[b - 1].ligId == firstId) {
                            --b;
                            if (ligComp(m_items[b]) == 0) {
                                found = true;
                                break;
                            }
                        }
                        ligBase = found && maySkip(m, m_items[b]) == Skip::Yes ? 2 : 1;
                    }
                    if (ligBase == 1) return false;
                }
            } else if (thisId != 0 && thisComp != 0 && thisId != firstId) {
                return false;
            }
            total += ligCount(x);
        }
        total += ligCount(m_items[i]);
        return true;
    }

    // ligate_input: letters at `positions` become `glyph`; marks between
    // them stay, remembering which part of the ligature they belong to.
    std::size_t ligate(const std::vector<std::size_t>& positions, unsigned total, GlyphId glyph) {
        const std::size_t count = positions.size();
        bool baseLigature = (m_items[positions[0]].props & kBase) != 0;
        bool markLigature = (m_items[positions[0]].props & kMark) != 0;
        for (std::size_t k = 1; k < count; ++k) {
            if ((m_items[positions[k]].props & kMark) == 0) {
                baseLigature = false;
                markLigature = false;
                break;
            }
        }
        const bool isLigature = !baseLigature && !markLigature;
        const std::uint16_t guess = isLigature ? kLigature : 0;
        const std::uint8_t id = markLigature ? 0 : newLigId();
        std::uint8_t lastId = m_items[positions[0]].ligId;
        unsigned lastCount = ligCount(m_items[positions[0]]);
        unsigned soFar = lastCount;
        // One cluster from the first part to the last.
        // Like HarfBuzz's merge_clusters, the range grows to whole clusters at both ends (a mark
        // after the last part joins the ligature's cluster).
        std::size_t from = positions[0];
        std::size_t to = positions[count - 1] + 1;
        while (to < m_items.size() && m_items[to - 1].cluster == m_items[to].cluster)
            ++to;
        while (from > 0 && m_items[from - 1].cluster == m_items[from].cluster)
            --from;
        std::uint32_t cluster = m_items[from].cluster;
        for (std::size_t j = from; j < to; ++j)
            cluster = std::min(cluster, m_items[j].cluster);
        for (std::size_t j = from; j < to; ++j)
            m_items[j].cluster = cluster;
        Item& first = m_items[positions[0]];
        if (!markLigature) {
            first.ligId = id;
            first.ligBase = true;
            first.ligCount = static_cast<std::uint8_t>(std::min(total, 15u));
            first.unicodeMark = false;
        }
        setGlyph(first, glyph, guess, true, false);
        for (std::size_t k = 1; k < count; ++k) {
            for (std::size_t j = positions[k - 1] + 1; j < positions[k]; ++j) {
                if (!isLigature) continue;
                unsigned thisComp = ligComp(m_items[j]);
                if (thisComp == 0) thisComp = lastCount;
                setMarkLig(m_items[j], id, soFar - lastCount + std::min(thisComp, lastCount));
            }
            lastId = m_items[positions[k]].ligId;
            lastCount = ligCount(m_items[positions[k]]);
            soFar += lastCount;
        }
        if (!markLigature && lastId != 0) {
            for (std::size_t j = positions[count - 1] + 1; j < m_items.size(); ++j) {
                if (m_items[j].ligId != lastId) break;
                const unsigned thisComp = ligComp(m_items[j]);
                if (thisComp == 0) break;
                setMarkLig(m_items[j], id, soFar - lastCount + std::min(thisComp, lastCount));
            }
        }
        for (std::size_t k = count; k > 1; --k)
            m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(positions[k - 1]));
        return positions[count - 1] - (count - 1) + 1;
    }

    bool matchBacktrack(const project::ContextRule& r, std::size_t i) const {
        const Matcher m = matcher(true);
        std::size_t at = i;
        for (std::uint16_t set : r.backtrack) {
            const long j = prev(m, at, [&](const Item& x) { return inSet(set, x.glyph) ? 1 : 0; });
            if (j < 0) return false;
            at = static_cast<std::size_t>(j);
        }
        return true;
    }
    bool matchLookahead(const project::ContextRule& r, std::size_t last) const {
        const Matcher m = matcher(true);
        std::size_t at = last;
        for (std::uint16_t set : r.lookahead) {
            const long j = next(m, at, [&](const Item& x) { return inSet(set, x.glyph) ? 1 : 0; });
            if (j < 0) return false;
            at = static_cast<std::size_t>(j);
        }
        return true;
    }

    bool applyContext(const Subtable& s, std::size_t i, int depth, std::size_t& after) {
        for (const project::ContextRule& r : s.rules) {
            if (r.input.empty() || !inSet(r.input[0], m_items[i].glyph)) continue;
            std::vector<std::size_t> positions;
            unsigned total = 0;
            if (!matchInput(i, r.input.size(), false, positions, total,
                            [&](std::size_t k, const Item& x) { return inSet(r.input[k], x.glyph); })) {
                continue;
            }
            if (!matchBacktrack(r, i) || !matchLookahead(r, positions.back())) continue;
            after = applyNested(r, positions, depth);
            return true;
        }
        return false;
    }

    // apply_lookup: the rule's rules, at their places in the matched input;
    // the places move when one of them changes the number of letters.
    std::size_t applyNested(const project::ContextRule& r, std::vector<std::size_t> positions, int depth) {
        long end = static_cast<long>(positions.back()) + 1;
        const std::uint16_t savedFlags = m_flags;
        const std::uint16_t savedFilter = m_filter;
        for (const project::NestedLookup& n : r.lookups) {
            const std::size_t idx = n.position;
            if (idx >= positions.size() || depth >= kMaxNesting || m_ops <= 0) continue;
            const std::size_t before = m_items.size();
            if (positions[idx] >= before) continue;
            if (n.lookup >= lookupCount()) continue;
            const Lookup& l = lookup(n.lookup);
            m_flags = l.flags;
            m_filter = l.markFilter;
            std::size_t ignored = 0;
            const bool applied = applyOnce(n.lookup, positions[idx], depth + 1, ignored);
            m_flags = savedFlags;
            m_filter = savedFilter;
            if (!applied) continue;
            long delta = static_cast<long>(m_items.size()) - static_cast<long>(before);
            if (delta == 0) continue;
            end += delta;
            if (end < static_cast<long>(positions[idx])) {
                delta += static_cast<long>(positions[idx]) - end;
                end = static_cast<long>(positions[idx]);
            }
            std::size_t nextIndex = idx + 1;
            long count = static_cast<long>(positions.size());
            if (delta > 0) {
                if (delta + count > 64) break;
                positions.insert(positions.begin() + static_cast<std::ptrdiff_t>(nextIndex),
                                 static_cast<std::size_t>(delta), 0);
                for (std::size_t j = idx + 1; j < nextIndex + static_cast<std::size_t>(delta); ++j)
                    positions[j] = positions[j - 1] + 1;
                for (std::size_t j = nextIndex + static_cast<std::size_t>(delta); j < positions.size(); ++j)
                    positions[j] = static_cast<std::size_t>(static_cast<long>(positions[j]) + delta);
            } else {
                delta = std::max(delta, static_cast<long>(nextIndex) - count);
                // The places after this one that went.
                const std::size_t removeFrom = nextIndex;
                const std::size_t removeCount = static_cast<std::size_t>(-delta);
                positions.erase(positions.begin() + static_cast<std::ptrdiff_t>(removeFrom),
                                positions.begin() + static_cast<std::ptrdiff_t>(removeFrom + removeCount));
                for (std::size_t j = removeFrom; j < positions.size(); ++j)
                    positions[j] = static_cast<std::size_t>(static_cast<long>(positions[j]) + delta);
            }
        }
        return static_cast<std::size_t>(std::clamp<long>(end, 0, static_cast<long>(m_items.size())));
    }

    bool reverseChain(const Lookup& l, std::size_t i) {
        for (const Subtable& s : l.subtables) {
            auto f = std::lower_bound(s.singles.begin(), s.singles.end(), m_items[i].glyph,
                                      [](const auto& a, GlyphId g) { return a.first < g; });
            if (f == s.singles.end() || f->first != m_items[i].glyph || s.rules.empty()) continue;
            const project::ContextRule& r = s.rules.front();
            if (!matchBacktrack(r, i) || !matchLookahead(r, i)) continue;
            setGlyph(m_items[i], f->second, 0, false, false);
            return true;
        }
        return false;
    }

    static void addValue(Item& it, const project::PositionValue& v) {
        it.x += v.x;
        it.y += v.y;
        it.advance += v.advance;
    }

    bool applyPair(const Subtable& s, std::size_t i, std::size_t& after) {
        const GlyphId first = m_items[i].glyph;
        const Matcher m = matcher(false);
        if (!s.pairs.empty()) {
            auto lo = std::lower_bound(s.pairs.begin(), s.pairs.end(), first,
                                       [](const project::PairRule& p, GlyphId g) { return p.first < g; });
            if (lo == s.pairs.end() || lo->first != first) return false;
            const long j = next(m, i, [](const Item&) { return 2; });
            if (j < 0) return false;
            const GlyphId second = m_items[static_cast<std::size_t>(j)].glyph;
            auto f = std::lower_bound(lo, s.pairs.end(), second, [&](const project::PairRule& p, GlyphId g) {
                return p.first == first && p.second < g;
            });
            if (f == s.pairs.end() || f->first != first || f->second != second) return false;
            addValue(m_items[i], f->a);
            addValue(m_items[static_cast<std::size_t>(j)], f->b);
            after = static_cast<std::size_t>(j) + (s.skipSecond ? 1 : 0);
            return true;
        }
        for (const project::PairClasses& c : s.pairClasses) {
            if (!inSet(c.coverage, first)) return false;
            const long j = next(m, i, [](const Item&) { return 2; });
            if (j < 0) return false;
            const std::uint16_t c1 = project::PairClasses::classOf(c.firstClasses, first);
            const std::uint16_t c2 =
                project::PairClasses::classOf(c.secondClasses, m_items[static_cast<std::size_t>(j)].glyph);
            if (c1 >= c.firstCount || c2 >= c.secondCount) return false;
            const std::size_t at = (static_cast<std::size_t>(c1) * c.secondCount + c2) * 2;
            if (at + 1 >= c.values.size()) return false;
            addValue(m_items[i], c.values[at]);
            addValue(m_items[static_cast<std::size_t>(j)], c.values[at + 1]);
            after = static_cast<std::size_t>(j) + (s.skipSecond ? 1 : 0);
            return true;
        }
        return false;
    }

    // reverse_cursive_minor_offset
    void reverseCursive(std::size_t i, std::size_t newParent, int depth) {
        Item& it = m_items[i];
        if (it.chain == 0 || it.attach != 2 || depth > kMaxNesting * 4) return;
        const std::int32_t chain = it.chain;
        it.chain = 0;
        const long j = static_cast<long>(i) + chain;
        if (j < 0 || static_cast<std::size_t>(j) >= m_items.size()) return;
        if (static_cast<std::size_t>(j) == newParent) return;
        reverseCursive(static_cast<std::size_t>(j), newParent, depth + 1);
        m_items[static_cast<std::size_t>(j)].y = -it.y;
        m_items[static_cast<std::size_t>(j)].chain = -chain;
        m_items[static_cast<std::size_t>(j)].attach = 2;
    }

    bool applyCursive(const Lookup& l, const Subtable& s, std::size_t i, std::size_t& after) {
        const project::CursiveGlyph* self = findSorted(s.cursive, m_items[i].glyph);
        if (self == nullptr || !self->entry.present) return false;
        const long pj = prev(matcher(false), i, [](const Item&) { return 2; });
        if (pj < 0) return false;
        const std::size_t p = static_cast<std::size_t>(pj);
        const project::CursiveGlyph* before = findSorted(s.cursive, m_items[p].glyph);
        if (before == nullptr || !before->exit.present) return false;
        Item& a = m_items[p]; // the letter before (in reading order)
        Item& b = m_items[i];
        const std::int32_t exitX = before->exit.x, exitY = before->exit.y;
        const std::int32_t entryX = self->entry.x, entryY = self->entry.y;
        if (!m_rtl) {
            a.advance = exitX + a.x;
            const std::int32_t d = entryX + b.x;
            b.advance -= d;
            b.x -= d;
        } else {
            const std::int32_t d = exitX + a.x;
            a.advance -= d;
            a.x -= d;
            b.advance = entryX + b.x;
        }
        std::size_t child = p, parent = i;
        std::int32_t yOffset = entryY - exitY;
        if ((l.flags & kRightToLeftFlag) == 0) {
            std::swap(child, parent);
            yOffset = -yOffset;
        }
        reverseCursive(child, parent, 0);
        m_items[child].attach = 2;
        m_items[child].chain = static_cast<std::int32_t>(parent) - static_cast<std::int32_t>(child);
        m_items[child].y = yOffset;
        if (m_items[parent].chain == -m_items[child].chain) {
            m_items[parent].chain = 0;
            m_items[parent].y = 0;
        }
        after = i + 1;
        return true;
    }

    // Accepts the first letter of several one became (HarfBuzz's MarkBasePos accept()).
    bool acceptBase(std::size_t j) const {
        const Item& x = m_items[j];
        if (!x.multiplied || ligComp(x) == 0 || j == 0) return true;
        const Item& w = m_items[j - 1];
        return (w.props & kMark) != 0 || !w.multiplied || x.ligId != w.ligId || ligComp(x) != ligComp(w) + 1;
    }

    bool applyMark(const Lookup& l, const Subtable& s, std::size_t i, std::size_t& after) {
        const project::MarkGlyph* mark = findSorted(s.marks, m_items[i].glyph);
        if (mark == nullptr) return false;
        long base = -1;
        if (l.kind == LookupKind::MarkToMark) {
            Matcher m = matcher(false);
            m.flags = static_cast<std::uint16_t>(m_flags & ~kIgnoreFlags);
            base = prev(m, i, [](const Item&) { return 2; });
            if (base < 0 || (m_items[static_cast<std::size_t>(base)].props & kMark) == 0) return false;
        } else {
            // The nearest letter before that is not a mark (marks and joiners are passed over).
            Matcher m = matcher(false);
            m.flags = kMark; // IgnoreMarks
            for (std::size_t j = i; j > 0; --j) {
                const Item& x = m_items[j - 1];
                const Skip sk = maySkip(m, x);
                if (sk == Skip::Yes) continue;
                const bool maskOk = (x.mask & m.mask) != 0;
                if (!(maskOk && sk == Skip::No)) continue;
                if (l.kind == LookupKind::MarkToBase && !acceptBase(j - 1) && findSorted(s.bases, x.glyph) == nullptr) {
                    continue;
                }
                base = static_cast<long>(j - 1);
                break;
            }
            if (base < 0) return false;
        }
        const std::size_t b = static_cast<std::size_t>(base);
        const project::BaseGlyph* target = findSorted(s.bases, m_items[b].glyph);
        if (target == nullptr) return false;
        std::size_t anchorIndex = mark->cls;
        if (l.kind == LookupKind::MarkToLigature) {
            const unsigned comps = std::max<unsigned>(target->components, 1);
            const std::uint8_t markId = m_items[i].ligId;
            const std::uint8_t markComp = ligComp(m_items[i]);
            const std::uint8_t ligId = m_items[b].ligId;
            const unsigned comp =
                ligId != 0 && ligId == markId && markComp > 0 ? std::min<unsigned>(comps, markComp) - 1 : comps - 1;
            anchorIndex = comp * s.markClasses + mark->cls;
        } else if (l.kind == LookupKind::MarkToMark) {
            const Item& a = m_items[i];
            const Item& c = m_items[b];
            const std::uint8_t id1 = a.ligId, id2 = c.ligId, comp1 = ligComp(a), comp2 = ligComp(c);
            bool good = false;
            if (id1 == id2) {
                good = id1 == 0 || comp1 == comp2;
            } else {
                good = (id1 > 0 && comp1 == 0) || (id2 > 0 && comp2 == 0);
            }
            if (!good) return false;
        }
        if (anchorIndex >= target->anchors.size() || !target->anchors[anchorIndex].present) return false;
        const project::Anchor& to = target->anchors[anchorIndex];
        Item& it = m_items[i];
        it.x = to.x - mark->anchor.x;
        it.y = to.y - mark->anchor.y;
        it.attach = 1;
        it.chain = static_cast<std::int32_t>(b) - static_cast<std::int32_t>(i);
        after = i + 1;
        return true;
    }
};

// --- Characters to letters: accents composed or taken apart (hb-ot-shape-normalize.cc) ------

class Normalizer {
public:
    explicit Normalizer(const OutlineFont& font) : m_font(font) {}
    bool has(char32_t c) const { return m_font.glyphOf(c) >= 0; }

    // decompose(): the shortest way the font can show a character.
    bool decomposeInto(char32_t c, bool shortest, std::vector<char32_t>& out, int depth = 0) const {
        char32_t a = 0, b = 0;
        if (depth > 8 || !decompose(c, a, b) || (b != 0 && !has(b))) return false;
        const bool hasA = has(a);
        if (shortest && hasA) {
            out.push_back(a);
            if (b != 0) out.push_back(b);
            return true;
        }
        if (decomposeInto(a, shortest, out, depth + 1)) {
            if (b != 0) out.push_back(b);
            return true;
        }
        if (hasA) {
            out.push_back(a);
            if (b != 0) out.push_back(b);
            return true;
        }
        return false;
    }

    enum class Marks { Plain, Arabic, Hebrew };
    void run(std::vector<Item>& items, Marks marks) const {
        // Round one: take characters apart where the font needs it.
        std::vector<Item> out;
        out.reserve(items.size());
        bool allSimple = true;
        for (std::size_t i = 0; i < items.size(); ++i) {
            const bool simple = !items[i].unicodeMark && (i + 1 >= items.size() || !items[i + 1].unicodeMark);
            if (!simple) allSimple = false;
            const bool shortest = simple; // a letter with marks is taken apart as far as the font allows
            const char32_t c = items[i].codepoint;
            std::vector<char32_t> parts;
            if (!(shortest && has(c)) && decomposeInto(c, shortest, parts)) {
                for (char32_t p : parts) {
                    Item x = items[i];
                    x.codepoint = p;
                    x.unicodeMark = isMark(p);
                    x.ccc = static_cast<std::uint8_t>(x.unicodeMark ? modifiedClass(p) : 0);
                    out.push_back(x);
                }
                if (parts.size() > 1) allSimple = false;
            } else {
                out.push_back(items[i]);
            }
        }
        items = std::move(out);
        // Round two: marks in the order they are drawn.
        for (std::size_t i = 0; i < items.size();) {
            if (items[i].ccc == 0) {
                ++i;
                continue;
            }
            std::size_t end = i + 1;
            while (end < items.size() && items[end].ccc != 0)
                ++end;
            if (end - i <= kMaxRun) {
                std::stable_sort(items.begin() + static_cast<std::ptrdiff_t>(i),
                                 items.begin() + static_cast<std::ptrdiff_t>(end),
                                 [](const Item& a, const Item& b) { return a.ccc < b.ccc; });
                if (marks == Marks::Arabic) reorderArabicMarks(items, i, end);
                if (marks == Marks::Hebrew) reorderHebrewMarks(items, i, end);
            }
            i = end;
        }
        // Round three: put accents back into letters the font has whole.
        if (allSimple || items.empty()) return;
        out.clear();
        out.push_back(items[0]);
        std::size_t starter = 0;
        for (std::size_t i = 1; i < items.size(); ++i) {
            Item& cur = items[i];
            if (cur.unicodeMark && (starter == out.size() - 1 || out.back().ccc < cur.ccc)) {
                const char32_t composed = compose(out[starter].codepoint, cur.codepoint);
                if (composed != 0 && has(composed)) {
                    Item& s = out[starter];
                    const std::uint32_t cluster = std::min(s.cluster, cur.cluster);
                    for (std::size_t k = starter; k < out.size(); ++k)
                        out[k].cluster = std::min(out[k].cluster, cluster);
                    s.codepoint = composed;
                    s.unicodeMark = isMark(composed);
                    s.ccc = static_cast<std::uint8_t>(s.unicodeMark ? modifiedClass(composed) : 0);
                    continue;
                }
            }
            out.push_back(cur);
            if (out.back().ccc == 0) starter = out.size() - 1;
        }
        items = std::move(out);
    }

private:
    const OutlineFont& m_font;

    // reorder_marks_hebrew: patah or qamats, then sheva or hiriq, then meteg
    // (or a mark below): the last two change places (the SBL Hebrew order).
    static void reorderHebrewMarks(std::vector<Item>& items, std::size_t start, std::size_t end) {
        for (std::size_t i = start + 2; i < end; ++i) {
            const unsigned c0 = items[i - 2].ccc, c1 = items[i - 1].ccc, c2 = items[i].ccc;
            if ((c0 == 20 || c0 == 21) && (c1 == 22 || c1 == 23) && (c2 == 25 || c2 == 220)) {
                const std::uint32_t cluster = std::min(items[i - 1].cluster, items[i].cluster);
                items[i - 1].cluster = items[i].cluster = cluster;
                std::swap(items[i - 1], items[i]);
                break;
            }
        }
    }

    // reorder_marks_arabic: hamza and other "modifier" marks right after the letter.
    static void reorderArabicMarks(std::vector<Item>& items, std::size_t start, std::size_t end) {
        std::size_t i = start;
        for (unsigned cc = 220; cc <= 230; cc += 10) {
            while (i < end && items[i].ccc < cc)
                ++i;
            if (i == end) break;
            if (items[i].ccc > cc) continue;
            std::size_t j = i;
            while (j < end && items[j].ccc == cc && isModifierCombiningMark(items[j].codepoint))
                ++j;
            if (i == j) continue;
            std::uint32_t cluster = items[start].cluster;
            for (std::size_t k = start; k < j; ++k)
                cluster = std::min(cluster, items[k].cluster);
            for (std::size_t k = start; k < j; ++k)
                items[k].cluster = cluster;
            std::rotate(items.begin() + static_cast<std::ptrdiff_t>(start),
                        items.begin() + static_cast<std::ptrdiff_t>(i), items.begin() + static_cast<std::ptrdiff_t>(j));
            const std::size_t newStart = start + j - i;
            const std::uint8_t newClass = cc == 220 ? 25 : 26; // still sorted (HarfBuzz's CCC22 and CCC26)
            for (; start < newStart; ++start)
                items[start].ccc = newClass;
            i = j;
        }
    }
};

// --- Marks placed by their combining class, for fonts with no rules for them ------------------
// (hb-ot-shape-fallback.cc, simpler: marks centred above or below their letter.)

enum class Place { Above, Below, AboveLeft, AboveRight, BelowLeft, BelowRight, Centre, None };

Place placeOf(int klass) {
    switch (klass) { // modified classes (Hebrew and Arabic points)
    case 22:
    case 15:
    case 16:
    case 17:
    case 23:
    case 18:
    case 19:
    case 20:
    case 21:
    case 24:
    case 25: return Place::Below;
    case 13: return Place::Above;      // rafe (attached above)
    case 10: return Place::AboveRight; // shin dot
    case 11:
    case 14: return Place::AboveLeft; // sin dot, holam
    case 26: return Place::Above;
    case 12: return Place::Centre; // dagesh: centred, where the font drew it up and down
    case 28:
    case 29:
    case 31:
    case 32:
    case 27:
    case 34:
    case 35:
    case 36: return Place::Above;
    case 30:
    case 33: return Place::Below; // kasratan, kasra
    default: break;
    }
    if (klass >= 200) {
        if (klass == 200 || klass == 202 || klass == 220 || klass == 233 || klass == 218 || klass == 222) {
            return klass == 218 ? Place::BelowLeft : klass == 222 ? Place::BelowRight : Place::Below;
        }
        if (klass == 228) return Place::AboveLeft;
        if (klass == 232 || klass == 216) return Place::AboveRight;
        if (klass == 214 || klass == 230 || klass == 234) return Place::Above;
    }
    return Place::None;
}

void fallbackMarks(const OutlineFont& font, std::vector<Item>& items, bool rightToLeft) {
    const std::int32_t gap = font.unitsPerEm / 16;
    for (std::size_t b = 0; b < items.size(); ++b) {
        if (items[b].unicodeMark) continue;
        const project::OutlineGlyph& base = font.glyphs[items[b].glyph];
        std::int32_t top = base.yMax, bottom = base.yMin;
        std::int32_t pen = 0; // from the base's pen to the mark's (reading order)
        for (std::size_t m = b + 1; m < items.size() && items[m].unicodeMark && items[m].cluster == items[b].cluster;
             ++m) {
            Item& it = items[m];
            if (it.attach != 0 || it.advance != 0) break;
            const project::OutlineGlyph& g = font.glyphs[it.glyph];
            if (g.commands.empty()) continue;
            const Place place = placeOf(it.ccc);
            if (place == Place::None) continue;
            std::int32_t x = 0;
            switch (place) {
            case Place::AboveLeft:
            case Place::BelowLeft: x = base.xMin - g.xMin; break;
            case Place::AboveRight:
            case Place::BelowRight: x = base.xMax - g.xMax; break;
            default: x = base.xMin + ((base.xMax - base.xMin) - (g.xMax - g.xMin)) / 2 - g.xMin; break;
            }
            std::int32_t y = 0;
            if (place == Place::Centre) {
                y = 0;
            } else if (place == Place::Below || place == Place::BelowLeft || place == Place::BelowRight) {
                y = std::min(0, bottom - gap - g.yMax);
                bottom = y + g.yMin;
            } else {
                y = std::max(0, top + gap - g.yMin);
                top = y + g.yMax;
            }
            pen = rightToLeft ? 0 : items[b].advance;
            it.x = x - pen;
            it.y = y;
        }
    }
}

// Widths of spaces a font may lack, in fractions of an em (HarfBuzz's space fallback).
int spaceWidth(char32_t c, int em) {
    switch (c) {
    case 0x2000:
    case 0x2002: return em / 2;
    case 0x2001:
    case 0x2003:
    case 0x3000: return em;
    case 0x2004: return em / 3;
    case 0x2005: return em / 4;
    case 0x2006: return em / 6;
    case 0x2009: return em / 5;
    case 0x200A: return em / 16;
    case 0x205F: return em * 4 / 18;
    default: return -1; // the space's own width
    }
}

} // namespace

std::uint32_t scriptTag(Script script) {
    if (script == kScriptCommon || script == kScriptInherited || script == kScriptUnknown) return 0;
    const std::string_view code = scriptCode(script);
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 9> kSpecial{{{"Hira", "kana"},
                                                                                            {"Laoo", "lao "},
                                                                                            {"Yiii", "yi  "},
                                                                                            {"Nkoo", "nko "},
                                                                                            {"Vaii", "vai "},
                                                                                            {"Mymr", "mym2"},
                                                                                            {"Hrkt", "kana"},
                                                                                            {"Zmth", "math"},
                                                                                            {"Copt", "copt"}}};
    std::string t(code);
    for (const auto& [c, tag] : kSpecial) {
        if (c == code) t = tag;
    }
    if (t.size() != 4) return 0;
    for (char& ch : t) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return (static_cast<std::uint32_t>(static_cast<unsigned char>(t[0])) << 24) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(t[1])) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(t[2])) << 8) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(t[3]));
}

std::vector<Script> resolveScripts(std::span<const char32_t> text) {
    std::vector<Script> out(text.size(), kScriptCommon);
    Script last = kScriptCommon;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const Script s = script(text[i]);
        if (s == kScriptCommon || s == kScriptInherited || s == kScriptUnknown) {
            out[i] = last;
        } else {
            out[i] = s;
            if (last == kScriptCommon) {
                // The neutral characters at the start take the first script found.
                for (std::size_t j = i; j > 0 && out[j - 1] == kScriptCommon; --j)
                    out[j - 1] = s;
            }
            last = s;
        }
    }
    return out;
}

std::vector<ShapedGlyph> shapeRun(const OutlineFont& font, std::span<const char32_t> text, std::size_t start,
                                  std::size_t end, bool rightToLeft, Script runScript) {
    std::vector<ShapedGlyph> result;
    end = std::min(end, text.size());
    if (start >= end || font.glyphs.empty()) return result;
    const bool joins = joiningScript(runScript);

    // Characters, in clusters: a letter with its marks (and joiners) is one.
    std::vector<Item> items;
    items.reserve(end - start + 1);
    for (std::size_t i = start; i < end; ++i) {
        Item it;
        it.codepoint = text[i];
        it.cluster = static_cast<std::uint32_t>(i);
        it.unicodeMark = isMark(text[i]);
        it.ccc = static_cast<std::uint8_t>(it.unicodeMark ? modifiedClass(text[i]) : 0);
        it.zwj = text[i] == 0x200D;
        it.zwnj = text[i] == 0x200C;
        it.ignorable = drawsNothing(text[i]);
        const bool continuation = it.unicodeMark || it.zwj || (text[i] >= 0x1F3FB && text[i] <= 0x1F3FF) ||
                                  (text[i] >= 0xE0020 && text[i] <= 0xE007F);
        if (continuation && !items.empty()) it.cluster = items.back().cluster;
        items.push_back(it);
    }
    // A mark with no letter before it is shown on a dotted circle, if the font has one.
    if (start == 0 && items.front().unicodeMark && font.glyphOf(0x25CC) >= 0) {
        Item circle = items.front();
        circle.codepoint = 0x25CC;
        circle.unicodeMark = false;
        circle.ccc = 0;
        circle.ignorable = false;
        items.insert(items.begin(), circle);
    }
    // HarfBuzz shapes a run in its script's own direction (hb_ensure_native_direction):
    // neutral characters in right-to-left text are shaped left to right, a
    // cluster at a time in reverse, and the other way round.
    const bool targetRightToLeft = rightToLeft;
    {
        const std::string_view code = scriptCode(runScript);
        const bool either = code == "Hung" || code == "Ital" || code == "Runr" || code == "Tfng";
        if (!either && rightToLeftScript(runScript) != rightToLeft) {
            std::vector<Item> flipped;
            flipped.reserve(items.size());
            for (std::size_t e = items.size(); e > 0;) {
                std::size_t s = e - 1;
                while (s > 0 && items[s - 1].cluster == items[e - 1].cluster)
                    --s;
                flipped.insert(flipped.end(), items.begin() + static_cast<std::ptrdiff_t>(s),
                               items.begin() + static_cast<std::ptrdiff_t>(e));
                e = s;
            }
            items = std::move(flipped);
            rightToLeft = !rightToLeft;
        }
    }
    Normalizer(font).run(items, joins                             ? Normalizer::Marks::Arabic
                                : scriptCode(runScript) == "Hebr" ? Normalizer::Marks::Hebrew
                                                                  : Normalizer::Marks::Plain);

    // Letters for the characters.
    const int question = font.glyphOf(U'?');
    const int space = font.glyphOf(U' ');
    for (Item& it : items) {
        char32_t c = it.codepoint;
        if (targetRightToLeft) {
            const char32_t m = mirror(c);
            if (m != 0 && font.glyphOf(m) >= 0) {
                c = m;
                it.codepoint = m;
            } else {
                it.mask |= kRtlm;
            }
        }
        int g = font.glyphOf(c);
        if (g < 0) {
            if (c == U'\t') {
                g = space;
                it.tab = true;
            } else if (category(c) == Category::Zs || c == 0x2007 || c == 0x2008) {
                g = space;
            } else if (it.ignorable) {
                g = 0;
            } else if (category(c) == Category::Mn || category(c) == Category::Me) {
                // A mark the font lacks: a '?' on top of the letter would only be in the way.
                g = -1;
            } else {
                g = question;
            }
            if (g < 0) {
                g = 0;
                it.hidden = true;
            }
        }
        it.glyph = static_cast<GlyphId>(g);
        it.mask |= kGlobal;
        const project::OutlineGlyph& og = font.glyphs[it.glyph];
        switch (og.kind) {
        case project::GlyphKind::Base: it.props = kBase; break;
        case project::GlyphKind::Ligature: it.props = kLigature; break;
        case project::GlyphKind::Mark:
            it.props = static_cast<std::uint16_t>(kMark | (static_cast<std::uint16_t>(og.markClass) << 8));
            break;
        case project::GlyphKind::Component: it.props = 0; break;
        case project::GlyphKind::Unknown: it.props = category(c) == Category::Mn ? kMark : kBase; break;
        }
    }

    // Joining forms.
    const project::ShapingTables& t = font.shaping;
    if (joins) {
        joinLetters(items, text, start, end);
        for (Item& it : items)
            it.mask |= formMask(it.action);
    }

    // The font's letter rules (GSUB), stage by stage.
    {
        std::vector<FeatureWanted> wanted;
        const std::uint32_t g = kGlobal;
        wanted.push_back({project::tag("RQD "), 0, g, false});
        if (rightToLeft) {
            wanted.push_back({project::tag("rtla"), 1, g, false});
            wanted.push_back({project::tag("rtlm"), 1, kRtlm, false});
        } else {
            wanted.push_back({project::tag("ltra"), 1, g, false});
            wanted.push_back({project::tag("ltrm"), 1, g, false});
        }
        if (joins) {
            wanted.push_back({project::tag("ccmp"), 2, g, true});
            wanted.push_back({project::tag("locl"), 2, g, true});
            for (std::uint8_t a = Isol; a <= Init; ++a)
                wanted.push_back({kFormTags[a], 2 + a, formMask(a), false});
            wanted.push_back({project::tag("rlig"), 10, g, true});
            wanted.push_back({project::tag("rclt"), 11, g, true});
            wanted.push_back({project::tag("calt"), 11, g, true});
            wanted.push_back({project::tag("mset"), 12, g, false});
            wanted.push_back({project::tag("clig"), 12, g, false});
            wanted.push_back({project::tag("liga"), 12, g, false});
        } else {
            for (const char* f : {"ccmp", "locl", "rlig", "calt", "clig", "liga", "rclt"})
                wanted.push_back({tagOf(f), 1, g, false});
        }
        Engine engine(font, items, rightToLeft);
        engine.substitute(planTable(t.substitutionScripts, runScript, wanted, t.substitutions.size()));
    }

    // Fonts with Arabic presentation forms but no joining rules (HarfBuzz's arabic_fallback_shape).
    if (joins && scriptCode(runScript) == "Arab") {
        const bool formRules = hasFeature(t.substitutionScripts, runScript, project::tag("init")) ||
                               hasFeature(t.substitutionScripts, runScript, project::tag("fina")) ||
                               hasFeature(t.substitutionScripts, runScript, project::tag("medi")) ||
                               hasFeature(t.substitutionScripts, runScript, project::tag("isol"));
        if (!formRules) {
            static constexpr std::array<ArabicForm, 8> kForm{ArabicForm::Alone,  ArabicForm::Alone,  ArabicForm::Final,
                                                             ArabicForm::Final,  ArabicForm::Final,  ArabicForm::Medial,
                                                             ArabicForm::Medial, ArabicForm::Initial};
            for (Item& it : items) {
                if (it.action == None) continue;
                const char32_t p = arabicForm(it.codepoint, kForm[it.action]);
                const int g = p != 0 ? font.glyphOf(p) : -1;
                if (g >= 0) it.glyph = static_cast<GlyphId>(g);
            }
            if (!hasFeature(t.substitutionScripts, runScript, project::tag("rlig"))) {
                for (std::size_t i = 0; i + 1 < items.size(); ++i) {
                    if (items[i].codepoint != 0x644 || (items[i].action != Init && items[i].action != Medi)) continue;
                    std::size_t j = i + 1;
                    while (j < items.size() && items[j].unicodeMark)
                        ++j;
                    if (j >= items.size() || items[j].action != Fina) continue;
                    const char32_t p = arabicForm(
                        0x644, items[i].action == Init ? ArabicForm::Alone : ArabicForm::Final, items[j].codepoint);
                    const int g = p != 0 ? font.glyphOf(p) : -1;
                    if (g < 0) continue;
                    items[i].glyph = static_cast<GlyphId>(g);
                    for (std::size_t k = i; k <= j; ++k)
                        items[k].cluster = std::min(items[k].cluster, items[i].cluster);
                    items.erase(items.begin() + static_cast<std::ptrdiff_t>(j));
                }
            }
        }
    }

    // Positions: each letter's own advance, then the font's position rules (GPOS).
    for (Item& it : items) {
        it.advance = font.glyphs[it.glyph].advance;
        const int w = spaceWidth(it.codepoint, font.unitsPerEm);
        if (w >= 0 && font.glyphOf(it.codepoint) < 0) it.advance = w;
        if (it.hidden) it.advance = it.codepoint == U' ' || it.codepoint == U'\t' ? font.unitsPerEm / 2 : 0;
        if (it.tab) it.advance *= 4;
        if (it.ignorable) it.advance = 0;
    }
    bool markRules = false;
    for (const Lookup& l : t.positions) {
        if (l.kind == LookupKind::MarkToBase || l.kind == LookupKind::MarkToLigature ||
            l.kind == LookupKind::MarkToMark) {
            markRules = true;
        }
    }
    {
        std::vector<FeatureWanted> wanted;
        for (const char* f : {"RQD ", "kern", "mark", "mkmk", "curs", "dist", "abvm", "blwm"})
            wanted.push_back({tagOf(f), 0, kGlobal, std::strcmp(f, "mark") == 0 || std::strcmp(f, "mkmk") == 0});
        Engine engine(font, items, rightToLeft);
        engine.position(planTable(t.positionScripts, runScript, wanted, t.positions.size()));
    }
    // Marks take no room (after the rules, as HarfBuzz does for these scripts).
    for (Item& it : items) {
        if ((it.props & kMark) == 0) continue;
        if (!markRules) it.x -= it.advance;
        it.advance = 0;
    }
    if (!markRules) fallbackMarks(font, items, rightToLeft);

    // Attached letters follow what they hang on (propagate_attachment_offsets).
    const auto propagate = [&](auto& self, std::size_t i, int depth) -> void {
        Item& it = items[i];
        const std::int32_t chain = it.chain;
        if (chain == 0) return;
        it.chain = 0;
        const long j = static_cast<long>(i) + chain;
        if (j < 0 || static_cast<std::size_t>(j) >= items.size() || depth > 64) return;
        self(self, static_cast<std::size_t>(j), depth + 1);
        const Item& to = items[static_cast<std::size_t>(j)];
        if (it.attach == 2) {
            it.y += to.y;
        } else {
            it.x += to.x;
            it.y += to.y;
            if (static_cast<std::size_t>(j) < i) {
                if (!rightToLeft) {
                    for (std::size_t k = static_cast<std::size_t>(j); k < i; ++k)
                        it.x -= items[k].advance;
                } else {
                    for (std::size_t k = static_cast<std::size_t>(j) + 1; k <= i; ++k)
                        it.x += items[k].advance;
                }
            }
        }
    };
    for (std::size_t i = 0; i < items.size(); ++i)
        propagate(propagate, i, 0);

    if (rightToLeft) std::reverse(items.begin(), items.end());
    result.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        const Item& it = items[i];
        if (!it.ignorable) {
            result.push_back({it.glyph, it.cluster, it.advance, it.x, it.y, it.hidden || it.tab});
            continue;
        }
        // Drawn as nothing: its cluster joins a neighbour's (HarfBuzz's delete_glyph).
        const std::uint32_t c = it.cluster;
        if ((i + 1 < items.size() && items[i + 1].cluster == c) || (!result.empty() && result.back().cluster == c)) {
            continue;
        }
        if (!result.empty()) {
            const std::uint32_t old = result.back().cluster;
            if (c < old) {
                for (std::size_t k = result.size(); k > 0 && result[k - 1].cluster == old; --k)
                    result[k - 1].cluster = c;
            }
        } else if (i + 1 < items.size()) {
            const std::uint32_t old = items[i + 1].cluster;
            if (c < old) {
                for (std::size_t k = i + 1; k < items.size() && items[k].cluster == old; ++k)
                    items[k].cluster = c;
            }
        }
    }
    return result;
}

namespace {

std::shared_ptr<ShapedParagraph> shapeUncached(const OutlineFont& font, std::u32string_view text, Direction direction) {
    auto out = std::make_shared<ShapedParagraph>();
    const std::span<const char32_t> chars(text.data(), text.size());
    BidiParagraph bidi;
    if (direction == Direction::RightToLeft || needsBidi(chars)) {
        bidi = resolveBidi(chars, direction);
    } else {
        bidi.level = 0;
        bidi.levels.assign(chars.size(), 0);
    }
    out->level = bidi.level;
    const std::vector<Script> scripts = resolveScripts(chars);
    const auto isSpace = [](char32_t c) { return c == U' ' || c == U'\t'; };
    std::size_t i = 0;
    while (i < chars.size()) {
        std::size_t e = i + 1;
        while (e < chars.size() && bidi.levels[e] == bidi.levels[i] && scripts[e] == scripts[i])
            ++e;
        const bool rtl = (bidi.levels[i] & 1) != 0;
        std::vector<ShapedGlyph> glyphs = shapeRun(font, chars, i, e, rtl, scripts[i]);
        // Clusters in reading order: groups of glyphs with the same cluster.
        std::vector<std::pair<std::size_t, std::size_t>> groups; // [from, to) in `glyphs`
        for (std::size_t g = 0; g < glyphs.size();) {
            std::size_t h = g + 1;
            while (h < glyphs.size() && glyphs[h].cluster == glyphs[g].cluster)
                ++h;
            groups.emplace_back(g, h);
            g = h;
        }
        if (rtl) std::reverse(groups.begin(), groups.end());
        // Merge any that are out of order (so every cluster is a range of characters).
        std::vector<std::pair<std::size_t, std::size_t>> ordered;
        std::vector<std::uint32_t> starts;
        for (const auto& gr : groups) {
            const std::uint32_t c = glyphs[gr.first].cluster;
            if (!starts.empty() && c <= starts.back()) {
                ordered.back().first = std::min(ordered.back().first, gr.first);
                ordered.back().second = std::max(ordered.back().second, gr.second);
                continue;
            }
            ordered.push_back(gr);
            starts.push_back(c);
        }
        const std::uint32_t base = static_cast<std::uint32_t>(out->glyphs.size());
        out->glyphs.insert(out->glyphs.end(), glyphs.begin(), glyphs.end());
        for (std::size_t k = 0; k < ordered.size(); ++k) {
            ShapedCluster c;
            c.start = k == 0 ? static_cast<std::uint32_t>(i) : starts[k];
            c.end = k + 1 < ordered.size() ? starts[k + 1] : static_cast<std::uint32_t>(e);
            c.level = bidi.levels[c.start];
            c.firstGlyph = base + static_cast<std::uint32_t>(ordered[k].first);
            c.glyphCount = static_cast<std::uint32_t>(ordered[k].second - ordered[k].first);
            c.space = true;
            c.tab = false;
            for (std::uint32_t ch = c.start; ch < c.end; ++ch) {
                if (!isSpace(chars[ch])) c.space = false;
                if (chars[ch] == U'\t') c.tab = true;
            }
            out->clusters.push_back(c);
        }
        i = e;
    }
    return out;
}

// The shaped paragraphs of the last few hundred texts, per thread (texts are
// laid out every frame they are drawn).
struct ShapeCache {
    struct Entry {
        std::string key;
        std::shared_ptr<const ShapedParagraph> value;
    };
    std::list<Entry> order; // most recent first
    std::unordered_map<std::string, std::list<Entry>::iterator> map;
    std::size_t bytes = 0;
};
constexpr std::size_t kCacheEntries = 512;
constexpr std::size_t kCacheBytes = 4u << 20;

} // namespace

std::shared_ptr<const ShapedParagraph> shapeParagraph(const OutlineFont& font, std::u32string_view text,
                                                      Direction direction) {
    if (font.serial == 0 || text.size() > 4096) return shapeUncached(font, text, direction);
    thread_local ShapeCache cache;
    std::string key(sizeof(font.serial) + 1 + text.size() * sizeof(char32_t), '\0');
    std::memcpy(key.data(), &font.serial, sizeof(font.serial));
    key[sizeof(font.serial)] = static_cast<char>(direction);
    if (!text.empty()) std::memcpy(key.data() + sizeof(font.serial) + 1, text.data(), text.size() * sizeof(char32_t));
    if (auto it = cache.map.find(key); it != cache.map.end()) {
        cache.order.splice(cache.order.begin(), cache.order, it->second);
        return it->second->value;
    }
    std::shared_ptr<const ShapedParagraph> value = shapeUncached(font, text, direction);
    const std::size_t size =
        key.size() + value->glyphs.size() * sizeof(ShapedGlyph) + value->clusters.size() * sizeof(ShapedCluster) + 128;
    cache.order.push_front({key, value});
    cache.map[key] = cache.order.begin();
    cache.bytes += size;
    while (!cache.order.empty() && (cache.order.size() > kCacheEntries || cache.bytes > kCacheBytes)) {
        const ShapeCache::Entry& last = cache.order.back();
        cache.bytes -= std::min(cache.bytes, last.key.size() + last.value->glyphs.size() * sizeof(ShapedGlyph) +
                                                 last.value->clusters.size() * sizeof(ShapedCluster) + 128);
        cache.map.erase(last.key);
        cache.order.pop_back();
    }
    return value;
}

} // namespace px::text

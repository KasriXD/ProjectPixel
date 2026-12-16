#include "px/text/Shaper.hpp"

#include "ShaperInternal.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <list>
#include <string>
#include <unordered_map>

// The order of everything here follows HarfBuzz 8.3 (hb-ot-shape.cc,
// hb-ot-map.cc, hb-ot-layout-gsubgpos.hh, hb-ot-shape-normalize.cc,
// hb-ot-shaper-arabic.cc, hb-ot-shaper-hebrew.cc), so a font's rules do what
// its maker saw them do in a browser. Where a step is simpler than
// HarfBuzz's, a comment says so. The script shapers with syllables are in
// ShaperIndic.cpp, ShaperKhmer.cpp, ShaperMyanmar.cpp, ShaperUse.cpp and
// ShaperThai.cpp.
namespace px::text {
namespace detail {

using project::Lookup;
using project::LookupKind;
using project::Subtable;

namespace {

constexpr std::uint16_t kIgnoreFlags = 0x0E; // lookup flags: skip bases, ligatures, marks
constexpr std::uint16_t kUseMarkFilter = 0x10;
constexpr std::uint16_t kMarkAttachType = 0xFF00;
constexpr std::uint16_t kRightToLeftFlag = 0x01;

constexpr std::uint32_t kGlobalBit = 1u << 31;
constexpr int kMaxNesting = 64;           // rules calling rules (HB_MAX_NESTING_LEVEL)
constexpr std::size_t kMaxContext = 64;   // letters one rule matches (HB_MAX_CONTEXT_LENGTH)
constexpr std::size_t kMaxCombining = 32; // marks reordered at once (HB_OT_SHAPE_MAX_COMBINING_MARKS)
constexpr unsigned kMaxFeatureBits = 8;   // HB_OT_MAP_MAX_BITS
constexpr unsigned kFirstFeatureBit = 4;  // the bits below are HarfBuzz's glyph flags

std::uint8_t ligComp(const Item& it) { return it.ligBase ? 0 : it.ligComp; }
std::uint8_t ligCount(const Item& it) { return (it.props & kLigature) != 0 && it.ligBase ? it.ligCount : 1; }
void setMarkLig(Item& it, std::uint8_t id, unsigned comp) {
    it.ligId = id;
    it.ligBase = false;
    it.ligComp = static_cast<std::uint8_t>(comp & 0x0F);
}

// HarfBuzz's modified combining classes: Hebrew and Arabic points in the
// order they are drawn, not Unicode's (hb-unicode.cc, hb-unicode.hh).
std::uint8_t modifiedClass(char32_t c) {
    if (c == 0x1A60 || c == 0x0FC6) return 254; // Tai Tham sakot, Tibetan padma: after the vowels
    if (c == 0x0F39) return 127;                // Tibetan tsa-phru: before U+0F74
    const int ccc = combiningClass(c);
    static constexpr std::array<std::uint8_t, 37> kHebrewArabic{
        0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  // 0-9 unchanged
        22, 15, 16, 17, 23, 18, 19, 20, 21, 14, // 10-19
        24, 12, 25, 13, 10, 11, 26,             // 20-26 (Hebrew)
        28, 29, 30, 31, 32, 33, 27, 34, 35,     // 27-35 (Arabic: shadda first)
        36};                                    // 36 (Syriac)
    if (ccc < static_cast<int>(kHebrewArabic.size())) return kHebrewArabic[static_cast<std::size_t>(ccc)];
    switch (ccc) {
    case 84: return 4;  // Telugu length mark
    case 91: return 5;  // Telugu ai length mark
    case 103: return 3; // Thai sara u, sara uu
    case 130: return 132;
    case 132: return 131;
    default: return static_cast<std::uint8_t>(ccc);
    }
}

// HarfBuzz's default ignorables (its own list: the Hangul fillers are not in it).
bool hbIgnorable(char32_t c) {
    if (c < 0x10000) {
        switch (c >> 8) {
        case 0x00: return c == 0x00AD;
        case 0x03: return c == 0x034F;
        case 0x06: return c == 0x061C;
        case 0x17: return c >= 0x17B4 && c <= 0x17B5;
        case 0x18: return c >= 0x180B && c <= 0x180E;
        case 0x20: return (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F);
        case 0xFE: return (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF;
        case 0xFF: return c >= 0xFFF0 && c <= 0xFFF8;
        default: return false;
        }
    }
    return (c >= 0x1D173 && c <= 0x1D17A) || (c >= 0xE0000 && c <= 0xE0FFF);
}

bool isVariationSelector(char32_t c) { return (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0xE0100 && c <= 0xE01EF); }

// _hb_glyph_info_set_unicode_props
void setUnicodeProps(Item& it, char32_t c) {
    it.codepoint = c;
    it.gc = category(c);
    it.ignorable = it.zwj = it.zwnj = it.uHidden = it.continuation = false;
    it.ccc = 0;
    if (c < 0x80) return;
    if (hbIgnorable(c)) {
        it.ignorable = true;
        if (c == 0x200C) {
            it.zwnj = true;
        } else if (c == 0x200D) {
            it.zwj = true;
        } else if ((c >= 0x180B && c <= 0x180D) || c == 0x180F || (c >= 0xE0020 && c <= 0xE007F) || c == 0x034F) {
            // Mongolian variation selectors, tags and the grapheme joiner: rules see them.
            it.uHidden = true;
        }
    }
    if (isUnicodeMark(it)) {
        it.continuation = true;
        it.ccc = modifiedClass(c);
    }
}

std::uint16_t gdefProps(const OutlineFont& font, GlyphId g) {
    const project::OutlineGlyph& og = font.glyphs[g];
    switch (og.kind) {
    case project::GlyphKind::Base: return kBase;
    case project::GlyphKind::Ligature: return kLigature;
    case project::GlyphKind::Mark:
        return static_cast<std::uint16_t>(kMark | (static_cast<std::uint16_t>(og.markClass) << 8));
    case project::GlyphKind::Component:
    case project::GlyphKind::Unknown: return 0;
    }
    return 0;
}

const project::FeatureLookups* findFeature(const project::ScriptFeatures* s, std::uint32_t tag) {
    if (s == nullptr) return nullptr;
    for (const project::FeatureLookups& f : s->features) {
        if (f.tag == tag) return &f;
    }
    return nullptr;
}

unsigned bitStorage(unsigned v) {
    unsigned n = 0;
    while (v != 0) {
        ++n;
        v >>= 1;
    }
    return n;
}

// The OpenType tags of a script, in the order HarfBuzz tries them
// (hb_ot_all_tags_from_script): "dev3", "dev2", "deva".
std::vector<std::uint32_t> scriptTags(Script script) {
    std::vector<std::uint32_t> tags;
    const std::string_view code = scriptCode(script);
    static constexpr std::array<std::pair<std::string_view, std::array<char, 5>>, 10> kNew{{{"Beng", {"bng2"}},
                                                                                            {"Deva", {"dev2"}},
                                                                                            {"Gujr", {"gjr2"}},
                                                                                            {"Guru", {"gur2"}},
                                                                                            {"Knda", {"knd2"}},
                                                                                            {"Mlym", {"mlm2"}},
                                                                                            {"Orya", {"ory2"}},
                                                                                            {"Taml", {"tml2"}},
                                                                                            {"Telu", {"tel2"}},
                                                                                            {"Mymr", {"mym2"}}}};
    for (const auto& [c, t] : kNew) {
        if (c != code) continue;
        const std::uint32_t v = tag({t[0], t[1], t[2], t[3], 0});
        if (c != "Mymr") tags.push_back((v & 0xFFFFFF00u) | '3');
        tags.push_back(v);
    }
    if (const std::uint32_t old = text::scriptTag(script); old != 0) tags.push_back(old);
    return tags;
}

} // namespace

// --- the plan --------------------------------------------------------------------------------

const FeatureMap* Map::feature(std::uint32_t t) const {
    auto it = std::lower_bound(features.begin(), features.end(), t,
                               [](const FeatureMap& f, std::uint32_t v) { return f.tag < v; });
    return it != features.end() && it->tag == t ? &*it : nullptr;
}
std::uint32_t Map::mask(std::uint32_t t) const {
    const FeatureMap* f = feature(t);
    return f != nullptr ? f->mask : 0;
}
std::uint32_t Map::oneMask(std::uint32_t t) const {
    const FeatureMap* f = feature(t);
    return f != nullptr ? f->oneMask : 0;
}
bool Map::found(int table, std::uint32_t t) const {
    const FeatureMap* f = feature(t);
    return f != nullptr && f->found[table];
}
std::vector<std::uint16_t> Map::stageLookups(int table, std::uint32_t t) const {
    std::vector<std::uint16_t> out;
    const FeatureMap* f = feature(t);
    if (f == nullptr) return out;
    const std::size_t stage = static_cast<std::size_t>(f->stage[table]);
    const auto& st = stages[table];
    if (stage > st.size()) return out;
    const std::size_t from = stage != 0 ? st[stage - 1].lastLookup : 0;
    const std::size_t to = stage < st.size() ? st[stage].lastLookup : lookups[table].size();
    for (std::size_t i = from; i < to; ++i)
        out.push_back(lookups[table][i].index);
    return out;
}

Planner::Planner(const OutlineFont& f, Script s, bool rtl) : font(f), script(s), rightToLeft(rtl) {
    const std::vector<std::uint32_t> tags = scriptTags(s);
    const std::array<const std::vector<project::ScriptFeatures>*, 2> tables{&f.shaping.substitutionScripts,
                                                                            &f.shaping.positionScripts};
    for (int t = 0; t < 2; ++t) {
        const auto find = [&](std::uint32_t wanted) -> const project::ScriptFeatures* {
            for (const project::ScriptFeatures& sf : *tables[static_cast<std::size_t>(t)]) {
                if (sf.tag == wanted) return &sf;
            }
            return nullptr;
        };
        for (std::uint32_t wanted : tags) {
            if ((scripts[t] = find(wanted)) != nullptr) {
                chosenScript[t] = wanted;
                break;
            }
        }
        if (scripts[t] != nullptr) continue;
        // HarfBuzz's order after the script's own tags: the default, then Latin.
        for (std::uint32_t wanted : {tag("DFLT"), tag("dflt"), tag("latn")}) {
            if ((scripts[t] = find(wanted)) != nullptr) {
                chosenScript[t] = wanted;
                break;
            }
        }
    }
}

bool Planner::hasFeature(std::uint32_t t) const {
    return findFeature(scripts[0], t) != nullptr || findFeature(scripts[1], t) != nullptr;
}

void Planner::addFeature(std::uint32_t t, std::uint32_t flags, unsigned value) {
    if (t == 0) return;
    FeatureInfo info;
    info.tag = t;
    info.seq = static_cast<unsigned>(infos.size() + 1);
    info.maxValue = value;
    info.flags = flags;
    info.defaultValue = (flags & kFeatureGlobal) != 0 ? value : 0;
    info.stage[0] = currentStage[0];
    info.stage[1] = currentStage[1];
    infos.push_back(info);
}
void Planner::addGsubPause(Pause p) {
    pauses[0].push_back({currentStage[0], std::move(p)});
    ++currentStage[0];
}
void Planner::addGposPause(Pause p) {
    pauses[1].push_back({currentStage[1], std::move(p)});
    ++currentStage[1];
}

Map Planner::compile() const {
    Map m;
    m.globalMask = kGlobalBit;
    m.chosenScript[0] = chosenScript[0];
    m.chosenScript[1] = chosenScript[1];

    // Sort the features and merge the same feature asked for twice.
    std::vector<FeatureInfo> f = infos;
    std::stable_sort(f.begin(), f.end(), [](const FeatureInfo& a, const FeatureInfo& b) {
        return a.tag != b.tag ? a.tag < b.tag : a.seq < b.seq;
    });
    std::vector<FeatureInfo> merged;
    for (const FeatureInfo& i : f) {
        if (merged.empty() || merged.back().tag != i.tag) {
            merged.push_back(i);
            continue;
        }
        FeatureInfo& j = merged.back();
        if ((i.flags & kFeatureGlobal) != 0) {
            j.flags |= kFeatureGlobal;
            j.maxValue = i.maxValue;
            j.defaultValue = i.defaultValue;
        } else {
            j.flags &= ~static_cast<std::uint32_t>(kFeatureGlobal);
            j.maxValue = std::max(j.maxValue, i.maxValue);
        }
        j.flags |= i.flags & kFeatureHasFallback;
        j.stage[0] = std::min(j.stage[0], i.stage[0]);
        j.stage[1] = std::min(j.stage[1], i.stage[1]);
    }

    // Mask bits.
    unsigned nextBit = kFirstFeatureBit;
    for (const FeatureInfo& i : merged) {
        const bool global = (i.flags & kFeatureGlobal) != 0 && i.maxValue == 1;
        const unsigned bits = global ? 0 : std::min(kMaxFeatureBits, bitStorage(i.maxValue));
        if (i.maxValue == 0 || nextBit + bits >= 31) continue;
        FeatureMap fm;
        fm.tag = i.tag;
        for (int t = 0; t < 2; ++t)
            fm.found[t] = findFeature(scripts[t], i.tag) != nullptr;
        if (!fm.found[0] && !fm.found[1] && (i.flags & kFeatureHasFallback) == 0) continue;
        fm.stage[0] = i.stage[0];
        fm.stage[1] = i.stage[1];
        fm.autoZwnj = (i.flags & kFeatureManualZwnj) == 0;
        fm.autoZwj = (i.flags & kFeatureManualZwj) == 0;
        fm.perSyllable = (i.flags & kFeaturePerSyllable) != 0;
        unsigned shift = 31;
        if (global) {
            fm.mask = kGlobalBit;
        } else {
            shift = nextBit;
            fm.mask = static_cast<std::uint32_t>((1ull << (nextBit + bits)) - (1ull << nextBit));
            nextBit += bits;
            m.globalMask |= (i.defaultValue << shift) & fm.mask;
        }
        fm.oneMask = (1u << shift) & fm.mask;
        m.features.push_back(fm);
    }

    // Lookups, stage by stage (a pause at the end of each table).
    const std::array<std::size_t, 2> lookupCount{font.shaping.substitutions.size(), font.shaping.positions.size()};
    for (int t = 0; t < 2; ++t) {
        std::vector<PauseAt> ps = pauses[t];
        const int stageCount = currentStage[t] + 1;
        ps.push_back({currentStage[t], nullptr});
        std::vector<PlannedLookup>& lookups = m.lookups[t];
        std::size_t pauseIndex = 0;
        std::size_t last = 0;
        const auto add = [&](const project::FeatureLookups* fl, std::uint32_t mask, bool autoZwnj, bool autoZwj,
                             bool perSyllable) {
            if (fl == nullptr) return;
            for (std::uint16_t l : fl->lookups) {
                if (l >= lookupCount[static_cast<std::size_t>(t)]) continue;
                lookups.push_back({l, mask, autoZwnj, autoZwj, perSyllable});
            }
        };
        for (int stage = 0; stage < stageCount; ++stage) {
            // The language's required feature (simpler than HarfBuzz: always in the first stage).
            if (stage == 0) add(findFeature(scripts[t], tag("RQD ")), kGlobalBit, true, true, false);
            for (const FeatureMap& fm : m.features) {
                if (fm.stage[t] == stage && fm.found[t])
                    add(findFeature(scripts[t], fm.tag), fm.mask, fm.autoZwnj, fm.autoZwj, fm.perSyllable);
            }
            if (last + 1 < lookups.size()) {
                std::stable_sort(lookups.begin() + static_cast<std::ptrdiff_t>(last), lookups.end(),
                                 [](const PlannedLookup& a, const PlannedLookup& b) { return a.index < b.index; });
                std::size_t j = last;
                for (std::size_t i = j + 1; i < lookups.size(); ++i) {
                    if (lookups[i].index != lookups[j].index) {
                        lookups[++j] = lookups[i];
                    } else {
                        lookups[j].mask |= lookups[i].mask;
                        lookups[j].autoZwnj = lookups[j].autoZwnj && lookups[i].autoZwnj;
                        lookups[j].autoZwj = lookups[j].autoZwj && lookups[i].autoZwj;
                    }
                }
                lookups.resize(j + 1);
            }
            last = lookups.size();
            if (pauseIndex < ps.size() && ps[pauseIndex].index == stage) {
                m.stages[t].push_back({last, ps[pauseIndex].pause});
                ++pauseIndex;
            }
        }
    }
    return m;
}

// --- the run ---------------------------------------------------------------------------------

void Run::mergeClusters(std::size_t start, std::size_t end) {
    if (end > items.size()) end = items.size();
    if (end <= start || end - start < 2) return;
    std::uint32_t cluster = items[start].cluster;
    for (std::size_t i = start + 1; i < end; ++i)
        cluster = std::min(cluster, items[i].cluster);
    if (cluster != items[end - 1].cluster) {
        while (end < items.size() && items[end - 1].cluster == items[end].cluster)
            ++end;
    }
    if (cluster != items[start].cluster) {
        while (start > 0 && items[start - 1].cluster == items[start].cluster)
            --start;
    }
    for (std::size_t i = start; i < end; ++i)
        items[i].cluster = cluster;
}

std::size_t Run::nextSyllable(std::size_t start) const {
    if (start >= items.size()) return items.size();
    const std::uint8_t s = items[start].syllable;
    while (++start < items.size() && items[start].syllable == s) {
    }
    return start;
}

void Run::setGlyphProps(Item& it) const { it.props = gdefProps(font, it.glyph); }

bool Run::insertDottedCircles(std::uint8_t brokenKind, std::uint8_t circleCategory, int rephaCategory,
                              int circlePosition) {
    const bool broken =
        std::any_of(items.begin(), items.end(), [&](const Item& it) { return (it.syllable & 0x0F) == brokenKind; });
    if (!broken) return false;
    const int g = font.glyphOf(0x25CC);
    if (g < 0) return false;
    Item circle;
    circle.codepoint = 0x25CC;
    circle.glyph = static_cast<GlyphId>(g);
    circle.gc = Category::Cc; // HarfBuzz leaves its Unicode properties empty
    circle.category = circleCategory;
    if (circlePosition != -1) circle.position = static_cast<std::uint8_t>(circlePosition);
    std::vector<Item> out;
    out.reserve(items.size() + 4);
    std::uint8_t lastSyllable = 0;
    std::size_t i = 0;
    while (i < items.size()) {
        const std::uint8_t syllable = items[i].syllable;
        if (lastSyllable != syllable && (syllable & 0x0F) == brokenKind) {
            lastSyllable = syllable;
            Item c = circle;
            c.cluster = items[i].cluster;
            c.mask = items[i].mask;
            c.syllable = syllable;
            // After a repha, if the syllable starts with one.
            if (rephaCategory != -1) {
                while (i < items.size() && items[i].syllable == lastSyllable &&
                       items[i].category == static_cast<std::uint8_t>(rephaCategory)) {
                    out.push_back(items[i++]);
                }
            }
            out.push_back(c);
        } else {
            out.push_back(items[i++]);
        }
    }
    items = std::move(out);
    return true;
}

void clearSubstitutionFlags(Run& run) {
    for (Item& it : run.items)
        it.substituted = false;
}
void clearSyllables(Run& run) {
    for (Item& it : run.items)
        it.syllable = 0;
}

bool ScriptShaper::decompose(Run&, char32_t ab, char32_t& a, char32_t& b) {
    char32_t x = 0, y = 0;
    if (!text::decompose(ab, x, y)) return false;
    a = x;
    b = y;
    return true;
}
bool ScriptShaper::compose(Run&, char32_t a, char32_t b, char32_t& ab) {
    ab = text::compose(a, b);
    return ab != 0;
}

// --- applying rules (hb-ot-layout-gsubgpos.hh) -----------------------------------------------

namespace {

template <typename T>
const T* findSorted(const std::vector<T>& v, GlyphId g) {
    auto it = std::lower_bound(v.begin(), v.end(), g, [](const T& a, GlyphId b) { return a.glyph < b; });
    return it != v.end() && it->glyph == g ? &*it : nullptr;
}

bool inSet(const project::ShapingTables& t, std::uint16_t set, GlyphId g) {
    return set < t.sets.size() && t.sets[set].contains(g);
}

class Engine {
public:
    Engine(Run& run, int table)
        : m_run(run), m_font(run.font), m_t(run.font.shaping), m_items(run.items), m_rtl(run.rightToLeft),
          m_gpos(table == 1), m_table(table) {
        m_ops = static_cast<long>(std::max<std::size_t>(16384, m_items.size() * 64));
        m_maxLength = std::max<std::size_t>(256, m_items.size() * 8);
    }

    // The table's lookups, stage by stage, with the pauses between them.
    void apply() {
        const std::vector<PlannedLookup>& lookups = m_run.map.lookups[m_table];
        std::size_t i = 0;
        for (const Stage& st : m_run.map.stages[m_table]) {
            for (; i < st.lastLookup && i < lookups.size(); ++i)
                runLookup(lookups[i]);
            if (st.pause) st.pause(m_run);
        }
    }

private:
    Run& m_run;
    const OutlineFont& m_font;
    const project::ShapingTables& m_t;
    std::vector<Item>& m_items;
    bool m_rtl;
    bool m_gpos;
    int m_table;
    long m_ops = 0;
    std::size_t m_maxLength = 0;
    std::uint32_t m_serial = 0;
    std::size_t m_passSize = 0; // letters when the rule's pass started
    // The rule running now.
    std::uint32_t m_mask = 0;
    bool m_autoZwnj = true;
    bool m_autoZwj = true;
    bool m_perSyllable = false;
    std::uint16_t m_flags = 0;
    std::uint16_t m_filter = project::kNoSet;

    const Lookup& lookup(std::uint16_t i) const { return m_gpos ? m_t.positions[i] : m_t.substitutions[i]; }
    std::size_t lookupCount() const { return m_gpos ? m_t.positions.size() : m_t.substitutions.size(); }
    bool inSet(std::uint16_t set, GlyphId g) const { return detail::inSet(m_t, set, g); }

    bool checkProperty(const Item& it, std::uint16_t flags) const {
        if ((it.props & flags & kIgnoreFlags) != 0) return false;
        if ((it.props & kMark) != 0) {
            if ((flags & kUseMarkFilter) != 0) return inSet(m_filter, it.glyph);
            if ((flags & kMarkAttachType) != 0) return (flags & kMarkAttachType) == (it.props & kMarkAttachType);
        }
        return true;
    }

    // A search for the next (or previous) letter a rule looks at (skippy_iter).
    struct Matcher {
        std::uint16_t flags = 0;
        std::uint32_t mask = ~0u;
        bool ignoreZwnj = false;
        bool ignoreZwj = true;
        std::uint8_t syllable = 0; // only letters of this syllable (0: any)
    };
    enum class Skip { No, Yes, Maybe };
    Skip maySkip(const Matcher& m, const Item& it) const {
        if (!checkProperty(it, m.flags)) return Skip::Yes;
        if (it.ignorable && !it.uHidden && !it.substituted && (m.ignoreZwnj || !it.zwnj) && (m.ignoreZwj || !it.zwj)) {
            return Skip::Maybe;
        }
        return Skip::No;
    }
    // Context matching (the letters before and after a rule's input) or not
    // (its input). `restrictTo`: the letter whose syllable the search stays in
    // (rules of features that work a syllable at a time), or none.
    Matcher matcher(bool context, long restrictTo = -1) const {
        Matcher m;
        m.flags = m_flags;
        m.mask = context ? ~0u : m_mask;
        m.ignoreZwnj = m_gpos || (context && m_autoZwnj);
        m.ignoreZwj = context || m_autoZwj;
        if (!m_gpos && m_perSyllable && restrictTo >= 0)
            m.syllable = m_items[static_cast<std::size_t>(restrictTo)].syllable;
        return m;
    }
    int mayMatch(const Matcher& m, const Item& it) const {
        return (it.mask & m.mask) == 0 || (m.syllable != 0 && m.syllable != it.syllable) ? 0 : 2;
    }
    // The next letter after `i` that `match` accepts (-1: none).
    template <typename F>
    long next(const Matcher& m, std::size_t i, F&& match) const {
        for (std::size_t j = i + 1; j < m_items.size(); ++j) {
            const Skip s = maySkip(m, m_items[j]);
            if (s == Skip::Yes) continue;
            const int r = mayMatch(m, m_items[j]) == 0 ? 0 : match(m_items[j]); // 0 no, 1 yes, 2 maybe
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
            const int r = mayMatch(m, it) == 0 ? 0 : match(it);
            if (r == 1 || (r == 2 && s == Skip::No)) return static_cast<long>(j - 1);
            if (s == Skip::No) return -1;
        }
        return -1;
    }

    void runLookup(const PlannedLookup& p) {
        if (p.index >= lookupCount() || m_items.empty()) return;
        const Lookup& l = lookup(p.index);
        m_mask = p.mask;
        m_autoZwnj = p.autoZwnj;
        m_autoZwj = p.autoZwj;
        m_perSyllable = p.perSyllable;
        m_flags = l.flags;
        m_filter = l.markFilter;
        m_passSize = m_items.size();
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
                deleteGlyph(i);
                after = i;
                return true;
            }
            if (m_items.size() + seq.size() > m_maxLength) return false;
            const Item original = it;
            const std::uint16_t guess = (original.props & kLigature) != 0 ? kBase : 0;
            std::vector<Item> out(seq.size(), original);
            for (std::size_t k = 0; k < seq.size(); ++k) {
                if (original.ligId == 0) setMarkLig(out[k], 0, static_cast<unsigned>(k));
                setGlyphOf(out[k], seq[k], guess, false, true);
            }
            m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(i));
            m_items.insert(m_items.begin() + static_cast<std::ptrdiff_t>(i), out.begin(), out.end());
            after = i + seq.size();
            return true;
        }
        case LookupKind::Ligature: {
            auto range = std::equal_range(s.ligatures.begin(), s.ligatures.end(), it.glyph, LigatureFirst{});
            for (auto r = range.first; r != range.second; ++r) {
                const auto& comps = r->components;
                if (comps.size() == 1) { // in place, not counted as a ligature
                    setGlyph(it, r->glyph, 0, false, false);
                    after = i + 1;
                    return true;
                }
                std::vector<std::size_t> positions;
                unsigned total = 0;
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
        case LookupKind::ContextPosition: return applyContext(l, s, i, depth, after);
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
    // GDEF class), or the guess, or the old one's when the font does not say.
    void setGlyphOf(Item& it, GlyphId g, std::uint16_t guess, bool ligature, bool component) const {
        it.glyph = g;
        it.substituted = true;
        if (ligature) {
            it.ligated = true;
            it.multiplied = false;
        }
        if (component) it.multiplied = true;
        if (m_font.glyphs[g].kind != project::GlyphKind::Unknown) {
            it.props = gdefProps(m_font, g);
        } else if (guess != 0) {
            it.props = guess;
        }
    }
    void setGlyph(Item& it, GlyphId g, std::uint16_t guess, bool ligature, bool component) const {
        setGlyphOf(it, g, guess, ligature, component);
    }

    // delete_glyph: its cluster joins a neighbour's.
    void deleteGlyph(std::size_t i) {
        const std::uint32_t cluster = m_items[i].cluster;
        const bool survives = (i + 1 < m_items.size() && m_items[i + 1].cluster == cluster) ||
                              (i > 0 && m_items[i - 1].cluster == cluster);
        if (!survives) {
            if (i > 0) {
                if (cluster < m_items[i - 1].cluster) {
                    const std::uint32_t old = m_items[i - 1].cluster;
                    for (std::size_t k = i; k > 0 && m_items[k - 1].cluster == old; --k)
                        m_items[k - 1].cluster = cluster;
                }
            } else if (i + 1 < m_items.size()) {
                m_run.mergeClusters(i, i + 2);
            }
        }
        m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(i));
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
        if (count > kMaxContext) return false;
        positions.assign(1, i);
        const Matcher m = matcher(context, static_cast<long>(i));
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
        m_run.mergeClusters(positions[0], positions[count - 1] + 1);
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
        const std::uint8_t id = isLigature ? newLigId() : 0;
        std::uint8_t lastId = m_items[positions[0]].ligId;
        unsigned lastCount = ligCount(m_items[positions[0]]);
        unsigned soFar = lastCount;
        Item& first = m_items[positions[0]];
        if (isLigature) {
            first.ligId = id;
            first.ligBase = true;
            first.ligCount = static_cast<std::uint8_t>(std::min(total, 15u));
            if (first.gc == Category::Mn) first.gc = Category::Lo;
        }
        setGlyphOf(first, glyph, guess, true, false);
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

    // The letters before a rule's input. They stay in the syllable only while
    // the pass has not changed the number of letters (HarfBuzz compares its
    // output and input positions).
    bool matchBacktrack(const project::ContextRule& r, std::size_t i, bool reverse) const {
        const bool restrict = reverse || m_items.size() == m_passSize;
        const Matcher m = matcher(true, restrict ? static_cast<long>(i) : -1);
        std::size_t at = i;
        for (std::uint16_t set : r.backtrack) {
            const long j = prev(m, at, [&](const Item& x) { return inSet(set, x.glyph) ? 1 : 0; });
            if (j < 0) return false;
            at = static_cast<std::size_t>(j);
        }
        return true;
    }
    // The letters after; they stay in the syllable only when the input is one letter.
    bool matchLookahead(const project::ContextRule& r, std::size_t last, bool oneLetter, std::size_t i) const {
        const Matcher m = matcher(true, oneLetter ? static_cast<long>(i) : -1);
        std::size_t at = last;
        for (std::uint16_t set : r.lookahead) {
            const long j = next(m, at, [&](const Item& x) { return inSet(set, x.glyph) ? 1 : 0; });
            if (j < 0) return false;
            at = static_cast<std::size_t>(j);
        }
        return true;
    }

    bool applyContext(const Lookup&, const Subtable& s, std::size_t i, int depth, std::size_t& after) {
        // The rules for this letter (a rule set of the font: they start with the same set).
        std::size_t from = 0;
        while (from < s.rules.size() &&
               (s.rules[from].input.empty() || !inSet(s.rules[from].input[0], m_items[i].glyph)))
            ++from;
        if (from == s.rules.size()) return false;
        std::size_t to = from + 1;
        while (to < s.rules.size() && !s.rules[to].input.empty() && s.rules[to].input[0] == s.rules[from].input[0])
            ++to;
        // HarfBuzz looks at the next two letters first in sets of more than four
        // rules, as its input would see them, also for rules whose next letters are
        // context (which would skip joiners): that decides, so it is done the same.
        std::vector<bool> tried(to - from, true);
        if (to - from > 4) {
            const Matcher m = matcher(false, static_cast<long>(i));
            const auto always = [](const Item&) { return 1; };
            const long first = next(m, i, always);
            if (first < 0) {
                for (std::size_t k = from; k < to; ++k)
                    tried[k - from] = s.rules[k].input.size() <= 1 && s.rules[k].lookahead.empty();
            } else if (maySkip(m, m_items[static_cast<std::size_t>(first)]) == Skip::No) {
                long second = next(m, static_cast<std::size_t>(first), always);
                if (second >= 0 && maySkip(m, m_items[static_cast<std::size_t>(second)]) != Skip::No) second = -1;
                const GlyphId g1 = m_items[static_cast<std::size_t>(first)].glyph;
                for (std::size_t k = from; k < to; ++k) {
                    const project::ContextRule& r = s.rules[k];
                    const std::size_t len = std::max<std::size_t>(r.input.size(), 1);
                    bool ok = len > 1 ? inSet(r.input[1], g1) : r.lookahead.empty() || inSet(r.lookahead[0], g1);
                    if (ok && second >= 0) {
                        const GlyphId g2 = m_items[static_cast<std::size_t>(second)].glyph;
                        ok = len > 2 ? inSet(r.input[2], g2)
                                     : r.lookahead.size() <= 2 - len || inSet(r.lookahead[2 - len], g2);
                    }
                    tried[k - from] = ok;
                }
            }
        }
        for (std::size_t k = from; k < to; ++k) {
            const project::ContextRule& r = s.rules[k];
            if (!tried[k - from]) continue;
            std::vector<std::size_t> positions;
            unsigned total = 0;
            if (!matchInput(i, r.input.size(), false, positions, total,
                            [&](std::size_t n, const Item& x) { return inSet(r.input[n], x.glyph); })) {
                continue;
            }
            if (!matchLookahead(r, positions.back(), r.input.size() == 1, i) || !matchBacktrack(r, i, false)) continue;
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
            if (idx >= positions.size()) continue;
            const std::size_t before = m_items.size();
            if (positions[idx] >= before) continue;
            if (m_ops <= 0) break;
            if (depth >= kMaxNesting || n.lookup >= lookupCount()) continue;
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
                if (delta + count > static_cast<long>(kMaxContext)) break;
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
            if (!matchBacktrack(r, i, true) || !matchLookahead(r, i, true, i)) continue;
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

} // namespace

// --- would the rules change these letters? (hb_ot_layout_lookup_would_substitute) -----------

WouldSubstitute::WouldSubstitute(const Map& map, std::uint32_t t, bool zeroContext)
    : m_lookups(map.stageLookups(0, t)), m_zeroContext(zeroContext) {}

bool WouldSubstitute::operator()(const OutlineFont& font, std::span<const GlyphId> glyphs) const {
    if (glyphs.empty()) return false;
    const project::ShapingTables& t = font.shaping;
    for (std::uint16_t index : m_lookups) {
        if (index >= t.substitutions.size()) continue;
        const Lookup& l = t.substitutions[index];
        for (const Subtable& s : l.subtables) {
            switch (l.kind) {
            case LookupKind::Single: {
                if (glyphs.size() != 1) break;
                auto f = std::lower_bound(s.singles.begin(), s.singles.end(), glyphs[0],
                                          [](const auto& a, GlyphId g) { return a.first < g; });
                if (f != s.singles.end() && f->first == glyphs[0]) return true;
                break;
            }
            case LookupKind::Multiple: {
                if (glyphs.size() != 1) break;
                auto f = std::lower_bound(s.sequences.begin(), s.sequences.end(), glyphs[0],
                                          [](const auto& a, GlyphId g) { return a.first < g; });
                if (f != s.sequences.end() && f->first == glyphs[0]) return true;
                break;
            }
            case LookupKind::Ligature:
                for (const project::LigatureRule& r : s.ligatures) {
                    if (r.components.size() == glyphs.size() &&
                        std::equal(r.components.begin(), r.components.end(), glyphs.begin())) {
                        return true;
                    }
                }
                break;
            case LookupKind::Context:
                for (const project::ContextRule& r : s.rules) {
                    if (m_zeroContext && (!r.backtrack.empty() || !r.lookahead.empty())) continue;
                    if (r.input.size() != glyphs.size()) continue;
                    bool all = true;
                    for (std::size_t k = 0; k < glyphs.size() && all; ++k)
                        all = inSet(t, r.input[k], glyphs[k]);
                    if (all) return true;
                }
                break;
            case LookupKind::ReverseChain: {
                if (glyphs.size() != 1) break;
                auto f = std::lower_bound(s.singles.begin(), s.singles.end(), glyphs[0],
                                          [](const auto& a, GlyphId g) { return a.first < g; });
                if (f != s.singles.end() && f->first == glyphs[0]) return true;
                break;
            }
            default: break;
            }
        }
    }
    return false;
}

// --- characters to letters: accents composed or taken apart (hb-ot-shape-normalize.cc) -----

namespace {

class Normalizer {
public:
    explicit Normalizer(Run& run) : m_run(run), m_font(run.font) {}

    void run() {
        std::vector<Item>& items = m_run.items;
        if (items.empty()) return;
        Normalization mode = m_run.shaper->normalization();
        if (mode == Normalization::Auto) mode = Normalization::ComposedDiacritics;
        const bool alwaysShort = mode == Normalization::None;
        const bool mightShort = alwaysShort || (mode != Normalization::Decomposed &&
                                                mode != Normalization::ComposedDiacriticsNoShortCircuit);

        // Round one: take characters apart where the font needs it.
        m_out.clear();
        m_out.reserve(items.size() + 8);
        bool allSimple = true;
        const std::size_t count = items.size();
        m_idx = 0;
        do {
            std::size_t end = m_idx + 1;
            while (end < count && !isUnicodeMark(items[end]))
                ++end;
            if (end < count) --end; // leave one letter for the marks to cluster with
            if (mightShort) {
                while (m_idx < end) {
                    const int g = m_font.glyphOf(items[m_idx].codepoint);
                    if (g < 0) break;
                    nextChar(static_cast<GlyphId>(g));
                }
            }
            while (m_idx < end)
                decomposeCurrent(mightShort);
            if (m_idx == count) break;
            allSimple = false;
            end = m_idx + 1;
            while (end < count && isUnicodeMark(items[end]))
                ++end;
            decomposeCluster(end, alwaysShort);
        } while (m_idx < count);
        items = std::move(m_out);

        // Round two: marks in the order they are drawn.
        if (!allSimple) {
            for (std::size_t i = 0; i < items.size(); ++i) {
                if (combiningClassOf(items[i]) == 0) continue;
                std::size_t end = i + 1;
                while (end < items.size() && combiningClassOf(items[end]) != 0)
                    ++end;
                if (end - i > kMaxCombining) {
                    i = end;
                    continue;
                }
                sortMarks(i, end);
                m_run.shaper->reorderMarks(m_run, i, end);
                i = end;
            }
        }
        // A grapheme joiner between marks that need not be kept apart is not seen by the rules.
        for (std::size_t i = 1; i + 1 < items.size(); ++i) {
            if (items[i].codepoint == 0x034F && (combiningClassOf(items[i + 1]) == 0 ||
                                                 combiningClassOf(items[i - 1]) <= combiningClassOf(items[i + 1]))) {
                items[i].uHidden = false;
            }
        }

        // Round three: put accents back into letters the font has whole.
        if (allSimple ||
            (mode != Normalization::ComposedDiacritics && mode != Normalization::ComposedDiacriticsNoShortCircuit)) {
            return;
        }
        m_out.clear();
        m_out.push_back(items[0]);
        std::size_t starter = 0;
        for (std::size_t i = 1; i < items.size(); ++i) {
            const Item& cur = items[i];
            if (isUnicodeMark(cur) &&
                (starter == m_out.size() - 1 || combiningClassOf(m_out.back()) < combiningClassOf(cur))) {
                char32_t composed = 0;
                if (m_run.shaper->compose(m_run, m_out[starter].codepoint, cur.codepoint, composed)) {
                    const int g = m_font.glyphOf(composed);
                    if (g >= 0) {
                        m_out.push_back(cur);
                        mergeOutClusters(starter, m_out.size(), items, i + 1);
                        m_out.pop_back();
                        Item& s = m_out[starter];
                        setUnicodeProps(s, composed);
                        s.glyph = static_cast<GlyphId>(g);
                        s.notFound = false;
                        continue;
                    }
                }
            }
            m_out.push_back(cur);
            if (combiningClassOf(m_out.back()) == 0) starter = m_out.size() - 1;
        }
        items = std::move(m_out);
    }

private:
    Run& m_run;
    const OutlineFont& m_font;
    std::vector<Item> m_out;
    std::size_t m_idx = 0;

    const Item& cur() const { return m_run.items[m_idx]; }
    void nextChar(GlyphId g, bool notFound = false) {
        Item it = cur();
        it.glyph = g;
        it.notFound = notFound;
        m_out.push_back(it);
        ++m_idx;
    }
    void outputChar(char32_t c, GlyphId g) {
        Item it = cur();
        setUnicodeProps(it, c);
        it.glyph = g;
        it.notFound = false;
        m_out.push_back(it);
    }
    bool has(char32_t c, GlyphId& g) const {
        const int v = m_font.glyphOf(c);
        if (v < 0) return false;
        g = static_cast<GlyphId>(v);
        return true;
    }

    // decompose(): the shortest way the font can show a character.
    unsigned decompose(bool shortest, char32_t ab, int depth = 0) {
        char32_t a = 0, b = 0;
        GlyphId aGlyph = 0, bGlyph = 0;
        if (depth > 16 || !m_run.shaper->decompose(m_run, ab, a, b) || (b != 0 && !has(b, bGlyph))) return 0;
        const bool hasA = has(a, aGlyph);
        if (shortest && hasA) {
            outputChar(a, aGlyph);
            if (b != 0) {
                outputChar(b, bGlyph);
                return 2;
            }
            return 1;
        }
        if (const unsigned r = decompose(shortest, a, depth + 1); r != 0) {
            if (b != 0) {
                outputChar(b, bGlyph);
                return r + 1;
            }
            return r;
        }
        if (hasA) {
            outputChar(a, aGlyph);
            if (b != 0) {
                outputChar(b, bGlyph);
                return 2;
            }
            return 1;
        }
        return 0;
    }

    void decomposeCurrent(bool shortest) {
        const char32_t u = cur().codepoint;
        GlyphId g = 0;
        if (shortest && has(u, g)) {
            nextChar(g);
            return;
        }
        if (decompose(shortest, u) != 0) {
            ++m_idx;
            return;
        }
        if (!shortest && has(u, g)) {
            nextChar(g);
            return;
        }
        // Spaces the font lacks are drawn as its space (their widths are set later).
        if (cur().gc == Category::Zs && u != 0x1680 && has(U' ', g)) {
            nextChar(g);
            return;
        }
        if (u == 0x2011 && has(0x2010, g)) { // the no-break hyphen as a hyphen
            nextChar(g);
            return;
        }
        nextChar(0, true);
    }

    void decomposeCluster(std::size_t end, bool shortest) {
        for (std::size_t i = m_idx; i < end; ++i) {
            if (!isVariationSelector(m_run.items[i].codepoint)) continue;
            // A variation selector: no taking apart (simpler than HarfBuzz: no variation letters).
            while (m_idx < end) {
                GlyphId g = 0;
                const bool found = has(cur().codepoint, g);
                nextChar(g, !found);
            }
            return;
        }
        while (m_idx < end)
            decomposeCurrent(shortest);
    }

    // hb_buffer_t::sort: insertion sort by combining class, clusters merged where letters move.
    void sortMarks(std::size_t start, std::size_t end) {
        std::vector<Item>& items = m_run.items;
        for (std::size_t i = start + 1; i < end; ++i) {
            std::size_t j = i;
            while (j > start && combiningClassOf(items[j - 1]) > combiningClassOf(items[i]))
                --j;
            if (i == j) continue;
            m_run.mergeClusters(j, i + 1);
            const Item t = items[i];
            std::move_backward(items.begin() + static_cast<std::ptrdiff_t>(j),
                               items.begin() + static_cast<std::ptrdiff_t>(i),
                               items.begin() + static_cast<std::ptrdiff_t>(i + 1));
            items[j] = t;
        }
    }

    // merge_out_clusters, continuing into the letters not yet copied.
    void mergeOutClusters(std::size_t start, std::size_t end, std::vector<Item>& input, std::size_t inputAt) {
        if (end - start < 2) return;
        std::uint32_t cluster = m_out[start].cluster;
        for (std::size_t i = start + 1; i < end; ++i)
            cluster = std::min(cluster, m_out[i].cluster);
        while (start > 0 && m_out[start - 1].cluster == m_out[start].cluster)
            --start;
        while (end < m_out.size() && m_out[end - 1].cluster == m_out[end].cluster)
            ++end;
        if (end == m_out.size()) {
            const std::uint32_t old = m_out[end - 1].cluster;
            for (std::size_t i = inputAt; i < input.size() && input[i].cluster == old; ++i)
                input[i].cluster = cluster;
        }
        for (std::size_t i = start; i < end; ++i)
            m_out[i].cluster = cluster;
    }
};

// --- Arabic joining (hb-ot-shaper-arabic.cc) -------------------------------------------------

enum Action : std::uint8_t { Isol, Fina, Fin2, Fin3, Medi, Med2, Init, NoAction };
constexpr std::array<std::uint32_t, 7> kFormTags{tag("isol"), tag("fina"), tag("fin2"), tag("fin3"),
                                                 tag("medi"), tag("med2"), tag("init")};
bool isSyriacForm(std::uint32_t t) { return t == tag("fin2") || t == tag("fin3") || t == tag("med2"); }

enum JoiningColumn : std::uint8_t { JU, JL, JR, JD, JAlaph, JDalathRish, JT };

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
    {{NoAction, NoAction, 0},
     {NoAction, Isol, 2},
     {NoAction, Isol, 1},
     {NoAction, Isol, 2},
     {NoAction, Isol, 1},
     {NoAction, Isol, 6}},
    // 1: the letter before joins only on its other side (R, or an alaph alone)
    {{NoAction, NoAction, 0},
     {NoAction, Isol, 2},
     {NoAction, Isol, 1},
     {NoAction, Isol, 2},
     {NoAction, Fin2, 5},
     {NoAction, Isol, 6}},
    // 2: the letter before (D or L) stands alone and would join
    {{NoAction, NoAction, 0}, {NoAction, Isol, 2}, {Init, Fina, 1}, {Init, Fina, 3}, {Init, Fina, 4}, {Init, Fina, 6}},
    // 3: the letter before (D) is final and would join
    {{NoAction, NoAction, 0}, {NoAction, Isol, 2}, {Medi, Fina, 1}, {Medi, Fina, 3}, {Medi, Fina, 4}, {Medi, Fina, 6}},
    // 4: the letter before is a final alaph
    {{NoAction, NoAction, 0}, {NoAction, Isol, 2}, {Med2, Isol, 1}, {Med2, Isol, 2}, {Med2, Fin2, 5}, {Med2, Isol, 6}},
    // 5: the letter before is an alaph in its second or third final form
    {{NoAction, NoAction, 0}, {NoAction, Isol, 2}, {Isol, Isol, 1}, {Isol, Isol, 2}, {Isol, Fin2, 5}, {Isol, Isol, 6}},
    // 6: the letter before is a dalath or rish
    {{NoAction, NoAction, 0},
     {NoAction, Isol, 2},
     {NoAction, Isol, 1},
     {NoAction, Isol, 2},
     {NoAction, Fin3, 5},
     {NoAction, Isol, 6}},
};

constexpr std::size_t kContextLength = 5; // characters of context HarfBuzz keeps (CONTEXT_LENGTH)

} // namespace

void arabicJoining(Run& run) {
    std::vector<Item>& items = run.items;
    unsigned state = 0;
    for (std::size_t k = 0; k < kContextLength && k < run.runStart; ++k) { // the letters before the run
        const JoiningColumn c = joiningColumn(run.text[run.runStart - 1 - k]);
        if (c == JT) continue;
        state = kJoiningStates[state][c].nextState;
        break;
    }
    std::size_t prev = items.size();
    for (std::size_t i = 0; i < items.size(); ++i) {
        const JoiningColumn c = joiningColumn(items[i].codepoint);
        if (c == JT) {
            items[i].action = NoAction;
            continue;
        }
        const JoiningEntry& e = kJoiningStates[state][c];
        if (e.prevAction != NoAction && prev != items.size()) items[prev].action = e.prevAction;
        items[i].action = e.currAction;
        prev = i;
        state = e.nextState;
    }
    for (std::size_t k = 0; k < kContextLength && run.runEnd + k < run.text.size(); ++k) { // the letters after
        const JoiningColumn c = joiningColumn(run.text[run.runEnd + k]);
        if (c == JT) continue;
        const JoiningEntry& e = kJoiningStates[state][c];
        if (e.prevAction != NoAction && prev != items.size()) items[prev].action = e.prevAction;
        break;
    }
}

std::array<std::uint32_t, 8> arabicFormMasks(const Map& map) {
    std::array<std::uint32_t, 8> masks{};
    for (std::size_t i = 0; i < kFormTags.size(); ++i)
        masks[i] = map.oneMask(kFormTags[i]);
    return masks;
}

namespace {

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

class DefaultShaper : public ScriptShaper {};

class ArabicShaper : public ScriptShaper {
public:
    explicit ArabicShaper(Script script) : m_arabic(scriptCode(script) == "Arab") {}
    [[nodiscard]] bool hasCollectFeatures() const override { return true; }
    void collectFeatures(Planner& p) override {
        // stch's rules are applied, but HarfBuzz's stretching step after them (repeating
        // pieces of Syriac's abbreviation mark across the word) is not done.
        p.enableFeature(tag("stch"));
        p.addGsubPause(nullptr);
        p.enableFeature(tag("ccmp"), kFeatureManualZwj);
        p.enableFeature(tag("locl"), kFeatureManualZwj);
        p.addGsubPause(nullptr);
        for (std::uint32_t f : kFormTags) {
            const bool fallback = m_arabic && !isSyriacForm(f);
            p.addFeature(f, kFeatureManualZwj | (fallback ? kFeatureHasFallback : 0u));
            p.addGsubPause(nullptr);
        }
        p.addGsubPause(nullptr);
        p.enableFeature(tag("rlig"), kFeatureManualZwj | kFeatureHasFallback);
        if (m_arabic) p.addGsubPause([this](Run& run) { fallbackShape(run); });
        p.enableFeature(tag("calt"), kFeatureManualZwj);
        if (!p.hasFeature(tag("rclt"))) {
            p.addGsubPause(nullptr);
            p.enableFeature(tag("rclt"), kFeatureManualZwj);
        }
        p.enableFeature(tag("liga"), kFeatureManualZwj);
        p.enableFeature(tag("clig"), kFeatureManualZwj);
        p.enableFeature(tag("mset"), kFeatureManualZwj);
    }
    void planned(const Map& map, const OutlineFont&, Script) override {
        m_masks = arabicFormMasks(map);
        m_fallback = m_arabic;
        for (std::uint32_t f : kFormTags) {
            const FeatureMap* fm = map.feature(f);
            const bool needsFallback = fm != nullptr && !fm->found[0] && !fm->found[1];
            m_fallback = m_fallback && (isSyriacForm(f) || needsFallback);
        }
        m_rligFound = map.found(0, tag("rlig"));
    }
    void setupMasks(Run& run) override {
        arabicJoining(run);
        if (scriptCode(run.script) == "Mong") {
            for (std::size_t i = 1; i < run.items.size(); ++i) {
                const char32_t c = run.items[i].codepoint;
                if ((c >= 0x180B && c <= 0x180D) || c == 0x180F) run.items[i].action = run.items[i - 1].action;
            }
        }
        for (Item& it : run.items)
            it.mask |= m_masks[std::min<std::size_t>(it.action, 7)];
    }
    // reorder_marks_arabic: hamza and other "modifier" marks right after the letter.
    void reorderMarks(Run& run, std::size_t start, std::size_t end) override {
        std::vector<Item>& items = run.items;
        std::size_t i = start;
        for (unsigned cc = 220; cc <= 230; cc += 10) {
            while (i < end && combiningClassOf(items[i]) < cc)
                ++i;
            if (i == end) break;
            if (combiningClassOf(items[i]) > cc) continue;
            std::size_t j = i;
            while (j < end && combiningClassOf(items[j]) == cc && isModifierCombiningMark(items[j].codepoint))
                ++j;
            if (i == j) continue;
            run.mergeClusters(start, j);
            std::rotate(items.begin() + static_cast<std::ptrdiff_t>(start),
                        items.begin() + static_cast<std::ptrdiff_t>(i), items.begin() + static_cast<std::ptrdiff_t>(j));
            const std::size_t newStart = start + j - i;
            const std::uint8_t newClass = cc == 220 ? 25 : 26; // still sorted (HarfBuzz's CCC22 and CCC26)
            for (; start < newStart; ++start)
                items[start].ccc = newClass;
            i = j;
        }
    }

private:
    bool m_arabic = false;
    bool m_fallback = false;
    bool m_rligFound = false;
    std::array<std::uint32_t, 8> m_masks{};

    // Fonts with Arabic presentation forms but no joining rules (arabic_fallback_shape;
    // simpler than HarfBuzz: the forms and the lam-alef ligatures only).
    void fallbackShape(Run& run) const {
        if (!m_fallback) return;
        std::vector<Item>& items = run.items;
        static constexpr std::array<ArabicForm, 7> kForm{ArabicForm::Alone,  ArabicForm::Final,  ArabicForm::Final,
                                                         ArabicForm::Final,  ArabicForm::Medial, ArabicForm::Medial,
                                                         ArabicForm::Initial};
        for (Item& it : items) {
            if (it.action >= NoAction) continue;
            const char32_t p = arabicForm(it.codepoint, kForm[it.action]);
            const int g = p != 0 ? run.font.glyphOf(p) : -1;
            if (g >= 0) {
                it.glyph = static_cast<GlyphId>(g);
                it.substituted = true;
            }
        }
        if (m_rligFound) return;
        for (std::size_t i = 0; i + 1 < items.size(); ++i) {
            if (items[i].codepoint != 0x644 || (items[i].action != Init && items[i].action != Medi)) continue;
            std::size_t j = i + 1;
            while (j < items.size() && (items[j].props & kMark) != 0)
                ++j;
            if (j >= items.size() || items[j].action != Fina) continue;
            const char32_t p =
                arabicForm(0x644, items[i].action == Init ? ArabicForm::Alone : ArabicForm::Final, items[j].codepoint);
            const int g = p != 0 ? run.font.glyphOf(p) : -1;
            if (g < 0) continue;
            items[i].glyph = static_cast<GlyphId>(g);
            items[i].substituted = true;
            run.mergeClusters(i, j + 1);
            items.erase(items.begin() + static_cast<std::ptrdiff_t>(j));
        }
    }
};

class HebrewShaper : public ScriptShaper {
public:
    bool compose(Run& run, char32_t a, char32_t b, char32_t& ab) override {
        if (ScriptShaper::compose(run, a, b, ab)) return true;
        if (run.map.oneMask(tag("mark")) != 0) return false;
        // Presentation forms left out of Unicode's composition, for old fonts.
        static constexpr std::array<char32_t, 27> kDagesh{
            0xFB30, 0xFB31, 0xFB32, 0xFB33, 0xFB34, 0xFB35, 0xFB36, 0, 0xFB38, 0xFB39, 0xFB3A, 0xFB3B, 0xFB3C, 0,
            0xFB3E, 0,      0xFB40, 0xFB41, 0,      0xFB43, 0xFB44, 0, 0xFB46, 0xFB47, 0xFB48, 0xFB49, 0xFB4A};
        ab = 0;
        switch (b) {
        case 0x05B4:
            if (a == 0x05D9) ab = 0xFB1D;
            break;
        case 0x05B7:
            if (a == 0x05F2) ab = 0xFB1F;
            if (a == 0x05D0) ab = 0xFB2E;
            break;
        case 0x05B8:
            if (a == 0x05D0) ab = 0xFB2F;
            break;
        case 0x05B9:
            if (a == 0x05D5) ab = 0xFB4B;
            break;
        case 0x05BC:
            if (a >= 0x05D0 && a <= 0x05EA) ab = kDagesh[a - 0x05D0];
            if (a == 0xFB2A) ab = 0xFB2C;
            if (a == 0xFB2B) ab = 0xFB2D;
            break;
        case 0x05BF:
            if (a == 0x05D1) ab = 0xFB4C;
            if (a == 0x05DB) ab = 0xFB4D;
            if (a == 0x05E4) ab = 0xFB4E;
            break;
        case 0x05C1:
            if (a == 0x05E9) ab = 0xFB2A;
            if (a == 0xFB49) ab = 0xFB2C;
            break;
        case 0x05C2:
            if (a == 0x05E9) ab = 0xFB2B;
            if (a == 0xFB49) ab = 0xFB2D;
            break;
        default: break;
        }
        return ab != 0;
    }
    // reorder_marks_hebrew: patah or qamats, then sheva or hiriq, then meteg
    // (or a mark below): the last two change places (the SBL Hebrew order).
    void reorderMarks(Run& run, std::size_t start, std::size_t end) override {
        std::vector<Item>& items = run.items;
        for (std::size_t i = start + 2; i < end; ++i) {
            const unsigned c0 = combiningClassOf(items[i - 2]), c1 = combiningClassOf(items[i - 1]),
                           c2 = combiningClassOf(items[i]);
            if ((c0 == 20 || c0 == 21) && (c1 == 22 || c1 == 23) && (c2 == 25 || c2 == 220)) {
                run.mergeClusters(i - 1, i + 1);
                std::swap(items[i - 1], items[i]);
                break;
            }
        }
    }
    [[nodiscard]] std::uint32_t gposTag() const override { return tag("hebr"); }
};

bool inList(std::string_view code, std::initializer_list<std::string_view> list) {
    return std::find(list.begin(), list.end(), code) != list.end();
}

// hb_ot_shaper_categorize
std::unique_ptr<ScriptShaper> chooseShaper(Script script, std::uint32_t chosen) {
    const std::string_view code = scriptCode(script);
    const bool plain = chosen == tag("DFLT") || chosen == tag("latn");
    if (code == "Arab" || code == "Syrc") {
        if (chosen != tag("DFLT") || code == "Arab") return std::make_unique<ArabicShaper>(script);
        return std::make_unique<DefaultShaper>();
    }
    if (code == "Thai" || code == "Laoo") return makeThaiShaper(script);
    if (code == "Hebr") return std::make_unique<HebrewShaper>();
    if (inList(code, {"Beng", "Deva", "Gujr", "Guru", "Knda", "Mlym", "Orya", "Taml", "Telu"})) {
        if (plain) return std::make_unique<DefaultShaper>();
        if ((chosen & 0xFF) == '3') return makeUseShaper(script);
        return makeIndicShaper(script);
    }
    if (code == "Khmr") return makeKhmerShaper();
    if (code == "Mymr") {
        if (plain || chosen == tag("mymr")) return std::make_unique<DefaultShaper>();
        return makeMyanmarShaper();
    }
    if (inList(code,
               {"Tibt", "Mong", "Sinh", "Buhd", "Hano", "Tglg", "Tagb", "Limb", "Tale", "Bugi", "Khar", "Sylo", "Tfng",
                "Bali", "Nkoo", "Phag", "Cham", "Kali", "Lepc", "Rjng", "Saur", "Sund", "Egyp", "Java", "Kthi", "Mtei",
                "Lana", "Tavt", "Batk", "Brah", "Mand", "Cakm", "Plrd", "Shrd", "Takr", "Dupl", "Gran", "Khoj", "Sind",
                "Mahj", "Mani", "Modi", "Hmng", "Phlp", "Sidd", "Tirh", "Ahom", "Mult", "Adlm", "Bhks", "Marc", "Newa",
                "Gonm", "Soyo", "Zanb", "Dogr", "Gong", "Rohg", "Maka", "Medf", "Sogo", "Sogd", "Elym", "Nand", "Hmnp",
                "Wcho", "Chrs", "Diak", "Kits", "Yezi", "Cpmn", "Ougr", "Tnsa", "Toto", "Vith", "Kawi", "Nagm"})) {
        if (plain) return std::make_unique<DefaultShaper>();
        return makeUseShaper(script);
    }
    return std::make_unique<DefaultShaper>();
}

// --- marks placed by their combining class, for fonts with no rules for them ----------------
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
        if (isUnicodeMark(items[b])) continue;
        const project::OutlineGlyph& base = font.glyphs[items[b].glyph];
        std::int32_t top = base.yMax, bottom = base.yMin;
        for (std::size_t m = b + 1; m < items.size() && isUnicodeMark(items[m]) && items[m].cluster == items[b].cluster;
             ++m) {
            Item& it = items[m];
            if (it.attach != 0 || it.advance != 0) break;
            const project::OutlineGlyph& g = font.glyphs[it.glyph];
            if (g.blank()) continue;
            const Place place = placeOf(combiningClassOf(it));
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
            const std::int32_t pen = rightToLeft ? 0 : items[b].advance;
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

bool isLetter(Category c) {
    return c == Category::Lu || c == Category::Ll || c == Category::Lt || c == Category::Lm || c == Category::Lo;
}

// delete_glyphs_inplace for the characters drawn as nothing.
void removeIgnorables(Run& run) {
    std::vector<Item>& items = run.items;
    std::size_t j = 0;
    const std::size_t count = items.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (isDefaultIgnorable(items[i])) {
            const std::uint32_t cluster = items[i].cluster;
            if (i + 1 < count && cluster == items[i + 1].cluster) continue; // its cluster lives on
            if (j != 0) {
                if (cluster < items[j - 1].cluster) { // its cluster joins the one before
                    const std::uint32_t old = items[j - 1].cluster;
                    for (std::size_t k = j; k > 0 && items[k - 1].cluster == old; --k)
                        items[k - 1].cluster = cluster;
                }
                continue;
            }
            if (i + 1 < count) run.mergeClusters(i, i + 2); // or the one after
            continue;
        }
        if (j != i) items[j] = items[i];
        ++j;
    }
    items.resize(j);
}

} // namespace
} // namespace detail

using namespace detail;

std::uint32_t scriptTag(Script script) {
    if (script == kScriptCommon || script == kScriptInherited || script == kScriptUnknown) return 0;
    const std::string_view code = scriptCode(script);
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 8> kSpecial{{{"Hira", "kana"},
                                                                                            {"Laoo", "lao "},
                                                                                            {"Yiii", "yi  "},
                                                                                            {"Nkoo", "nko "},
                                                                                            {"Vaii", "vai "},
                                                                                            {"Hrkt", "kana"},
                                                                                            {"Zmth", "math"},
                                                                                            {"Copt", "copt"}}};
    std::string t(code);
    for (const auto& [c, special] : kSpecial) {
        if (c == code) t = special;
    }
    if (t.size() != 4) return 0;
    if (t[0] >= 'A' && t[0] <= 'Z') t[0] = static_cast<char>(t[0] - 'A' + 'a');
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

    // The plan: the script shaper and the font's features, stage by stage.
    Planner planner(font, runScript, rightToLeft);
    std::unique_ptr<ScriptShaper> shaper = chooseShaper(runScript, planner.chosenScript[0]);
    {
        Planner& p = planner;
        p.enableFeature(tag("rvrn"));
        p.addGsubPause(nullptr);
        if (rightToLeft) {
            p.enableFeature(tag("rtla"));
            p.addFeature(tag("rtlm"));
        } else {
            p.enableFeature(tag("ltra"));
            p.enableFeature(tag("ltrm"));
        }
        // (HarfBuzz's automatic fractions, rand and trak: their rules are not kept.)
        if (shaper->hasCollectFeatures()) {
            p.simple = false;
            shaper->collectFeatures(p);
        }
        for (const char* f : {"abvm", "blwm", "ccmp", "locl", "rlig"})
            p.enableFeature(tag({f[0], f[1], f[2], f[3], 0}));
        p.enableFeature(tag("mark"), kFeatureManualJoiners);
        p.enableFeature(tag("mkmk"), kFeatureManualJoiners);
        for (const char* f : {"calt", "clig", "curs", "dist", "liga", "rclt"})
            p.enableFeature(tag({f[0], f[1], f[2], f[3], 0}));
        p.enableFeature(tag("kern"), kFeatureHasFallback);
        shaper->overrideFeatures(p);
    }
    Run run(font, runScript);
    run.map = planner.compile();
    run.shaper = shaper.get();
    run.text = text;
    run.runStart = start;
    run.runEnd = end;
    run.rightToLeft = rightToLeft;
    shaper->planned(run.map, font, runScript);
    std::vector<Item>& items = run.items;

    // Characters, with their Unicode properties.
    items.reserve(end - start + 1);
    for (std::size_t i = start; i < end; ++i) {
        Item it;
        it.mask = run.map.globalMask;
        it.cluster = static_cast<std::uint32_t>(i);
        setUnicodeProps(it, text[i]);
        items.push_back(it);
    }
    // hb_set_unicode_props: more characters that join the cluster before them.
    for (std::size_t i = 0; i < items.size(); ++i) {
        Item& it = items[i];
        const char32_t c = it.codepoint;
        if ((c >= 0x1F3FB && c <= 0x1F3FF) || it.zwj || (c >= 0xE0020 && c <= 0xE007F) || c == 0xFF9E || c == 0xFF9F) {
            it.continuation = true;
        } else if (c >= 0x1F1E6 && c <= 0x1F1FF && i > 0 && items[i - 1].codepoint >= 0x1F1E6 &&
                   items[i - 1].codepoint <= 0x1F1FF && !items[i - 1].continuation) {
            it.continuation = true; // the second regional indicator of a flag
        }
    }
    // A mark with no letter before it is shown on a dotted circle, if the font has one.
    if (start == 0 && isUnicodeMark(items.front()) && font.glyphOf(0x25CC) >= 0) {
        Item circle = items.front();
        setUnicodeProps(circle, 0x25CC);
        items.insert(items.begin(), circle);
    }
    // Clusters: a letter with the marks (and joiners) after it.
    for (std::size_t i = 1; i < items.size(); ++i) {
        if (items[i].continuation) items[i].cluster = items[i - 1].cluster;
    }
    // HarfBuzz shapes a run in its script's own direction (hb_ensure_native_direction):
    // left-to-right text in a right-to-left script is shaped right to left, a
    // grapheme at a time in reverse, and the other way round. Numbers alone stay as they are.
    {
        const std::string_view code = scriptCode(runScript);
        const bool either = code == "Hung" || code == "Ital" || code == "Runr" || code == "Tfng";
        bool nativeRtl = rightToLeftScript(runScript);
        if (nativeRtl && !rightToLeft) {
            bool number = false, letter = false, flag = false;
            for (const Item& it : items) {
                if (it.gc == Category::Nd) {
                    number = true;
                } else if (isLetter(it.gc)) {
                    letter = true;
                    break;
                } else if (it.codepoint >= 0x1F1E6 && it.codepoint <= 0x1F1FF) {
                    flag = true;
                }
            }
            if ((number || flag) && !letter) nativeRtl = false;
        }
        if (!either && nativeRtl != rightToLeft) {
            std::vector<Item> flipped;
            flipped.reserve(items.size());
            for (std::size_t e = items.size(); e > 0;) {
                std::size_t s = e - 1;
                while (s > 0 && items[s].continuation)
                    --s;
                flipped.insert(flipped.end(), items.begin() + static_cast<std::ptrdiff_t>(s),
                               items.begin() + static_cast<std::ptrdiff_t>(e));
                e = s;
            }
            items = std::move(flipped);
            run.rightToLeft = !rightToLeft;
        }
    }
    shaper->preprocessText(run);

    // Mirrored characters in right-to-left text.
    if (rightToLeft) {
        const std::uint32_t rtlm = run.map.oneMask(tag("rtlm"));
        for (Item& it : items) {
            const char32_t m = mirror(it.codepoint);
            if (m != 0 && m != it.codepoint && font.glyphOf(m) >= 0) {
                it.codepoint = m;
            } else {
                it.mask |= rtlm;
            }
        }
    }
    Normalizer(run).run();
    shaper->setupMasks(run);

    // Letters for the characters the font lacks (simpler than HarfBuzz, which
    // draws its empty box: '?', a space, or nothing for a mark).
    const int question = font.glyphOf(U'?');
    const int space = font.glyphOf(U' ');
    for (Item& it : items) {
        if (!it.notFound) continue;
        it.notFound = false;
        const char32_t c = it.codepoint;
        int g = -1;
        if (c == U'\t') {
            g = space;
            it.tab = true;
        } else if (it.gc == Category::Zs || c == 0x2007 || c == 0x2008) {
            g = space;
        } else if (it.ignorable) {
            g = 0;
        } else if (it.gc == Category::Mn || it.gc == Category::Me) {
            g = -1; // a '?' on top of the letter would only be in the way
        } else {
            g = question;
        }
        if (g < 0) {
            g = 0;
            it.hidden = true;
        }
        it.glyph = static_cast<GlyphId>(g);
    }
    // Their kinds: from the font, or guessed from the characters.
    for (Item& it : items) {
        if (font.glyphs[it.glyph].kind != project::GlyphKind::Unknown) {
            it.props = gdefProps(font, it.glyph);
        } else {
            it.props = it.gc != Category::Mn || isDefaultIgnorable(it) ? kBase : kMark;
        }
    }

    // The font's letter rules (GSUB), stage by stage.
    Engine(run, 0).apply();

    // Positions: each letter's own advance, then the font's position rules (GPOS).
    for (Item& it : items) {
        it.advance = font.glyphs[it.glyph].advance;
        const int w = spaceWidth(it.codepoint, font.unitsPerEm);
        if (w >= 0 && font.glyphOf(it.codepoint) < 0) it.advance = w;
        if (it.hidden) it.advance = it.codepoint == U' ' || it.codepoint == U'\t' ? font.unitsPerEm / 2 : 0;
        if (it.tab) it.advance *= 4;
    }
    const project::ShapingTables& t = font.shaping;
    const bool applyGpos = (!t.positions.empty() || !t.positionScripts.empty()) &&
                           (shaper->gposTag() == 0 || shaper->gposTag() == run.map.chosenScript[1]);
    const ZeroWidthMarks zero = shaper->zeroWidthMarks();
    const bool adjust = !applyGpos && !run.rightToLeft;
    const auto zeroMarks = [&] {
        for (Item& it : items) {
            if ((it.props & kMark) == 0) continue;
            if (adjust) it.x -= it.advance;
            it.advance = 0;
        }
    };
    if (zero == ZeroWidthMarks::ByGdefEarly) zeroMarks();
    if (applyGpos) Engine(run, 1).apply();
    if (zero == ZeroWidthMarks::ByGdefLate) zeroMarks();

    // Attached letters follow what they hang on (propagate_attachment_offsets).
    const bool rtl = run.rightToLeft;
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
                if (!rtl) {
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
    if (!applyGpos && shaper->fallbackPosition()) fallbackMarks(font, items, rtl);

    if (rtl) std::reverse(items.begin(), items.end());
    removeIgnorables(run); // drawn as nothing: gone, their clusters joining a neighbour's
    shaper->postprocessGlyphs(run);

    result.reserve(items.size());
    for (const Item& it : items)
        result.push_back({it.glyph, it.cluster, it.advance, it.x, it.y, it.hidden || it.tab});
    return result;
}

namespace {

// Which font of `faces` each character is drawn with.
std::vector<std::uint8_t> chooseFaces(const Faces& faces, std::span<const char32_t> chars) {
    std::vector<std::uint8_t> out(chars.size(), 0);
    if (faces.fonts.size() < 2) return out;
    const std::size_t count = std::min(faces.fonts.size(), kMaxFaces);
    const auto has = [&](std::size_t f, char32_t c) {
        if (faces.fonts[f] == nullptr) return f == 0 && faces.bitmap != nullptr && faces.bitmap->find(c) != nullptr;
        return faces.fonts[f]->glyphOf(c) >= 0;
    };
    for (std::size_t i = 0; i < chars.size(); ++i) {
        const char32_t c = chars[i];
        if (c == U'\t') continue; // the text's own font measures tabs
        // Marks, joiners and variation selectors stay with the letter before them.
        if (i > 0 && (isMark(c) || drawsNothing(c))) {
            out[i] = out[i - 1];
            continue;
        }
        for (std::size_t f = 0; f < count; ++f) {
            if (has(f, c)) {
                out[i] = static_cast<std::uint8_t>(f);
                break;
            }
        }
    }
    return out;
}

std::shared_ptr<ShapedParagraph> shapeUncached(const Faces& faces, std::u32string_view text, Direction direction) {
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
    const std::vector<std::uint8_t> face = chooseFaces(faces, chars);
    const auto isSpace = [](char32_t c) { return c == U' ' || c == U'\t'; };
    std::size_t i = 0;
    while (i < chars.size()) {
        std::size_t e = i + 1;
        while (e < chars.size() && bidi.levels[e] == bidi.levels[i] && scripts[e] == scripts[i] && face[e] == face[i])
            ++e;
        const bool rtl = (bidi.levels[i] & 1) != 0;
        std::vector<ShapedGlyph> glyphs;
        if (const OutlineFont* font = faces.fonts.empty() ? nullptr : faces.fonts[face[i]]) {
            glyphs = shapeRun(*font, chars, i, e, rtl, scripts[i]);
            for (ShapedGlyph& g : glyphs)
                g.face = face[i];
        } else {
            // A bitmap font: a letter a character, in the order shown.
            for (std::size_t k = i; k < e; ++k) {
                ShapedGlyph g;
                g.cluster = static_cast<std::uint32_t>(k);
                glyphs.push_back(g);
            }
            if (rtl) std::reverse(glyphs.begin(), glyphs.end());
        }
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
    const OutlineFont* one[] = {&font};
    return shapeParagraph(Faces{one, nullptr}, text, direction);
}

std::shared_ptr<const ShapedParagraph> shapeParagraph(const Faces& faces, std::u32string_view text,
                                                      Direction direction) {
    // The key: each font's serial, the direction, the characters.
    std::vector<std::uint64_t> serials;
    bool cached = text.size() <= 4096 && !faces.fonts.empty() && faces.fonts.size() <= kMaxFaces;
    for (std::size_t f = 0; cached && f < faces.fonts.size(); ++f) {
        const std::uint64_t s = faces.fonts[f] != nullptr           ? faces.fonts[f]->serial
                                : f == 0 && faces.bitmap != nullptr ? faces.bitmap->serial
                                                                    : 0;
        cached = s != 0;
        serials.push_back(s);
    }
    if (!cached) return shapeUncached(faces, text, direction);
    thread_local ShapeCache cache;
    const std::size_t head = serials.size() * sizeof(std::uint64_t);
    std::string key(head + 1 + text.size() * sizeof(char32_t), '\0');
    std::memcpy(key.data(), serials.data(), head);
    key[head] = static_cast<char>(direction);
    if (!text.empty()) std::memcpy(key.data() + head + 1, text.data(), text.size() * sizeof(char32_t));
    if (auto it = cache.map.find(key); it != cache.map.end()) {
        cache.order.splice(cache.order.begin(), cache.order, it->second);
        return it->second->value;
    }
    std::shared_ptr<const ShapedParagraph> value = shapeUncached(faces, text, direction);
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

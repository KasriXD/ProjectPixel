#include "Layout.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <format>
#include <map>
#include <set>
#include <stdexcept>

// OpenType's layout tables, read the way the specification describes them
// (https://learn.microsoft.com/typography/opentype/spec/gsub, .../gpos,
// .../gdef, .../chapter2). Every read is checked against the table's end;
// a table that does not fit is left out with a warning (fonts are files the
// creator chose: this runs in Studio, never on players' devices).
namespace px::fontbake::layout {

using project::Anchor;
using project::ClassRange;
using project::ContextRule;
using project::GlyphId;
using project::GlyphRange;
using project::GlyphSet;
using project::Lookup;
using project::LookupKind;
using project::PositionValue;
using project::Subtable;
using project::tag;

// The features the shapers turn on (engine/text: HarfBuzz's lists); a font's
// others (small capitals, swashes...) are for a reader to choose, which games
// do not do.
bool keepSubstitutionFeature(std::uint32_t t) {
    static constexpr std::array kKept{tag("rvrn"), tag("ccmp"), tag("locl"), tag("rlig"), tag("rclt"), tag("calt"),
                                      tag("clig"), tag("liga"), tag("isol"), tag("fina"), tag("fin2"), tag("fin3"),
                                      tag("medi"), tag("med2"), tag("init"), tag("mset"), tag("stch"), tag("rtlm"),
                                      tag("ltrm"), tag("ltra"), tag("rtla"), tag("RQD "),
                                      // Indian and South-East Asian scripts (Indic, Khmer, Myanmar, USE).
                                      tag("nukt"), tag("akhn"), tag("rphf"), tag("rkrf"), tag("pref"), tag("blwf"),
                                      tag("abvf"), tag("half"), tag("pstf"), tag("vatu"), tag("cjct"), tag("cfar"),
                                      tag("pres"), tag("abvs"), tag("blws"), tag("psts"), tag("haln")};
    return std::find(kKept.begin(), kKept.end(), t) != kKept.end();
}

bool keepPositionFeature(std::uint32_t t) {
    static constexpr std::array kKept{tag("kern"), tag("mark"), tag("mkmk"), tag("curs"),
                                      tag("dist"), tag("abvm"), tag("blwm"), tag("RQD ")};
    return std::find(kKept.begin(), kKept.end(), t) != kKept.end();
}

namespace {

constexpr std::size_t kMaxRuleLength = 64;

struct Bad : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class Table {
public:
    explicit Table(std::span<const std::uint8_t> t) : m_t(t) {}
    [[nodiscard]] std::size_t u16(std::size_t at) const {
        if (at > m_t.size() || m_t.size() - at < 2) throw Bad("it ends early");
        return (std::size_t{m_t[at]} << 8) | m_t[at + 1];
    }
    [[nodiscard]] std::size_t u32(std::size_t at) const { return (u16(at) << 16) | u16(at + 2); }
    [[nodiscard]] int s16(std::size_t at) const {
        return static_cast<std::int16_t>(static_cast<std::uint16_t>(u16(at)));
    }
    [[nodiscard]] bool empty() const { return m_t.empty(); }
    [[nodiscard]] std::size_t size() const { return m_t.size(); }

private:
    std::span<const std::uint8_t> m_t;
};

std::vector<GlyphRange> toRanges(std::vector<GlyphId> glyphs) {
    std::sort(glyphs.begin(), glyphs.end());
    glyphs.erase(std::unique(glyphs.begin(), glyphs.end()), glyphs.end());
    std::vector<GlyphRange> out;
    for (GlyphId g : glyphs) {
        if (!out.empty() && out.back().last + 1 == g) {
            out.back().last = g;
        } else {
            out.push_back({g, g});
        }
    }
    return out;
}

class Reader {
public:
    Reader(std::size_t glyphCount, project::ShapingTables& tables) : m_glyphCount(glyphCount), m_tables(tables) {}

    // Sets of letters, kept once each.
    std::uint16_t addSet(std::vector<GlyphId> glyphs) {
        std::vector<GlyphRange> ranges = toRanges(std::move(glyphs));
        std::vector<std::uint32_t> key;
        for (const GlyphRange& r : ranges)
            key.push_back((std::uint32_t{r.first} << 16) | r.last);
        const auto it = m_setIndex.find(key);
        if (it != m_setIndex.end()) return it->second;
        if (m_tables.sets.size() >= 0xFFFE) throw Bad("it has too many sets of letters");
        const auto index = static_cast<std::uint16_t>(m_tables.sets.size());
        m_tables.sets.push_back(GlyphSet{std::move(ranges)});
        m_setIndex.emplace(std::move(key), index);
        return index;
    }

    // A coverage table: its glyphs in the order of their coverage index.
    std::vector<GlyphId> coverage(const Table& t, std::size_t at) const {
        std::vector<GlyphId> out;
        const std::size_t format = t.u16(at);
        if (format == 1) {
            const std::size_t count = t.u16(at + 2);
            for (std::size_t i = 0; i < count; ++i)
                out.push_back(glyph(t.u16(at + 4 + i * 2)));
        } else if (format == 2) {
            const std::size_t count = t.u16(at + 2);
            std::vector<std::pair<std::size_t, GlyphId>> indexed;
            for (std::size_t i = 0; i < count; ++i) {
                const std::size_t r = at + 4 + i * 6;
                const std::size_t first = t.u16(r), last = t.u16(r + 2), index = t.u16(r + 4);
                if (last < first || last - first > 0xFFFF) throw Bad("a coverage range is upside down");
                for (std::size_t g = first; g <= last; ++g)
                    indexed.emplace_back(index + (g - first), glyph(g));
                if (indexed.size() > 0x20000) throw Bad("a coverage table is too large");
            }
            std::stable_sort(indexed.begin(), indexed.end(),
                             [](const auto& a, const auto& b) { return a.first < b.first; });
            for (const auto& [index, g] : indexed)
                out.push_back(g);
        } else {
            throw Bad(std::format("a coverage table has format {}", format));
        }
        return out;
    }

    // A class definition: its ranges (class 0 left out).
    std::vector<ClassRange> classDef(const Table& t, std::size_t at) const {
        std::vector<ClassRange> out;
        const std::size_t format = t.u16(at);
        const auto add = [&](std::size_t g, std::size_t cls) {
            if (cls == 0 || g >= m_glyphCount) return;
            if (!out.empty() && static_cast<std::size_t>(out.back().last) + 1 == g && out.back().cls == cls) {
                out.back().last = static_cast<GlyphId>(g);
            } else if (out.empty() || g > out.back().last) {
                out.push_back({static_cast<GlyphId>(g), static_cast<GlyphId>(g), static_cast<std::uint16_t>(cls)});
            }
        };
        if (format == 1) {
            const std::size_t start = t.u16(at + 2), count = t.u16(at + 4);
            for (std::size_t i = 0; i < count; ++i)
                add(start + i, t.u16(at + 6 + i * 2));
        } else if (format == 2) {
            const std::size_t count = t.u16(at + 2);
            std::vector<std::array<std::size_t, 3>> ranges;
            for (std::size_t i = 0; i < count; ++i) {
                const std::size_t r = at + 4 + i * 6;
                ranges.push_back({t.u16(r), t.u16(r + 2), t.u16(r + 4)});
            }
            std::sort(ranges.begin(), ranges.end());
            for (const auto& [first, last, cls] : ranges) {
                for (std::size_t g = first; g <= last && g < m_glyphCount; ++g)
                    add(g, cls);
            }
        } else {
            throw Bad(std::format("a class definition has format {}", format));
        }
        return out;
    }

    // The letters of one class (class 0: every letter in no class).
    std::vector<GlyphId> classGlyphs(const std::vector<ClassRange>& classes, std::size_t cls) const {
        std::vector<GlyphId> out;
        if (cls != 0) {
            for (const ClassRange& r : classes) {
                if (r.cls != cls) continue;
                for (std::size_t g = r.first; g <= r.last; ++g)
                    out.push_back(static_cast<GlyphId>(g));
            }
            return out;
        }
        std::size_t next = 0;
        for (const ClassRange& r : classes) {
            for (; next < r.first; ++next)
                out.push_back(static_cast<GlyphId>(next));
            next = std::size_t{r.last} + 1;
        }
        for (; next < m_glyphCount; ++next)
            out.push_back(static_cast<GlyphId>(next));
        return out;
    }

    GlyphId glyph(std::size_t g) const {
        if (g >= m_glyphCount) throw Bad(std::format("it names glyph {}; the font has {}", g, m_glyphCount));
        return static_cast<GlyphId>(g);
    }

    std::size_t glyphCount() const { return m_glyphCount; }
    // Forgets the sets after the first `count` (a table that failed half way).
    void keepSets(std::size_t count) {
        m_tables.sets.resize(std::min(count, m_tables.sets.size()));
        std::erase_if(m_setIndex, [&](const auto& entry) { return entry.second >= count; });
    }
    project::ShapingTables& tables() { return m_tables; }

private:
    std::size_t m_glyphCount;
    project::ShapingTables& m_tables;
    std::map<std::vector<std::uint32_t>, std::uint16_t> m_setIndex;
};

// --- the lists of scripts, features and lookups --------------------------------------------

struct RawFeatures {
    std::vector<project::ScriptFeatures> scripts; // lookup numbers are the font's own
};

RawFeatures readFeatures(const Table& t, bool positioning) {
    RawFeatures out;
    const std::size_t scriptList = t.u16(4), featureList = t.u16(6);
    const std::size_t featureCount = t.u16(featureList);
    const auto featureLookups = [&](std::size_t index, project::FeatureLookups& f) {
        if (index >= featureCount) return false;
        const std::size_t record = featureList + 2 + index * 6;
        f.tag = static_cast<std::uint32_t>(t.u32(record));
        const std::size_t feature = featureList + t.u16(record + 4);
        const std::size_t count = t.u16(feature + 2);
        for (std::size_t k = 0; k < count; ++k)
            f.lookups.push_back(static_cast<std::uint16_t>(t.u16(feature + 4 + k * 2)));
        return true;
    };
    const std::size_t scriptCount = t.u16(scriptList);
    for (std::size_t s = 0; s < scriptCount; ++s) {
        const std::size_t record = scriptList + 2 + s * 6;
        project::ScriptFeatures script;
        script.tag = static_cast<std::uint32_t>(t.u32(record));
        const std::size_t table = scriptList + t.u16(record + 4);
        std::size_t langSys = t.u16(table);
        if (langSys == 0) {
            // No default: a language tagged "dflt" (some fonts do that), as HarfBuzz looks for.
            const std::size_t languages = t.u16(table + 2);
            for (std::size_t k = 0; k < languages && langSys == 0; ++k) {
                if (t.u32(table + 4 + k * 6) == tag("dflt")) langSys = t.u16(table + 4 + k * 6 + 4);
            }
            if (langSys == 0) continue;
        }
        langSys += table;
        const std::size_t required = t.u16(langSys + 2);
        if (required != 0xFFFF) {
            project::FeatureLookups f;
            if (featureLookups(required, f)) {
                f.tag = tag("RQD ");
                script.features.push_back(std::move(f));
            }
        }
        const std::size_t count = t.u16(langSys + 4);
        for (std::size_t k = 0; k < count; ++k) {
            project::FeatureLookups f;
            if (!featureLookups(t.u16(langSys + 6 + k * 2), f)) continue;
            if (!(positioning ? keepPositionFeature(f.tag) : keepSubstitutionFeature(f.tag))) continue;
            // A feature named twice (two records with one tag): the first counts, as in
            // HarfBuzz (hb_ot_layout_collect_features_map) and other shapers.
            auto same = std::find_if(script.features.begin(), script.features.end(),
                                     [&](const project::FeatureLookups& g) { return g.tag == f.tag; });
            if (same == script.features.end()) script.features.push_back(std::move(f));
        }
        for (project::FeatureLookups& f : script.features) {
            std::sort(f.lookups.begin(), f.lookups.end());
            f.lookups.erase(std::unique(f.lookups.begin(), f.lookups.end()), f.lookups.end());
        }
        out.scripts.push_back(std::move(script));
    }
    return out;
}

// --- reading lookups --------------------------------------------------------------------

class LookupReader {
public:
    LookupReader(const Table& t, Reader& reader, bool positioning, const std::vector<std::uint16_t>& markSets)
        : m_t(t), m_r(reader), m_positioning(positioning), m_markSets(markSets) {}

    // Reads lookup `index` (the font's number); the lookups its rules name are
    // added to `wanted`.
    Lookup read(std::size_t index, std::set<std::size_t>& wanted) {
        const std::size_t list = m_t.u16(8);
        const std::size_t count = m_t.u16(list);
        if (index >= count) throw Bad(std::format("a feature names lookup {}; there are {}", index, count));
        const std::size_t at = list + m_t.u16(list + 2 + index * 2);
        const std::size_t type = m_t.u16(at);
        Lookup lookup;
        lookup.flags = static_cast<std::uint16_t>(m_t.u16(at + 2));
        const std::size_t subtables = m_t.u16(at + 4);
        if ((lookup.flags & 0x10) != 0) {
            const std::size_t set = m_t.u16(at + 6 + subtables * 2);
            lookup.markFilter = set < m_markSets.size() ? m_markSets[set] : project::kNoSet;
            if (lookup.markFilter == project::kNoSet) lookup.flags = static_cast<std::uint16_t>(lookup.flags & ~0x10);
        }
        bool kindSet = false;
        for (std::size_t s = 0; s < subtables; ++s) {
            std::size_t sub = at + m_t.u16(at + 6 + s * 2);
            std::size_t subType = type;
            if ((!m_positioning && type == 7) || (m_positioning && type == 9)) { // extension
                if (m_t.u16(sub) != 1) throw Bad("an extension has an unknown format");
                subType = m_t.u16(sub + 2);
                sub += m_t.u32(sub + 4);
            }
            const LookupKind kind = kindOf(subType);
            if (!kindSet) {
                lookup.kind = kind;
                kindSet = true;
            } else if (kind != lookup.kind) {
                throw Bad("a lookup mixes kinds of subtables");
            }
            Subtable out;
            if (readSubtable(subType, sub, out, wanted)) lookup.subtables.push_back(std::move(out));
        }
        if (!kindSet) lookup.kind = m_positioning ? LookupKind::SinglePosition : LookupKind::Single;
        return lookup;
    }

private:
    LookupKind kindOf(std::size_t type) const {
        if (!m_positioning) {
            switch (type) {
            case 1:
            case 3: return LookupKind::Single; // alternates: the first one, as a feature's value 1 picks
            case 2: return LookupKind::Multiple;
            case 4: return LookupKind::Ligature;
            case 5:
            case 6: return LookupKind::Context;
            case 8: return LookupKind::ReverseChain;
            default: break;
            }
        } else {
            switch (type) {
            case 1: return LookupKind::SinglePosition;
            case 2: return LookupKind::PairPosition;
            case 3: return LookupKind::Cursive;
            case 4: return LookupKind::MarkToBase;
            case 5: return LookupKind::MarkToLigature;
            case 6: return LookupKind::MarkToMark;
            case 7:
            case 8: return LookupKind::ContextPosition;
            default: break;
            }
        }
        throw Bad(std::format("a lookup has an unknown type ({})", type));
    }

    PositionValue value(std::size_t at, std::size_t format) const {
        PositionValue v;
        std::size_t p = at;
        if ((format & 1) != 0) {
            v.x = static_cast<std::int16_t>(m_t.s16(p));
            p += 2;
        }
        if ((format & 2) != 0) {
            v.y = static_cast<std::int16_t>(m_t.s16(p));
            p += 2;
        }
        if ((format & 4) != 0) v.advance = static_cast<std::int16_t>(m_t.s16(p));
        return v;
    }
    static std::size_t valueSize(std::size_t format) {
        return static_cast<std::size_t>(std::popcount(static_cast<unsigned>(format & 0xFF))) * 2;
    }
    Anchor anchor(std::size_t at) const {
        Anchor a;
        a.present = true;
        a.x = static_cast<std::int16_t>(m_t.s16(at + 2));
        a.y = static_cast<std::int16_t>(m_t.s16(at + 4));
        return a;
    }

    // Context rules (GSUB 5 and 6, GPOS 7 and 8).
    void contextRules(std::size_t sub, bool chained, Subtable& out, std::set<std::size_t>& wanted) {
        const std::size_t format = m_t.u16(sub);
        const auto records = [&](std::size_t at, std::size_t count, ContextRule& rule) {
            for (std::size_t k = 0; k < count; ++k) {
                project::NestedLookup n;
                n.position = static_cast<std::uint16_t>(m_t.u16(at + k * 4));
                n.lookup = static_cast<std::uint16_t>(m_t.u16(at + k * 4 + 2));
                if (n.position >= rule.input.size()) continue;
                wanted.insert(n.lookup);
                rule.lookups.push_back(n);
            }
        };
        const auto fits = [](const ContextRule& r) {
            return r.input.size() <= kMaxRuleLength && r.backtrack.size() <= kMaxRuleLength &&
                   r.lookahead.size() <= kMaxRuleLength && r.lookups.size() <= kMaxRuleLength;
        };
        if (format == 1 || format == 2) {
            const std::vector<GlyphId> cover = m_r.coverage(m_t, sub + m_t.u16(sub + 2));
            std::vector<ClassRange> backClasses, inputClasses, aheadClasses;
            std::size_t sets = 0, setsAt = 0;
            if (format == 1) {
                sets = m_t.u16(sub + 4);
                setsAt = sub + 6;
            } else if (!chained) {
                inputClasses = m_r.classDef(m_t, sub + m_t.u16(sub + 4));
                sets = m_t.u16(sub + 6);
                setsAt = sub + 8;
            } else {
                if (m_t.u16(sub + 4) != 0) backClasses = m_r.classDef(m_t, sub + m_t.u16(sub + 4));
                inputClasses = m_r.classDef(m_t, sub + m_t.u16(sub + 6));
                if (m_t.u16(sub + 8) != 0) aheadClasses = m_r.classDef(m_t, sub + m_t.u16(sub + 8));
                sets = m_t.u16(sub + 10);
                setsAt = sub + 12;
            }
            const auto setOf = [&](const std::vector<ClassRange>& classes, std::size_t v) -> std::uint16_t {
                if (format == 1) return m_r.addSet({m_r.glyph(v)});
                return m_r.addSet(m_r.classGlyphs(classes, v));
            };
            for (std::size_t i = 0; i < sets; ++i) {
                const std::size_t setOffset = m_t.u16(setsAt + i * 2);
                if (setOffset == 0) continue;
                const std::size_t set = sub + setOffset;
                // The letters this set of rules starts at.
                std::vector<GlyphId> first;
                if (format == 1) {
                    if (i < cover.size()) first.push_back(cover[i]);
                } else {
                    for (GlyphId g : cover) {
                        if (project::PairClasses::classOf(inputClasses, g) == i) first.push_back(g);
                    }
                }
                if (first.empty()) continue;
                const std::uint16_t firstSet = m_r.addSet(first);
                const std::size_t rules = m_t.u16(set);
                for (std::size_t k = 0; k < rules; ++k) {
                    std::size_t at = set + m_t.u16(set + 2 + k * 2);
                    ContextRule rule;
                    if (chained) {
                        const std::size_t back = m_t.u16(at);
                        for (std::size_t j = 0; j < back; ++j)
                            rule.backtrack.push_back(setOf(backClasses, m_t.u16(at + 2 + j * 2)));
                        at += 2 + back * 2;
                    }
                    const std::size_t inputCount = m_t.u16(at);
                    if (inputCount == 0) continue;
                    std::size_t lookupCount = 0;
                    if (!chained) {
                        lookupCount = m_t.u16(at + 2);
                        at += 4;
                    } else {
                        at += 2;
                    }
                    rule.input.push_back(firstSet);
                    for (std::size_t j = 1; j < inputCount; ++j)
                        rule.input.push_back(setOf(inputClasses, m_t.u16(at + (j - 1) * 2)));
                    at += (inputCount - 1) * 2;
                    if (chained) {
                        const std::size_t ahead = m_t.u16(at);
                        for (std::size_t j = 0; j < ahead; ++j)
                            rule.lookahead.push_back(setOf(aheadClasses, m_t.u16(at + 2 + j * 2)));
                        at += 2 + ahead * 2;
                        lookupCount = m_t.u16(at);
                        at += 2;
                    }
                    records(at, lookupCount, rule);
                    if (fits(rule)) out.rules.push_back(std::move(rule));
                }
            }
        } else if (format == 3) {
            ContextRule rule;
            std::size_t at = sub + 2;
            const auto coverages = [&](std::vector<std::uint16_t>& to) {
                const std::size_t count = m_t.u16(at);
                for (std::size_t j = 0; j < count; ++j)
                    to.push_back(m_r.addSet(m_r.coverage(m_t, sub + m_t.u16(at + 2 + j * 2))));
                at += 2 + count * 2;
            };
            std::size_t lookupCount = 0;
            if (!chained) {
                const std::size_t inputCount = m_t.u16(at);
                lookupCount = m_t.u16(at + 2);
                for (std::size_t j = 0; j < inputCount; ++j)
                    rule.input.push_back(m_r.addSet(m_r.coverage(m_t, sub + m_t.u16(at + 4 + j * 2))));
                at += 4 + inputCount * 2;
            } else {
                coverages(rule.backtrack);
                coverages(rule.input);
                coverages(rule.lookahead);
                lookupCount = m_t.u16(at);
                at += 2;
            }
            if (rule.input.empty()) return;
            records(at, lookupCount, rule);
            if (fits(rule)) out.rules.push_back(std::move(rule));
        } else {
            throw Bad(std::format("a context subtable has format {}", format));
        }
    }

    // Mark attachment arrays.
    void markArray(std::size_t at, std::size_t classCount, Subtable& out) {
        const std::vector<GlyphId> marks = m_r.coverage(m_t, m_markCoverage);
        const std::size_t count = m_t.u16(at);
        std::map<GlyphId, project::MarkGlyph> sorted;
        for (std::size_t i = 0; i < count && i < marks.size(); ++i) {
            const std::size_t cls = m_t.u16(at + 2 + i * 4);
            const std::size_t anchorAt = m_t.u16(at + 4 + i * 4);
            if (cls >= classCount || anchorAt == 0) continue;
            project::MarkGlyph m;
            m.glyph = marks[i];
            m.cls = static_cast<std::uint16_t>(cls);
            m.anchor = anchor(at + anchorAt);
            sorted.emplace(m.glyph, m);
        }
        for (const auto& [g, m] : sorted)
            out.marks.push_back(m);
    }

    bool readSubtable(std::size_t type, std::size_t sub, Subtable& out, std::set<std::size_t>& wanted) {
        const std::size_t format = m_t.u16(sub);
        if (!m_positioning) {
            switch (type) {
            case 1: {
                const std::vector<GlyphId> cover = m_r.coverage(m_t, sub + m_t.u16(sub + 2));
                std::map<GlyphId, GlyphId> map;
                if (format == 1) {
                    const int delta = m_t.s16(sub + 4);
                    for (GlyphId g : cover) {
                        const auto to = static_cast<std::size_t>((g + delta) & 0xFFFF);
                        if (to < m_r.glyphCount()) map.emplace(g, static_cast<GlyphId>(to));
                    }
                } else if (format == 2) {
                    const std::size_t count = m_t.u16(sub + 4);
                    for (std::size_t i = 0; i < count && i < cover.size(); ++i)
                        map.emplace(cover[i], m_r.glyph(m_t.u16(sub + 6 + i * 2)));
                } else {
                    throw Bad("a single substitution has an unknown format");
                }
                out.singles.assign(map.begin(), map.end());
                return true;
            }
            case 2:
            case 3: { // multiple; alternates take their first
                const std::vector<GlyphId> cover = m_r.coverage(m_t, sub + m_t.u16(sub + 2));
                const std::size_t count = m_t.u16(sub + 4);
                std::map<GlyphId, std::vector<GlyphId>> map;
                for (std::size_t i = 0; i < count && i < cover.size(); ++i) {
                    const std::size_t seq = sub + m_t.u16(sub + 6 + i * 2);
                    const std::size_t n = m_t.u16(seq);
                    std::vector<GlyphId> to;
                    for (std::size_t k = 0; k < n && k < kMaxRuleLength; ++k)
                        to.push_back(m_r.glyph(m_t.u16(seq + 2 + k * 2)));
                    if (type == 3) {
                        if (!to.empty()) map.emplace(cover[i], std::vector<GlyphId>{to.front()});
                    } else {
                        map.emplace(cover[i], std::move(to));
                    }
                }
                if (type == 3) {
                    for (const auto& [from, to] : map)
                        out.singles.emplace_back(from, to.front());
                } else {
                    out.sequences.assign(map.begin(), map.end());
                }
                return true;
            }
            case 4: {
                const std::vector<GlyphId> cover = m_r.coverage(m_t, sub + m_t.u16(sub + 2));
                const std::size_t count = m_t.u16(sub + 4);
                std::vector<std::pair<GlyphId, std::size_t>> order; // by first component, then the font's order
                for (std::size_t i = 0; i < count && i < cover.size(); ++i) {
                    const std::size_t set = sub + m_t.u16(sub + 6 + i * 2);
                    const std::size_t n = m_t.u16(set);
                    for (std::size_t k = 0; k < n; ++k) {
                        const std::size_t lig = set + m_t.u16(set + 2 + k * 2);
                        project::LigatureRule rule;
                        rule.glyph = m_r.glyph(m_t.u16(lig));
                        const std::size_t components = m_t.u16(lig + 2);
                        if (components == 0 || components > kMaxRuleLength) continue;
                        rule.components.push_back(cover[i]);
                        for (std::size_t c = 1; c < components; ++c)
                            rule.components.push_back(m_r.glyph(m_t.u16(lig + 4 + (c - 1) * 2)));
                        out.ligatures.push_back(std::move(rule));
                    }
                }
                std::stable_sort(out.ligatures.begin(), out.ligatures.end(),
                                 [](const project::LigatureRule& a, const project::LigatureRule& b) {
                                     return a.components.front() < b.components.front();
                                 });
                return true;
            }
            case 5: contextRules(sub, false, out, wanted); return true;
            case 6: contextRules(sub, true, out, wanted); return true;
            case 8: {
                if (format != 1) throw Bad("a reverse chaining substitution has an unknown format");
                const std::vector<GlyphId> cover = m_r.coverage(m_t, sub + m_t.u16(sub + 2));
                ContextRule rule;
                rule.input.push_back(m_r.addSet(cover));
                std::size_t at = sub + 4;
                for (auto* part : {&rule.backtrack, &rule.lookahead}) {
                    const std::size_t count = m_t.u16(at);
                    for (std::size_t j = 0; j < count; ++j)
                        part->push_back(m_r.addSet(m_r.coverage(m_t, sub + m_t.u16(at + 2 + j * 2))));
                    at += 2 + count * 2;
                }
                const std::size_t count = m_t.u16(at);
                std::map<GlyphId, GlyphId> map;
                for (std::size_t i = 0; i < count && i < cover.size(); ++i)
                    map.emplace(cover[i], m_r.glyph(m_t.u16(at + 2 + i * 2)));
                if (rule.backtrack.size() > kMaxRuleLength || rule.lookahead.size() > kMaxRuleLength) return false;
                out.rules.push_back(std::move(rule));
                out.singles.assign(map.begin(), map.end());
                return true;
            }
            default: return false;
            }
        }
        switch (type) {
        case 1: {
            const std::vector<GlyphId> cover = m_r.coverage(m_t, sub + m_t.u16(sub + 2));
            const std::size_t vf = m_t.u16(sub + 4);
            std::map<GlyphId, PositionValue> map;
            if (format != 1 && format != 2) throw Bad("a single positioning has an unknown format");
            for (std::size_t i = 0; i < cover.size(); ++i) {
                if (format == 2 && i >= m_t.u16(sub + 6)) break;
                const PositionValue v = format == 1 ? value(sub + 6, vf) : value(sub + 8 + i * valueSize(vf), vf);
                if (!v.empty()) map.emplace(cover[i], v);
            }
            out.values.assign(map.begin(), map.end());
            return true;
        }
        case 2: {
            const std::vector<GlyphId> cover = m_r.coverage(m_t, sub + m_t.u16(sub + 2));
            const std::size_t vf1 = m_t.u16(sub + 4), vf2 = m_t.u16(sub + 6);
            const std::size_t size1 = valueSize(vf1), size2 = valueSize(vf2);
            out.skipSecond = vf2 != 0;
            if (format == 1) {
                const std::size_t setCount = m_t.u16(sub + 8);
                std::map<std::pair<GlyphId, GlyphId>, project::PairRule> map;
                for (std::size_t i = 0; i < setCount && i < cover.size(); ++i) {
                    const std::size_t set = sub + m_t.u16(sub + 10 + i * 2);
                    const std::size_t count = m_t.u16(set);
                    for (std::size_t k = 0; k < count; ++k) {
                        const std::size_t record = set + 2 + k * (2 + size1 + size2);
                        project::PairRule p;
                        p.first = cover[i];
                        p.second = m_r.glyph(m_t.u16(record));
                        p.a = value(record + 2, vf1);
                        p.b = value(record + 2 + size1, vf2);
                        map.emplace(std::pair{p.first, p.second}, p);
                    }
                }
                for (const auto& [key, p] : map)
                    out.pairs.push_back(p);
                return true;
            }
            if (format == 2) {
                project::PairClasses c;
                c.coverage = m_r.addSet(cover);
                c.firstClasses = m_r.classDef(m_t, sub + m_t.u16(sub + 8));
                c.secondClasses = m_r.classDef(m_t, sub + m_t.u16(sub + 10));
                const std::size_t c1 = m_t.u16(sub + 12), c2 = m_t.u16(sub + 14);
                if (c1 == 0 || c2 == 0 || c1 * c2 > (1u << 20)) throw Bad("pair classes are too many");
                c.firstCount = static_cast<std::uint16_t>(c1);
                c.secondCount = static_cast<std::uint16_t>(c2);
                // Classes past the counts would read outside the matrix.
                const auto clip = [](std::vector<ClassRange>& classes, std::size_t count) {
                    classes.erase(std::remove_if(classes.begin(), classes.end(),
                                                 [&](const ClassRange& r) { return r.cls >= count; }),
                                  classes.end());
                };
                clip(c.firstClasses, c1);
                clip(c.secondClasses, c2);
                c.values.reserve(c1 * c2 * 2);
                for (std::size_t i = 0; i < c1 * c2; ++i) {
                    const std::size_t record = sub + 16 + i * (size1 + size2);
                    c.values.push_back(value(record, vf1));
                    c.values.push_back(value(record + size1, vf2));
                }
                out.pairClasses.push_back(std::move(c));
                return true;
            }
            throw Bad("a pair positioning has an unknown format");
        }
        case 3: {
            const std::vector<GlyphId> cover = m_r.coverage(m_t, sub + m_t.u16(sub + 2));
            const std::size_t count = m_t.u16(sub + 4);
            std::map<GlyphId, project::CursiveGlyph> map;
            for (std::size_t i = 0; i < count && i < cover.size(); ++i) {
                project::CursiveGlyph c;
                c.glyph = cover[i];
                const std::size_t entry = m_t.u16(sub + 6 + i * 4), exit = m_t.u16(sub + 8 + i * 4);
                if (entry != 0) c.entry = anchor(sub + entry);
                if (exit != 0) c.exit = anchor(sub + exit);
                map.emplace(c.glyph, c);
            }
            for (const auto& [g, c] : map)
                out.cursive.push_back(c);
            return true;
        }
        case 4:
        case 6: {
            m_markCoverage = sub + m_t.u16(sub + 2);
            const std::vector<GlyphId> bases = m_r.coverage(m_t, sub + m_t.u16(sub + 4));
            const std::size_t classCount = m_t.u16(sub + 6);
            if (classCount == 0 || classCount > 1024) throw Bad("a mark attachment has no or too many classes");
            out.markClasses = static_cast<std::uint16_t>(classCount);
            markArray(sub + m_t.u16(sub + 8), classCount, out);
            const std::size_t array = sub + m_t.u16(sub + 10);
            const std::size_t count = m_t.u16(array);
            std::map<GlyphId, project::BaseGlyph> map;
            for (std::size_t i = 0; i < count && i < bases.size(); ++i) {
                project::BaseGlyph b;
                b.glyph = bases[i];
                for (std::size_t c = 0; c < classCount; ++c) {
                    const std::size_t a = m_t.u16(array + 2 + (i * classCount + c) * 2);
                    b.anchors.push_back(a != 0 ? anchor(array + a) : Anchor{});
                }
                map.emplace(b.glyph, std::move(b));
            }
            for (auto& [g, b] : map)
                out.bases.push_back(std::move(b));
            return true;
        }
        case 5: {
            m_markCoverage = sub + m_t.u16(sub + 2);
            const std::vector<GlyphId> ligatures = m_r.coverage(m_t, sub + m_t.u16(sub + 4));
            const std::size_t classCount = m_t.u16(sub + 6);
            if (classCount == 0 || classCount > 1024) throw Bad("a mark attachment has no or too many classes");
            out.markClasses = static_cast<std::uint16_t>(classCount);
            markArray(sub + m_t.u16(sub + 8), classCount, out);
            const std::size_t array = sub + m_t.u16(sub + 10);
            const std::size_t count = m_t.u16(array);
            std::map<GlyphId, project::BaseGlyph> map;
            for (std::size_t i = 0; i < count && i < ligatures.size(); ++i) {
                const std::size_t attach = array + m_t.u16(array + 2 + i * 2);
                const std::size_t components = m_t.u16(attach);
                if (components == 0 || components > 64) continue;
                project::BaseGlyph b;
                b.glyph = ligatures[i];
                b.components = static_cast<std::uint16_t>(components);
                for (std::size_t k = 0; k < components; ++k) {
                    for (std::size_t c = 0; c < classCount; ++c) {
                        const std::size_t a = m_t.u16(attach + 2 + (k * classCount + c) * 2);
                        b.anchors.push_back(a != 0 ? anchor(attach + a) : Anchor{});
                    }
                }
                map.emplace(b.glyph, std::move(b));
            }
            for (auto& [g, b] : map)
                out.bases.push_back(std::move(b));
            return true;
        }
        case 7: contextRules(sub, false, out, wanted); return true;
        case 8: contextRules(sub, true, out, wanted); return true;
        default: return false;
        }
    }

    const Table& m_t;
    Reader& m_r;
    bool m_positioning;
    const std::vector<std::uint16_t>& m_markSets;
    std::size_t m_markCoverage = 0;
};

// Reads one of GSUB and GPOS: its scripts' kept features and every lookup
// they use, numbered again in the font's order.
void readTable(std::span<const std::uint8_t> bytes, bool positioning, bool kerning, Reader& reader,
               const std::vector<std::uint16_t>& markSets) {
    const Table t(bytes);
    if (t.u16(0) != 1) throw Bad(std::format("it has version {}", t.u16(0)));
    RawFeatures features = readFeatures(t, positioning);
    std::set<std::size_t> wanted;
    for (project::ScriptFeatures& s : features.scripts) {
        if (!kerning) {
            s.features.erase(std::remove_if(s.features.begin(), s.features.end(),
                                            [](const project::FeatureLookups& f) { return f.tag == tag("kern"); }),
                             s.features.end());
        }
        for (const project::FeatureLookups& f : s.features)
            wanted.insert(f.lookups.begin(), f.lookups.end());
    }
    LookupReader lookups(t, reader, positioning, markSets);
    std::map<std::size_t, Lookup> read;
    while (!wanted.empty()) {
        const std::size_t index = *wanted.begin();
        wanted.erase(wanted.begin());
        if (read.contains(index)) continue;
        std::set<std::size_t> nested;
        read.emplace(index, lookups.read(index, nested));
        for (std::size_t n : nested) {
            if (!read.contains(n)) wanted.insert(n);
        }
        if (read.size() > 4096) throw Bad("it has more than 4096 lookups in use");
    }
    std::map<std::size_t, std::uint16_t> number;
    for (const auto& [index, lookup] : read)
        number.emplace(index, static_cast<std::uint16_t>(number.size()));
    auto& out = positioning ? reader.tables().positions : reader.tables().substitutions;
    for (auto& [index, lookup] : read) {
        for (Subtable& s : lookup.subtables) {
            for (ContextRule& r : s.rules) {
                std::vector<project::NestedLookup> kept;
                for (project::NestedLookup n : r.lookups) {
                    const auto it = number.find(n.lookup);
                    if (it == number.end()) continue;
                    n.lookup = it->second;
                    kept.push_back(n);
                }
                r.lookups = std::move(kept);
            }
        }
        out.push_back(std::move(lookup));
    }
    auto& scripts = positioning ? reader.tables().positionScripts : reader.tables().substitutionScripts;
    for (project::ScriptFeatures& s : features.scripts) {
        for (project::FeatureLookups& f : s.features) {
            for (std::uint16_t& l : f.lookups)
                l = number.at(l);
        }
        s.features.erase(std::remove_if(s.features.begin(), s.features.end(),
                                        [](const project::FeatureLookups& f) { return f.lookups.empty(); }),
                         s.features.end());
        if (!s.features.empty()) scripts.push_back(std::move(s));
    }
}

} // namespace

FontLayout readLayout(std::span<const std::uint8_t> gdef, std::span<const std::uint8_t> gsub,
                      std::span<const std::uint8_t> gpos, std::size_t glyphCount, bool kerning) {
    FontLayout out;
    out.kinds.assign(glyphCount, project::GlyphKind::Unknown);
    out.markClasses.assign(glyphCount, 0);
    Reader reader(glyphCount, out.tables);
    std::vector<std::uint16_t> markSets;
    if (!gdef.empty()) {
        try {
            const Table t(gdef);
            const std::size_t minor = t.u16(2);
            if (const std::size_t classes = t.u16(4); classes != 0) {
                for (const ClassRange& r : reader.classDef(t, classes)) {
                    for (std::size_t g = r.first; g <= r.last; ++g) {
                        if (r.cls <= 4) out.kinds[g] = static_cast<project::GlyphKind>(r.cls);
                    }
                }
                out.hasGlyphClasses = true;
            }
            if (const std::size_t marks = t.u16(10); marks != 0) {
                for (const ClassRange& r : reader.classDef(t, marks)) {
                    for (std::size_t g = r.first; g <= r.last; ++g)
                        out.markClasses[g] = static_cast<std::uint8_t>(std::min<std::size_t>(r.cls, 255));
                }
            }
            if (minor >= 2) {
                if (const std::size_t setsAt = t.u16(12); setsAt != 0 && t.u16(setsAt) == 1) {
                    const std::size_t count = t.u16(setsAt + 2);
                    for (std::size_t i = 0; i < count; ++i)
                        markSets.push_back(reader.addSet(reader.coverage(t, setsAt + t.u32(setsAt + 4 + i * 4))));
                }
            }
        } catch (const Bad& e) {
            out.warnings.push_back(std::format("The font's glyph classes (GDEF) could not be read: {}", e.what()));
            out.hasGlyphClasses = false;
            std::fill(out.kinds.begin(), out.kinds.end(), project::GlyphKind::Unknown);
            std::fill(out.markClasses.begin(), out.markClasses.end(), 0);
            markSets.clear();
        }
    }
    const auto attempt = [&](std::span<const std::uint8_t> bytes, bool positioning, const char* name) {
        if (bytes.empty()) return;
        const std::size_t sets = out.tables.sets.size();
        auto& lookups = positioning ? out.tables.positions : out.tables.substitutions;
        auto& scripts = positioning ? out.tables.positionScripts : out.tables.substitutionScripts;
        try {
            readTable(bytes, positioning, kerning, reader, markSets);
        } catch (const Bad& e) {
            lookups.clear();
            scripts.clear();
            reader.keepSets(sets);
            out.warnings.push_back(std::format("The font's rules for {} could not be read: {}", name, e.what()));
        }
    };
    attempt(gsub, false, "joining letters and ligatures (GSUB)");
    attempt(gpos, true, "kerning and marks (GPOS)");
    return out;
}

} // namespace px::fontbake::layout

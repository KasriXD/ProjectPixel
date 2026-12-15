// The Universal Shaping Engine (Sinhala, Balinese, Javanese, Tibetan and some
// sixty more scripts, and the Indic scripts' "version 3" rules) and the Thai
// and Lao shaper: ports of HarfBuzz 8.3's hb-ot-shaper-use.cc and
// hb-ot-shaper-thai.cc.

#include "ShaperInternal.hpp"
#include "Syllables.hpp"

#include <algorithm>
#include <string_view>

namespace px::text::detail {
namespace {

constexpr std::uint64_t flag64(unsigned x) { return x < 64 ? std::uint64_t{1} << x : 0u; }

// --- the Universal Shaping Engine ------------------------------------------------------------

namespace use {
// Categories (HarfBuzz's USE(x)).
enum : std::uint8_t {
    O = 0,
    B = 1,
    CGJ = 6,
    H = 12,
    ZWNJ = 14,
    R = 18,
    VPre = 22,
    VMPre = 23,
    FAbv = 24,
    FBlw = 25,
    FPst = 26,
    MAbv = 27,
    MBlw = 28,
    MPst = 29,
    MPre = 30,
    VAbv = 33,
    VBlw = 34,
    VPst = 35,
    VMAbv = 37,
    VMBlw = 38,
    VMPst = 39,
    IS = 44,
    FMAbv = 45,
    FMBlw = 46,
    FMPst = 47,
    HVM = 53,
};
// Syllable kinds, in the grammar's order.
enum : std::uint8_t {
    ViramaTerminated,
    SakotTerminated,
    Standard,
    NumberJoinerTerminated,
    Numeral,
    SymbolCluster,
    Hieroglyph,
    BrokenCluster,
    NonCluster,
};
enum JoiningForm { Isol, Init, Medi, Fina, NoForm };

constexpr std::uint64_t kPostBase = flag64(FAbv) | flag64(FBlw) | flag64(FPst) | flag64(FMAbv) | flag64(FMBlw) |
                                    flag64(FMPst) | flag64(MAbv) | flag64(MBlw) | flag64(MPst) | flag64(MPre) |
                                    flag64(VAbv) | flag64(VBlw) | flag64(VPst) | flag64(VPre) | flag64(VMAbv) |
                                    flag64(VMBlw) | flag64(VMPst) | flag64(VMPre);

bool isHalant(const Item& it) { return (it.category == H || it.category == HVM || it.category == IS) && !it.ligated; }

bool hasArabicJoining(std::string_view code) {
    for (std::string_view s :
         {"Adlm", "Arab", "Chrs", "Rohg", "Mand", "Mani", "Mong", "Nkoo", "Ougr", "Phag", "Phlp", "Sogd", "Syrc"}) {
        if (s == code) return true;
    }
    return false;
}
} // namespace use

class UseShaper : public ScriptShaper {
public:
    explicit UseShaper(Script script) : m_script(scriptCode(script)), m_arabic(use::hasArabicJoining(m_script)) {}

    [[nodiscard]] bool hasCollectFeatures() const override { return true; }
    void collectFeatures(Planner& p) override {
        constexpr std::uint32_t syllable = kFeatureManualZwj | kFeaturePerSyllable;
        p.addGsubPause([this](Run& run) { setupSyllables(run); });
        // Default glyph pre-processing group
        p.enableFeature(tag("locl"), kFeaturePerSyllable);
        p.enableFeature(tag("ccmp"), kFeaturePerSyllable);
        p.enableFeature(tag("nukt"), kFeaturePerSyllable);
        p.enableFeature(tag("akhn"), syllable);
        // Reordering group
        p.addGsubPause([](Run& run) { clearSubstitutionFlags(run); });
        p.addFeature(tag("rphf"), syllable);
        p.addGsubPause([this](Run& run) { recordRphf(run); });
        p.addGsubPause([](Run& run) { clearSubstitutionFlags(run); });
        p.enableFeature(tag("pref"), syllable);
        p.addGsubPause([](Run& run) { recordPref(run); });
        // Orthographic unit shaping group
        for (std::uint32_t f :
             {tag("rkrf"), tag("abvf"), tag("blwf"), tag("half"), tag("pstf"), tag("vatu"), tag("cjct")})
            p.enableFeature(f, syllable);
        p.addGsubPause([](Run& run) { reorder(run); });
        p.addGsubPause([](Run& run) { clearSyllables(run); });
        // Topographical features
        for (std::uint32_t f : kTopographical)
            p.addFeature(f);
        p.addGsubPause(nullptr);
        // Standard typographic presentation
        for (std::uint32_t f : {tag("abvs"), tag("blws"), tag("haln"), tag("pres"), tag("psts")})
            p.enableFeature(f, kFeatureManualZwj);
    }
    void planned(const Map& map, const OutlineFont&, Script) override {
        m_rphfMask = map.oneMask(tag("rphf"));
        if (m_arabic) m_formMasks = arabicFormMasks(map);
        std::uint32_t all = 0;
        for (int i = 0; i < 4; ++i) {
            m_topographical[i] = map.oneMask(kTopographical[i]);
            if (m_topographical[i] == map.globalMask) m_topographical[i] = 0;
            all |= m_topographical[i];
        }
        m_allTopographical = all;
    }
    void preprocessText(Run& run) override { preprocessVowelConstraints(run); }
    bool compose(Run& run, char32_t a, char32_t b, char32_t& ab) override {
        const Category c = category(a);
        if (c == Category::Mn || c == Category::Mc || c == Category::Me) return false;
        return ScriptShaper::compose(run, a, b, ab);
    }
    void setupMasks(Run& run) override {
        if (m_arabic) {
            arabicJoining(run);
            if (m_script == "Mong") {
                for (std::size_t i = 1; i < run.items.size(); ++i) {
                    const char32_t c = run.items[i].codepoint;
                    if ((c >= 0x180B && c <= 0x180D) || c == 0x180F) run.items[i].action = run.items[i - 1].action;
                }
            }
            for (Item& it : run.items)
                it.mask |= m_formMasks[std::min<std::size_t>(it.action, 7)];
        }
        for (Item& it : run.items)
            it.category = shapingCategories(it.codepoint).use;
    }
    [[nodiscard]] Normalization normalization() const override {
        return Normalization::ComposedDiacriticsNoShortCircuit;
    }
    [[nodiscard]] ZeroWidthMarks zeroWidthMarks() const override { return ZeroWidthMarks::ByGdefEarly; }
    [[nodiscard]] bool fallbackPosition() const override { return false; }

private:
    static constexpr std::uint32_t kTopographical[4] = {tag("isol"), tag("init"), tag("medi"), tag("fina")};
    std::string_view m_script;
    bool m_arabic = false;
    std::uint32_t m_rphfMask = 0;
    std::array<std::uint32_t, 8> m_formMasks{};
    std::uint32_t m_topographical[4] = {};
    std::uint32_t m_allTopographical = 0;

    void setupSyllables(Run& run) const {
        using namespace use;
        std::vector<Item>& info = run.items;
        // The grammar does not see CGJ, nor a ZWNJ before a mark (find_syllables_use).
        const auto seen = [](const Item& it) { return it.category != CGJ; };
        std::vector<std::size_t> kept;
        std::vector<std::uint8_t> categories;
        for (std::size_t i = 0; i < info.size(); ++i) {
            if (!seen(info[i])) continue;
            if (info[i].category == ZWNJ) {
                bool beforeMark = false;
                for (std::size_t j = i + 1; j < info.size(); ++j) {
                    if (seen(info[j])) {
                        beforeMark = isUnicodeMark(info[j]);
                        break;
                    }
                }
                if (beforeMark) continue;
            }
            kept.push_back(i);
            categories.push_back(info[i].category);
        }
        std::vector<std::uint8_t> syllables(categories.size());
        findSyllables(Grammar::Use, categories, syllables);
        for (Item& it : info)
            it.syllable = 0;
        // Each syllable runs to the next one's first letter (the letters not seen go with the one before them).
        for (std::size_t k = 0; k < kept.size(); ++k) {
            const std::size_t to = k + 1 < kept.size() ? kept[k + 1] : info.size();
            for (std::size_t i = kept[k]; i < to; ++i)
                info[i].syllable = syllables[k];
        }

        // The reph: the first letter (a repha) or up to three.
        if (m_rphfMask != 0) {
            for (std::size_t start = 0; start < info.size();) {
                const std::size_t end = run.nextSyllable(start);
                const std::size_t limit = info[start].category == R ? 1 : std::min<std::size_t>(3, end - start);
                for (std::size_t i = start; i < start + limit; ++i)
                    info[i].mask |= m_rphfMask;
                start = end;
            }
        }

        // Joining forms by syllable, for scripts without Arabic joining.
        if (m_arabic || m_allTopographical == 0) return;
        const std::uint32_t other = ~m_allTopographical;
        std::size_t lastStart = 0;
        JoiningForm lastForm = NoForm;
        for (std::size_t start = 0; start < info.size();) {
            const std::size_t end = run.nextSyllable(start);
            switch (info[start].syllable & 0x0F) {
            case Hieroglyph:
            case NonCluster: lastForm = NoForm; break;
            default: {
                const bool join = lastForm == Fina || lastForm == Isol;
                if (join) {
                    lastForm = lastForm == Fina ? Medi : Init;
                    for (std::size_t i = lastStart; i < start; ++i)
                        info[i].mask = (info[i].mask & other) | m_topographical[lastForm];
                }
                lastForm = join ? Fina : Isol;
                for (std::size_t i = start; i < end; ++i)
                    info[i].mask = (info[i].mask & other) | m_topographical[lastForm];
                break;
            }
            }
            lastStart = start;
            start = end;
        }
    }

    // A letter the reph feature changed is the repha.
    void recordRphf(Run& run) const {
        if (m_rphfMask == 0) return;
        std::vector<Item>& info = run.items;
        for (std::size_t start = 0; start < info.size();) {
            const std::size_t end = run.nextSyllable(start);
            for (std::size_t i = start; i < end && (info[i].mask & m_rphfMask) != 0; ++i) {
                if (info[i].substituted) {
                    info[i].category = use::R;
                    break;
                }
            }
            start = end;
        }
    }
    // A letter the pre-base form feature changed goes before the base.
    static void recordPref(Run& run) {
        std::vector<Item>& info = run.items;
        for (std::size_t start = 0; start < info.size();) {
            const std::size_t end = run.nextSyllable(start);
            for (std::size_t i = start; i < end; ++i) {
                if (info[i].substituted) {
                    info[i].category = use::VPre;
                    break;
                }
            }
            start = end;
        }
    }

    static void reorder(Run& run) {
        run.insertDottedCircles(use::BrokenCluster, use::B, use::R, -1);
        for (std::size_t start = 0; start < run.items.size();) {
            const std::size_t end = run.nextSyllable(start);
            reorderSyllable(run, start, end);
            start = end;
        }
    }

    static void reorderSyllable(Run& run, std::size_t start, std::size_t end) {
        using namespace use;
        std::vector<Item>& info = run.items;
        switch (info[start].syllable & 0x0F) {
        case ViramaTerminated:
        case SakotTerminated:
        case Standard:
        case SymbolCluster:
        case BrokenCluster: break;
        default: return;
        }
        // The repha moves to before the first post-base letter (or to the end).
        if (info[start].category == R && end - start > 1) {
            for (std::size_t i = start + 1; i < end; ++i) {
                const bool postBase = (flag64(info[i].category) & kPostBase) != 0 || isHalant(info[i]);
                if (postBase || i == end - 1) {
                    if (postBase) --i;
                    run.mergeClusters(start, i + 1);
                    const Item t = info[start];
                    std::move(info.begin() + static_cast<std::ptrdiff_t>(start + 1),
                              info.begin() + static_cast<std::ptrdiff_t>(i + 1),
                              info.begin() + static_cast<std::ptrdiff_t>(start));
                    info[i] = t;
                    break;
                }
            }
        }
        // Pre-base vowels and marks move to after the last halant before them.
        std::size_t j = start;
        for (std::size_t i = start; i < end; ++i) {
            const std::uint64_t f = flag64(info[i].category);
            if (isHalant(info[i])) {
                j = i + 1;
            } else if ((f & (flag64(VPre) | flag64(VMPre))) != 0 && info[i].ligComp == 0 && j < i) {
                run.mergeClusters(j, i + 1);
                const Item t = info[i];
                std::move_backward(info.begin() + static_cast<std::ptrdiff_t>(j),
                                   info.begin() + static_cast<std::ptrdiff_t>(i),
                                   info.begin() + static_cast<std::ptrdiff_t>(i + 1));
                info[j] = t;
            }
        }
    }
};

// --- Thai and Lao ----------------------------------------------------------------------------

namespace thai {
enum ConsonantType { NC, AC, RC, DC, NotConsonant };
ConsonantType consonantType(char32_t u) {
    if (u == 0x0E1B || u == 0x0E1D || u == 0x0E1F) return AC;
    if (u == 0x0E0D || u == 0x0E10) return RC;
    if (u == 0x0E0E || u == 0x0E0F) return DC;
    if (u >= 0x0E01 && u <= 0x0E2E) return NC;
    return NotConsonant;
}
enum MarkType { AV, BV, T, NotMark };
MarkType markType(char32_t u) {
    if (u == 0x0E31 || (u >= 0x0E34 && u <= 0x0E37) || u == 0x0E47 || (u >= 0x0E4D && u <= 0x0E4E)) return AV;
    if (u >= 0x0E38 && u <= 0x0E3A) return BV;
    if (u >= 0x0E48 && u <= 0x0E4C) return T;
    return NotMark;
}
enum Action { NOP, SD, SL, SDL, RD };
struct PuaMapping {
    char32_t u, windows, mac;
};
constexpr PuaMapping kSD[] = {{0x0E48, 0xF70A, 0xF88B}, {0x0E49, 0xF70B, 0xF88E}, {0x0E4A, 0xF70C, 0xF891},
                              {0x0E4B, 0xF70D, 0xF894}, {0x0E4C, 0xF70E, 0xF897}, {0x0E38, 0xF718, 0xF89B},
                              {0x0E39, 0xF719, 0xF89C}, {0x0E3A, 0xF71A, 0xF89D}};
constexpr PuaMapping kSDL[] = {{0x0E48, 0xF705, 0xF88C},
                               {0x0E49, 0xF706, 0xF88F},
                               {0x0E4A, 0xF707, 0xF892},
                               {0x0E4B, 0xF708, 0xF895},
                               {0x0E4C, 0xF709, 0xF898}};
constexpr PuaMapping kSL[] = {{0x0E48, 0xF713, 0xF88A}, {0x0E49, 0xF714, 0xF88D}, {0x0E4A, 0xF715, 0xF890},
                              {0x0E4B, 0xF716, 0xF893}, {0x0E4C, 0xF717, 0xF896}, {0x0E31, 0xF710, 0xF884},
                              {0x0E34, 0xF701, 0xF885}, {0x0E35, 0xF702, 0xF886}, {0x0E36, 0xF703, 0xF887},
                              {0x0E37, 0xF704, 0xF888}, {0x0E47, 0xF712, 0xF889}, {0x0E4D, 0xF711, 0xF899}};
constexpr PuaMapping kRD[] = {{0x0E0D, 0xF70F, 0xF89A}, {0x0E10, 0xF700, 0xF89E}};

// The old Windows or Mac private-use letters for a mark moved down or left
// (or a letter without its descender), if the font has them.
char32_t puaShape(char32_t u, Action action, const OutlineFont& font) {
    std::span<const PuaMapping> table;
    switch (action) {
    case NOP: return u;
    case SD: table = kSD; break;
    case SDL: table = kSDL; break;
    case SL: table = kSL; break;
    case RD: table = kRD; break;
    }
    for (const PuaMapping& m : table) {
        if (m.u != u) continue;
        if (font.glyphOf(m.windows) >= 0) return m.windows;
        if (font.glyphOf(m.mac) >= 0) return m.mac;
        break;
    }
    return u;
}

enum AboveState { T0, T1, T2, T3 };
constexpr AboveState kAboveStart[] = {T0, T1, T0, T0, T3};
struct AboveEdge {
    Action action;
    AboveState next;
};
constexpr AboveEdge kAbove[4][3] = {
    {{NOP, T3}, {NOP, T0}, {SD, T3}},
    {{SL, T2}, {NOP, T1}, {SDL, T2}},
    {{NOP, T3}, {NOP, T2}, {SL, T3}},
    {{NOP, T3}, {NOP, T3}, {NOP, T3}},
};
enum BelowState { B0, B1, B2 };
constexpr BelowState kBelowStart[] = {B0, B0, B1, B2, B2};
struct BelowEdge {
    Action action;
    BelowState next;
};
constexpr BelowEdge kBelow[3][3] = {
    {{NOP, B0}, {NOP, B2}, {NOP, B0}},
    {{NOP, B1}, {RD, B2}, {NOP, B1}},
    {{NOP, B2}, {SD, B2}, {NOP, B2}},
};

bool isSaraAm(char32_t c) { return (c & ~char32_t{0x80}) == 0x0E33; }
bool isAboveBaseMark(char32_t c) {
    const char32_t x = c & ~char32_t{0x80};
    return (x >= 0x0E34 && x <= 0x0E37) || (x >= 0x0E47 && x <= 0x0E4E) || x == 0x0E31 || x == 0x0E3B;
}
} // namespace thai

class ThaiShaper : public ScriptShaper {
public:
    explicit ThaiShaper(Script script) : m_thai(scriptCode(script) == "Thai") {}
    void preprocessText(Run& run) override {
        // Sara Am is the nikhahit mark and sara aa: split, the mark moved before
        // the above-base marks it follows (fonts have no rules for it).
        std::vector<Item>& items = run.items;
        std::vector<Item> out;
        out.reserve(items.size() + 4);
        for (std::size_t idx = 0; idx < items.size();) {
            const char32_t u = items[idx].codepoint;
            if (!thai::isSaraAm(u)) {
                out.push_back(items[idx++]);
                continue;
            }
            Item nikhahit = items[idx];
            nikhahit.codepoint = u - 0x0E33 + 0x0E4D;
            nikhahit.continuation = true;
            nikhahit.gc = Category::Mn;
            out.push_back(nikhahit);
            Item aa = items[idx++];
            aa.codepoint = u - 1;
            out.push_back(aa);
            const std::size_t end = out.size();
            std::size_t start = end - 2;
            while (start > 0 && thai::isAboveBaseMark(out[start - 1].codepoint))
                --start;
            if (start + 2 < end) {
                mergeOutClusters(out, items, idx, start, end);
                const Item t = out[end - 2];
                std::move_backward(out.begin() + static_cast<std::ptrdiff_t>(start),
                                   out.begin() + static_cast<std::ptrdiff_t>(end - 2),
                                   out.begin() + static_cast<std::ptrdiff_t>(end - 1));
                out[start] = t;
            } else if (start > 0) {
                mergeOutClusters(out, items, idx, start - 1, end); // one cluster with the letter before
            }
        }
        items = std::move(out);
        // Fonts without Thai rules may have the old private-use letters instead.
        if (m_thai && run.map.chosenScript[0] != tag("thai")) puaShaping(run);
    }
    [[nodiscard]] ZeroWidthMarks zeroWidthMarks() const override { return ZeroWidthMarks::ByGdefLate; }
    [[nodiscard]] bool fallbackPosition() const override { return false; }

private:
    bool m_thai = false;

    // hb_buffer_t::merge_out_clusters, with `rest` the letters not yet looked at from `idx`.
    static void mergeOutClusters(std::vector<Item>& out, std::vector<Item>& rest, std::size_t idx, std::size_t start,
                                 std::size_t end) {
        if (end - start < 2) return;
        std::uint32_t cluster = out[start].cluster;
        for (std::size_t i = start + 1; i < end; ++i)
            cluster = std::min(cluster, out[i].cluster);
        while (start > 0 && out[start - 1].cluster == out[start].cluster)
            --start;
        while (end < out.size() && out[end - 1].cluster == out[end].cluster)
            ++end;
        if (end == out.size()) {
            for (std::size_t i = idx; i < rest.size() && rest[i].cluster == out[end - 1].cluster; ++i)
                rest[i].cluster = cluster;
        }
        for (std::size_t i = start; i < end; ++i)
            out[i].cluster = cluster;
    }

    static void puaShaping(Run& run) {
        using namespace thai;
        std::vector<Item>& info = run.items;
        AboveState above = kAboveStart[NotConsonant];
        BelowState below = kBelowStart[NotConsonant];
        std::size_t base = 0;
        for (std::size_t i = 0; i < info.size(); ++i) {
            const MarkType mt = markType(info[i].codepoint);
            if (mt == NotMark) {
                const ConsonantType ct = consonantType(info[i].codepoint);
                above = kAboveStart[ct];
                below = kBelowStart[ct];
                base = i;
                continue;
            }
            const AboveEdge& ae = kAbove[above][mt];
            const BelowEdge& be = kBelow[below][mt];
            above = ae.next;
            below = be.next;
            const Action action = ae.action != NOP ? ae.action : be.action;
            if (action == RD) {
                info[base].codepoint = puaShape(info[base].codepoint, action, run.font);
            } else {
                info[i].codepoint = puaShape(info[i].codepoint, action, run.font);
            }
        }
    }
};

} // namespace

std::unique_ptr<ScriptShaper> makeUseShaper(Script script) { return std::make_unique<UseShaper>(script); }
std::unique_ptr<ScriptShaper> makeThaiShaper(Script script) { return std::make_unique<ThaiShaper>(script); }

} // namespace px::text::detail

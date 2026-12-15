// The Indic shaper: Devanagari, Bengali, Gurmukhi, Gujarati, Oriya, Tamil,
// Telugu, Kannada and Malayalam with their "version 2" OpenType rules (and the
// old ones). A port of HarfBuzz 8.3's hb-ot-shaper-indic.cc, step for step, so
// a syllable's letters move where HarfBuzz (and so every browser) moves them:
// syllables found, the reph and pre-base matras reordered around the base
// consonant, each feature told which letters it may change.

#include "ShaperInternal.hpp"
#include "Syllables.hpp"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace px::text::detail {
namespace {

// Categories (HarfBuzz's I_Cat) and positions (POS_*).
enum : std::uint8_t {
    X = 0,
    C = 1,
    V = 2,
    N = 3,
    H = 4,
    ZWNJ = 5,
    ZWJ = 6,
    M = 7,
    SM = 8,
    A = 9,
    PLACEHOLDER = 10,
    DOTTEDCIRCLE = 11,
    RS = 12,
    MPst = 13,
    Repha = 14,
    Ra = 15,
    CM = 16,
    Symbol = 17,
    CS = 18,
};
enum : std::uint8_t {
    PosStart = 0,
    PosRaToBecomeReph = 1,
    PosPreM = 2,
    PosPreC = 3,
    PosBaseC = 4,
    PosAfterMain = 5,
    PosAboveC = 6,
    PosBeforeSub = 7,
    PosBelowC = 8,
    PosAfterSub = 9,
    PosBeforePost = 10,
    PosPostC = 11,
    PosAfterPost = 12,
    PosSmvd = 13,
    PosEnd = 14,
};
// Syllable kinds, in the grammar's order.
enum : std::uint8_t { ConsonantSyllable, VowelSyllable, StandaloneCluster, SymbolCluster, BrokenCluster, NonIndic };

constexpr std::uint32_t flag(unsigned x) { return x < 32 ? 1u << x : 0u; }
constexpr std::uint32_t kJoinerFlags = flag(ZWJ) | flag(ZWNJ);
constexpr std::uint32_t kConsonantFlags =
    flag(C) | flag(CS) | flag(Ra) | flag(CM) | flag(V) | flag(PLACEHOLDER) | flag(DOTTEDCIRCLE);

bool isOneOf(const Item& it, std::uint32_t flags) {
    if (it.ligated) return false; // if it ligated, all bets are off
    return (flag(it.category) & flags) != 0;
}
bool isConsonant(const Item& it) { return isOneOf(it, kConsonantFlags); }
bool isJoiner(const Item& it) { return isOneOf(it, kJoinerFlags); }
bool isHalant(const Item& it) { return isOneOf(it, flag(H)); }

enum class RephMode { Implicit, Explicit, LogRepha };
enum class BlwfMode { PreAndPost, PostOnly };

struct Config {
    std::string_view script;
    bool hasOldSpec = false;
    char32_t virama = 0;
    std::uint8_t rephPos = PosBeforePost;
    RephMode rephMode = RephMode::Implicit;
    BlwfMode blwfMode = BlwfMode::PreAndPost;
};

constexpr Config kConfigs[] = {
    {"", false, 0, PosBeforePost, RephMode::Implicit, BlwfMode::PreAndPost},
    {"Deva", true, 0x094D, PosBeforePost, RephMode::Implicit, BlwfMode::PreAndPost},
    {"Beng", true, 0x09CD, PosAfterSub, RephMode::Implicit, BlwfMode::PreAndPost},
    {"Guru", true, 0x0A4D, PosBeforeSub, RephMode::Implicit, BlwfMode::PreAndPost},
    {"Gujr", true, 0x0ACD, PosBeforePost, RephMode::Implicit, BlwfMode::PreAndPost},
    {"Orya", true, 0x0B4D, PosAfterMain, RephMode::Implicit, BlwfMode::PreAndPost},
    {"Taml", true, 0x0BCD, PosAfterPost, RephMode::Implicit, BlwfMode::PreAndPost},
    {"Telu", true, 0x0C4D, PosAfterPost, RephMode::Explicit, BlwfMode::PostOnly},
    {"Knda", true, 0x0CCD, PosAfterPost, RephMode::Implicit, BlwfMode::PostOnly},
    {"Mlym", true, 0x0D4D, PosAfterMain, RephMode::LogRepha, BlwfMode::PreAndPost},
};

struct IndicFeature {
    std::uint32_t tag;
    std::uint32_t flags;
};
constexpr std::uint32_t kGlobalJoiners = kFeatureGlobalManualJoiners | kFeaturePerSyllable;
constexpr std::uint32_t kJoiners = kFeatureManualJoiners | kFeaturePerSyllable;
constexpr IndicFeature kFeatures[] = {
    {tag("nukt"), kGlobalJoiners},
    {tag("akhn"), kGlobalJoiners},
    {tag("rphf"), kJoiners},
    {tag("rkrf"), kGlobalJoiners},
    {tag("pref"), kJoiners},
    {tag("blwf"), kJoiners},
    {tag("abvf"), kJoiners},
    {tag("half"), kJoiners},
    {tag("pstf"), kJoiners},
    {tag("vatu"), kGlobalJoiners},
    {tag("cjct"), kGlobalJoiners},
    // after the final reordering
    {tag("init"), kJoiners},
    {tag("pres"), kGlobalJoiners},
    {tag("abvs"), kGlobalJoiners},
    {tag("blws"), kGlobalJoiners},
    {tag("psts"), kGlobalJoiners},
    {tag("haln"), kGlobalJoiners},
};
enum { Nukt, Akhn, Rphf, Rkrf, Pref, Blwf, Abvf, Half, Pstf, Vatu, Cjct, Init, Pres, Abvs, Blws, Psts, Haln, Count };
constexpr int kBasicFeatures = Init;

class IndicShaper : public ScriptShaper {
public:
    explicit IndicShaper(Script script) : m_script(scriptCode(script)) {
        m_config = &kConfigs[0];
        for (const Config& c : kConfigs) {
            if (!c.script.empty() && c.script == m_script) m_config = &c;
        }
    }

    [[nodiscard]] bool hasCollectFeatures() const override { return true; }
    void collectFeatures(Planner& p) override {
        p.addGsubPause([](Run& run) { findRunSyllables(run, Grammar::Indic); });
        p.enableFeature(tag("locl"), kFeaturePerSyllable);
        p.enableFeature(tag("ccmp"), kFeaturePerSyllable);
        p.addGsubPause([this](Run& run) { initialReordering(run); });
        int i = 0;
        for (; i < kBasicFeatures; ++i) {
            p.addFeature(kFeatures[i].tag, kFeatures[i].flags);
            p.addGsubPause(nullptr);
        }
        p.addGsubPause([this](Run& run) { finalReordering(run); });
        for (; i < Count; ++i)
            p.addFeature(kFeatures[i].tag, kFeatures[i].flags);
    }
    void overrideFeatures(Planner& p) override {
        p.disableFeature(tag("liga"));
        p.addGsubPause([](Run& run) { clearSyllables(run); });
    }
    void planned(const Map& map, const OutlineFont& font, Script) override {
        m_oldSpec = m_config->hasOldSpec && (map.chosenScript[0] & 0xFF) != '2';
        // Bengali's new rules don't look around; Malayalam's (old and new) do (HarfBuzz's heuristic).
        const bool zeroContext = !m_oldSpec && m_script != "Mlym";
        m_rphf = WouldSubstitute(map, tag("rphf"), zeroContext);
        m_pref = WouldSubstitute(map, tag("pref"), zeroContext);
        m_blwf = WouldSubstitute(map, tag("blwf"), zeroContext);
        m_pstf = WouldSubstitute(map, tag("pstf"), zeroContext);
        m_vatu = WouldSubstitute(map, tag("vatu"), zeroContext);
        for (int i = 0; i < Count; ++i)
            m_masks[i] = (kFeatures[i].flags & kFeatureGlobal) != 0 ? 0 : map.oneMask(kFeatures[i].tag);
        m_virama = 0;
        if (m_config->virama != 0) {
            const int g = font.glyphOf(m_config->virama);
            if (g > 0) m_virama = static_cast<GlyphId>(g);
        }
    }
    void preprocessText(Run& run) override { preprocessVowelConstraints(run); }
    bool decompose(Run& run, char32_t ab, char32_t& a, char32_t& b) override {
        switch (ab) {
        case 0x0931: // Devanagari rra
        case 0x09DC: // Bengali rra
        case 0x09DD: // Bengali rha
        case 0x0B94: // Tamil au
            return false;
        default: return ScriptShaper::decompose(run, ab, a, b);
        }
    }
    bool compose(Run& run, char32_t a, char32_t b, char32_t& ab) override {
        const Category c = category(a);
        if (c == Category::Mn || c == Category::Mc || c == Category::Me) return false;
        if (a == 0x09AF && b == 0x09BC) {
            ab = 0x09DF;
            return true;
        }
        return ScriptShaper::compose(run, a, b, ab);
    }
    void setupMasks(Run& run) override {
        for (Item& it : run.items) {
            const ShapingCategories s = shapingCategories(it.codepoint);
            it.category = s.indic;
            it.position = s.position;
        }
    }
    [[nodiscard]] Normalization normalization() const override {
        return Normalization::ComposedDiacriticsNoShortCircuit;
    }
    [[nodiscard]] ZeroWidthMarks zeroWidthMarks() const override { return ZeroWidthMarks::None; }
    [[nodiscard]] bool fallbackPosition() const override { return false; }

private:
    std::string_view m_script;
    const Config* m_config = nullptr;
    bool m_oldSpec = false;
    GlyphId m_virama = 0; // 0: the font has none
    WouldSubstitute m_rphf, m_pref, m_blwf, m_pstf, m_vatu;
    std::uint32_t m_masks[Count] = {};

    [[nodiscard]] bool would(const WouldSubstitute& w, const Run& run, std::initializer_list<GlyphId> glyphs) const {
        return w(run.font, std::span<const GlyphId>(glyphs.begin(), glyphs.size()));
    }

    // consonant_position_from_face: a consonant the font puts below or after the base.
    [[nodiscard]] std::uint8_t consonantPosition(const Run& run, GlyphId consonant) const {
        const GlyphId v = m_virama;
        if (would(m_blwf, run, {v, consonant}) || would(m_blwf, run, {consonant, v}) ||
            would(m_vatu, run, {v, consonant}) || would(m_vatu, run, {consonant, v}))
            return PosBelowC;
        if (would(m_pstf, run, {v, consonant}) || would(m_pstf, run, {consonant, v})) return PosPostC;
        if (would(m_pref, run, {v, consonant}) || would(m_pref, run, {consonant, v})) return PosPostC;
        return PosBaseC;
    }

    void initialReordering(Run& run) {
        if (m_virama != 0) {
            for (Item& it : run.items) {
                if (it.position == PosBaseC) it.position = consonantPosition(run, it.glyph);
            }
        }
        run.insertDottedCircles(BrokenCluster, DOTTEDCIRCLE, Repha, PosEnd);
        for (std::size_t start = 0; start < run.items.size();) {
            const std::size_t end = run.nextSyllable(start);
            switch (run.items[start].syllable & 0x0F) {
            case VowelSyllable: // the vowels look like consonants to this
            case ConsonantSyllable:
            case BrokenCluster: // the dotted circle is in already
            case StandaloneCluster: initialConsonantSyllable(run, start, end); break;
            default: break;
            }
            start = end;
        }
    }

    void initialConsonantSyllable(Run& run, std::size_t start, std::size_t end) {
        std::vector<Item>& info = run.items;
        const bool kannada = m_script == "Knda";

        // Kannada's Ra,H,ZWJ: the ZWJ goes first (the reph is not formed).
        if (kannada && start + 3 <= end && isOneOf(info[start], flag(Ra)) && isOneOf(info[start + 1], flag(H)) &&
            isOneOf(info[start + 2], flag(ZWJ))) {
            run.mergeClusters(start + 1, start + 3);
            std::swap(info[start + 1], info[start + 2]);
        }

        // 1. The base consonant.
        std::size_t base = end;
        bool hasReph = false;
        {
            std::size_t limit = start;
            if (m_masks[Rphf] != 0 && start + 3 <= end &&
                ((m_config->rephMode == RephMode::Implicit && !isJoiner(info[start + 2])) ||
                 (m_config->rephMode == RephMode::Explicit && info[start + 2].category == ZWJ))) {
                const GlyphId third = m_config->rephMode == RephMode::Explicit ? info[start + 2].glyph : GlyphId{0};
                const GlyphId glyphs[3] = {info[start].glyph, info[start + 1].glyph, third};
                if (m_rphf(run.font, std::span<const GlyphId>(glyphs, 2)) ||
                    (m_config->rephMode == RephMode::Explicit &&
                     m_rphf(run.font, std::span<const GlyphId>(glyphs, 3)))) {
                    limit += 2;
                    while (limit < end && isJoiner(info[limit]))
                        ++limit;
                    base = start;
                    hasReph = true;
                }
            } else if (m_config->rephMode == RephMode::LogRepha && info[start].category == Repha) {
                limit += 1;
                while (limit < end && isJoiner(info[limit]))
                    ++limit;
                base = start;
                hasReph = true;
            }

            std::size_t i = end;
            bool seenBelow = false;
            do {
                --i;
                if (isConsonant(info[i])) {
                    if (info[i].position != PosBelowC && (info[i].position != PosPostC || seenBelow)) {
                        base = i;
                        break;
                    }
                    if (info[i].position == PosBelowC) seenBelow = true;
                    base = i;
                } else if (start < i && info[i].category == ZWJ && info[i - 1].category == H) {
                    break; // a ZWJ after a halant stops the search
                }
            } while (i > limit);

            // A syllable of only a reph: no reph.
            if (hasReph && base == start && limit - base <= 2) hasReph = false;
        }

        // 2. Positions before the base, the base, the reph.
        for (std::size_t i = start; i < base; ++i)
            info[i].position = std::min<std::uint8_t>(PosPreC, info[i].position);
        if (base < end) info[base].position = PosBaseC;
        if (hasReph) info[start].position = PosRaToBecomeReph;

        // Old rules: the halant after the base goes after the last consonant.
        if (m_oldSpec) {
            const bool disallowDoubleHalants = kannada;
            for (std::size_t i = base + 1; i < end; ++i) {
                if (info[i].category != H) continue;
                std::size_t j = end - 1;
                for (; j > i; --j) {
                    if (isConsonant(info[j]) || (disallowDoubleHalants && info[j].category == H)) break;
                }
                if (info[j].category != H && j > i) {
                    const Item t = info[i];
                    std::move(info.begin() + static_cast<std::ptrdiff_t>(i + 1),
                              info.begin() + static_cast<std::ptrdiff_t>(j + 1),
                              info.begin() + static_cast<std::ptrdiff_t>(i));
                    info[j] = t;
                }
                break;
            }
        }

        // Marks take the position of what they follow.
        {
            std::uint8_t lastPos = PosStart;
            for (std::size_t i = start; i < end; ++i) {
                if ((flag(info[i].category) & (kJoinerFlags | flag(N) | flag(RS) | flag(CM) | flag(H))) != 0) {
                    info[i].position = lastPos;
                    if (info[i].category == H && info[i].position == PosPreM) {
                        // A halant after a pre-base matra stays with what came before the matra.
                        for (std::size_t j = i; j > start; --j) {
                            if (info[j - 1].position != PosPreM) {
                                info[i].position = info[j - 1].position;
                                break;
                            }
                        }
                    }
                } else if (info[i].position != PosSmvd) {
                    if (info[i].category == MPst && i > start && info[i - 1].category == SM)
                        info[i - 1].position = info[i].position;
                    lastPos = info[i].position;
                }
            }
        }
        // Consonants after the base take the marks before them along.
        {
            std::size_t last = base;
            for (std::size_t i = base + 1; i < end; ++i) {
                if (isConsonant(info[i])) {
                    for (std::size_t j = last + 1; j < i; ++j) {
                        if (info[j].position < PosSmvd) info[j].position = info[i].position;
                    }
                    last = i;
                } else if ((flag(info[i].category) & (flag(M) | flag(MPst))) != 0) {
                    last = i;
                }
            }
        }

        // 3. Sorted by position (stable), the old places kept in `syllable` (one byte, as HarfBuzz).
        {
            const std::uint8_t syllable = info[start].syllable;
            for (std::size_t i = start; i < end; ++i)
                info[i].syllable = static_cast<std::uint8_t>(i - start);
            std::stable_sort(info.begin() + static_cast<std::ptrdiff_t>(start),
                             info.begin() + static_cast<std::ptrdiff_t>(end),
                             [](const Item& a, const Item& b) { return a.position < b.position; });

            // The base again; pre-base matras the other way round (HarfBuzz issue 3863).
            std::size_t firstLeftMatra = end, lastLeftMatra = end;
            base = end;
            for (std::size_t i = start; i < end; ++i) {
                if (info[i].position == PosBaseC) {
                    base = i;
                    break;
                }
                if (info[i].position == PosPreM) {
                    if (firstLeftMatra == end) firstLeftMatra = i;
                    lastLeftMatra = i;
                }
            }
            if (firstLeftMatra < lastLeftMatra) {
                const auto reverse = [&](std::size_t a, std::size_t b) {
                    std::reverse(info.begin() + static_cast<std::ptrdiff_t>(a),
                                 info.begin() + static_cast<std::ptrdiff_t>(b));
                };
                reverse(firstLeftMatra, lastLeftMatra + 1);
                std::size_t i = firstLeftMatra;
                for (std::size_t j = i; j <= lastLeftMatra; ++j) {
                    if ((flag(info[j].category) & (flag(M) | flag(MPst))) != 0) {
                        reverse(i, j + 1); // nuktas and such back after their matra
                        i = j + 1;
                    }
                }
            }

            // Clusters after the base: merged where letters changed places.
            if (m_oldSpec || end - start > 127) {
                run.mergeClusters(base, end);
            } else {
                for (std::size_t i = base; i < end; ++i) {
                    if (info[i].syllable == 255) continue;
                    std::size_t lo = i, hi = i;
                    std::size_t j = start + info[i].syllable;
                    while (j != i) {
                        lo = std::min(lo, j);
                        hi = std::max(hi, j);
                        const std::size_t next = start + info[j].syllable;
                        info[j].syllable = 255;
                        j = next;
                    }
                    run.mergeClusters(std::max(base, lo), hi + 1);
                }
            }
            for (std::size_t i = start; i < end; ++i)
                info[i].syllable = syllable;
        }

        // 4. Which features may change which letters.
        for (std::size_t i = start; i < end && info[i].position == PosRaToBecomeReph; ++i)
            info[i].mask |= m_masks[Rphf];
        std::uint32_t mask = m_masks[Half];
        if (!m_oldSpec && m_config->blwfMode == BlwfMode::PreAndPost) mask |= m_masks[Blwf];
        for (std::size_t i = start; i < base; ++i)
            info[i].mask |= mask;
        mask = m_masks[Blwf] | m_masks[Abvf] | m_masks[Pstf];
        for (std::size_t i = base + 1; i < end; ++i)
            info[i].mask |= mask;

        // Old Devanagari rules: Ra,H before the base takes the below form.
        if (m_oldSpec && m_script == "Deva") {
            for (std::size_t i = start; i + 1 < base; ++i) {
                if (info[i].category == Ra && info[i + 1].category == H &&
                    (i + 2 == base || info[i + 2].category != ZWJ)) {
                    info[i].mask |= m_masks[Blwf];
                    info[i + 1].mask |= m_masks[Blwf];
                }
            }
        }

        // The first pair after the base that the pre-base form changes.
        constexpr std::size_t prefLen = 2;
        if (m_masks[Pref] != 0 && base + prefLen < end) {
            for (std::size_t i = base + 1; i + prefLen - 1 < end; ++i) {
                const GlyphId glyphs[2] = {info[i].glyph, info[i + 1].glyph};
                if (m_pref(run.font, std::span<const GlyphId>(glyphs, 2))) {
                    for (std::size_t j = 0; j < prefLen; ++j)
                        info[i++].mask |= m_masks[Pref];
                    break;
                }
            }
        }

        // A ZWNJ keeps the consonants before it from taking their half forms.
        for (std::size_t i = start + 1; i < end; ++i) {
            if (!isJoiner(info[i])) continue;
            const bool nonJoiner = info[i].category == ZWNJ;
            std::size_t j = i;
            do {
                --j;
                if (nonJoiner) info[j].mask &= ~m_masks[Half];
            } while (j > start && !isConsonant(info[j]));
        }
    }

    void finalReordering(Run& run) {
        if (run.items.empty()) return;
        for (std::size_t start = 0; start < run.items.size();) {
            const std::size_t end = run.nextSyllable(start);
            finalSyllable(run, start, end);
            start = end;
        }
    }

    void finalSyllable(Run& run, std::size_t start, std::size_t end) {
        std::vector<Item>& info = run.items;
        const bool malayalam = m_script == "Mlym";
        const bool tamil = m_script == "Taml";

        // A virama a rule took apart from a ligature is a halant again.
        if (m_virama != 0) {
            for (std::size_t i = start; i < end; ++i) {
                if (info[i].glyph == m_virama && info[i].ligated && info[i].multiplied) {
                    info[i].category = H;
                    info[i].ligated = false;
                    info[i].multiplied = false;
                }
            }
        }

        // 1. The base again (the features may have changed it).
        bool tryPref = m_masks[Pref] != 0;
        std::size_t base = start;
        for (; base < end; ++base) {
            if (info[base].position < PosBaseC) continue;
            if (tryPref && base + 1 < end) {
                for (std::size_t i = base + 1; i < end; ++i) {
                    if ((info[i].mask & m_masks[Pref]) != 0) {
                        if (!(info[i].substituted && ligatedAndDidntMultiply(info[i]))) {
                            // The pre-base form did not form: that consonant is the base.
                            base = i;
                            while (base < end && isHalant(info[base]))
                                ++base;
                            if (base < end) info[base].position = PosBaseC;
                            tryPref = false;
                        }
                        break;
                    }
                }
                if (base == end) break;
            }
            if (malayalam) {
                // Below forms after the base: the last of them is the base.
                for (std::size_t i = base + 1; i < end; ++i) {
                    while (i < end && isJoiner(info[i]))
                        ++i;
                    if (i == end || !isHalant(info[i])) break;
                    ++i; // the halant
                    while (i < end && isJoiner(info[i]))
                        ++i;
                    if (i < end && isConsonant(info[i]) && info[i].position == PosBelowC) {
                        base = i;
                        info[base].position = PosBaseC;
                    }
                }
            }
            if (start < base && info[base].position > PosBaseC) --base;
            break;
        }
        if (base == end && start < base && isOneOf(info[base - 1], flag(ZWJ))) --base;
        if (base < end) {
            while (start < base && isOneOf(info[base], flag(N) | flag(H)))
                --base;
        }

        // 2. Pre-base matras: right before the base (or the last halant before it).
        if (start + 1 < end && start < base) {
            std::size_t newPos = base == end ? base - 2 : base - 1;
            if (!malayalam && !tamil) {
                for (;;) {
                    while (newPos > start && !isOneOf(info[newPos], flag(M) | flag(MPst) | flag(H)))
                        --newPos;
                    if (isHalant(info[newPos]) && info[newPos].position != PosPreM) {
                        if (newPos + 1 < end && info[newPos + 1].category == ZWJ && newPos > start) {
                            --newPos; // a halant with ZWJ: search further back
                            continue;
                        }
                    } else {
                        newPos = start; // no move
                    }
                    break;
                }
            }
            if (start < newPos && info[newPos].position != PosPreM) {
                for (std::size_t i = newPos; i > start; --i) {
                    if (info[i - 1].position != PosPreM) continue;
                    const std::size_t oldPos = i - 1;
                    if (oldPos < base && base <= newPos) --base; // shouldn't happen
                    const Item t = info[oldPos];
                    std::move(info.begin() + static_cast<std::ptrdiff_t>(oldPos + 1),
                              info.begin() + static_cast<std::ptrdiff_t>(newPos + 1),
                              info.begin() + static_cast<std::ptrdiff_t>(oldPos));
                    info[newPos] = t;
                    run.mergeClusters(newPos, std::min(end, base + 1));
                    --newPos;
                }
            } else {
                for (std::size_t i = start; i < base; ++i) {
                    if (info[i].position == PosPreM) {
                        run.mergeClusters(i, std::min(end, base + 1));
                        break;
                    }
                }
            }
        }

        // 3. The reph, to its place after the base.
        if (start + 1 < end && info[start].position == PosRaToBecomeReph &&
            ((info[start].category == Repha) != ligatedAndDidntMultiply(info[start]))) {
            const std::uint8_t rephPos = m_config->rephPos;
            std::size_t newRephPos = start;
            bool found = false;
            const auto afterHalantBeforeBase = [&] {
                newRephPos = start + 1;
                while (newRephPos < base && !isHalant(info[newRephPos]))
                    ++newRephPos;
                if (newRephPos < base && isHalant(info[newRephPos])) {
                    if (newRephPos + 1 < base && isJoiner(info[newRephPos + 1])) ++newRephPos;
                    return true;
                }
                return false;
            };
            if (rephPos != PosAfterPost) {
                found = afterHalantBeforeBase(); // step 2
                if (!found && rephPos == PosAfterMain) {
                    newRephPos = base;
                    while (newRephPos + 1 < end && info[newRephPos + 1].position <= PosAfterMain)
                        ++newRephPos;
                    found = newRephPos < end;
                }
                if (!found && rephPos == PosAfterSub) {
                    newRephPos = base;
                    while (newRephPos + 1 < end && (flag(info[newRephPos + 1].position) &
                                                    (flag(PosPostC) | flag(PosAfterPost) | flag(PosSmvd))) == 0)
                        ++newRephPos;
                    found = newRephPos < end;
                }
            }
            if (!found) found = afterHalantBeforeBase(); // step 5
            if (!found) {
                // Step 6: at the end, before the marks that stay there.
                newRephPos = end - 1;
                while (newRephPos > start && info[newRephPos].position == PosSmvd)
                    --newRephPos;
                if (isHalant(info[newRephPos])) {
                    for (std::size_t i = base + 1; i < newRephPos; ++i) {
                        if ((flag(info[i].category) & (flag(M) | flag(MPst))) != 0) --newRephPos;
                    }
                }
            }
            run.mergeClusters(start, newRephPos + 1);
            const Item reph = info[start];
            std::move(info.begin() + static_cast<std::ptrdiff_t>(start + 1),
                      info.begin() + static_cast<std::ptrdiff_t>(newRephPos + 1),
                      info.begin() + static_cast<std::ptrdiff_t>(start));
            info[newRephPos] = reph;
            if (start < base && base <= newRephPos) --base;
        }

        // 4. A pre-base-reordering consonant (its pre-base form) before the base.
        if (tryPref && base + 1 < end) {
            for (std::size_t i = base + 1; i < end; ++i) {
                if ((info[i].mask & m_masks[Pref]) == 0) continue;
                if (ligatedAndDidntMultiply(info[i])) {
                    std::size_t newPos = base;
                    if (!malayalam && !tamil) {
                        while (newPos > start && !isOneOf(info[newPos - 1], flag(M) | flag(MPst) | flag(H)))
                            --newPos;
                    }
                    if (newPos > start && isHalant(info[newPos - 1])) {
                        if (newPos < end && isJoiner(info[newPos])) ++newPos;
                    }
                    const std::size_t oldPos = i;
                    run.mergeClusters(newPos, oldPos + 1);
                    const Item t = info[oldPos];
                    std::move_backward(info.begin() + static_cast<std::ptrdiff_t>(newPos),
                                       info.begin() + static_cast<std::ptrdiff_t>(oldPos),
                                       info.begin() + static_cast<std::ptrdiff_t>(oldPos + 1));
                    info[newPos] = t;
                    if (newPos <= base && base < oldPos) ++base;
                }
                break;
            }
        }

        // 5. A pre-base matra at the start of a word takes its initial form.
        if (info[start].position == PosPreM) {
            bool afterLetter = false;
            if (start > 0) {
                switch (info[start - 1].gc) {
                case Category::Cf:
                case Category::Cn:
                case Category::Co:
                case Category::Cs:
                case Category::Ll:
                case Category::Lm:
                case Category::Lo:
                case Category::Lt:
                case Category::Lu:
                case Category::Mc:
                case Category::Me:
                case Category::Mn: afterLetter = true; break;
                default: break;
                }
            }
            if (!afterLetter) info[start].mask |= m_masks[Init];
        }
    }
};

} // namespace

std::unique_ptr<ScriptShaper> makeIndicShaper(Script script) { return std::make_unique<IndicShaper>(script); }

void findRunSyllables(Run& run, Grammar grammar) {
    std::vector<std::uint8_t> categories(run.items.size()), syllables(run.items.size());
    for (std::size_t i = 0; i < run.items.size(); ++i)
        categories[i] = run.items[i].category;
    findSyllables(grammar, categories, syllables);
    for (std::size_t i = 0; i < run.items.size(); ++i)
        run.items[i].syllable = syllables[i];
}

void sortMerging(Run& run, std::size_t start, std::size_t end, bool (*less)(const Item&, const Item&)) {
    std::vector<Item>& info = run.items;
    for (std::size_t i = start + 1; i < end; ++i) {
        std::size_t j = i;
        while (j > start && less(info[i], info[j - 1]))
            --j;
        if (i == j) continue;
        run.mergeClusters(j, i + 1);
        const Item t = info[i];
        std::move_backward(info.begin() + static_cast<std::ptrdiff_t>(j), info.begin() + static_cast<std::ptrdiff_t>(i),
                           info.begin() + static_cast<std::ptrdiff_t>(i + 1));
        info[j] = t;
    }
}

// _hb_preprocess_text_vowel_constraints: vowel sequences that would look like
// another vowel are shown apart, with a dotted circle between them.
void preprocessVowelConstraints(Run& run) {
    std::vector<Item>& items = run.items;
    const std::size_t count = items.size();
    if (count < 2) return;
    bool any = false;
    for (std::size_t i = 0; i + 1 < count && !any; ++i)
        any = !vowelConstraints(items[i].codepoint).empty();
    if (!any) return;
    std::vector<Item> out;
    out.reserve(count + 4);
    std::size_t idx = 0;
    while (idx + 1 < count) {
        const char32_t c = items[idx].codepoint;
        int kept = -1;
        if (text::script(c) == run.script) {
            for (const VowelConstraint& v : vowelConstraints(c)) {
                if (items[idx + 1].codepoint != v.second) continue;
                if (v.third != 0 && !(idx + 2 < count && items[idx + 2].codepoint == v.third)) continue;
                kept = v.kept;
                break;
            }
        }
        out.push_back(items[idx++]);
        if (kept < 0) continue;
        for (int k = 0; k < kept; ++k)
            out.push_back(items[idx++]);
        Item circle = items[idx]; // HarfBuzz's output_glyph: a copy of the next letter
        circle.codepoint = 0x25CC;
        circle.continuation = false;
        out.push_back(circle);
        out.push_back(items[idx++]);
    }
    while (idx < count)
        out.push_back(items[idx++]);
    items = std::move(out);
}

} // namespace px::text::detail

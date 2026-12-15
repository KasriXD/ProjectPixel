// The Khmer and Myanmar shapers: ports of HarfBuzz 8.3's hb-ot-shaper-khmer.cc
// and hb-ot-shaper-myanmar.cc. Khmer moves a coeng Ra and pre-base vowels to
// the front of their syllable; Myanmar sorts each syllable's letters by where
// they are drawn (medial Ra and the E vowel first, the kinzi after the base).

#include "ShaperInternal.hpp"
#include "Syllables.hpp"

#include <algorithm>

namespace px::text::detail {
namespace {

constexpr std::uint32_t flag(unsigned x) { return x < 32 ? 1u << x : 0u; }

// --- Khmer -----------------------------------------------------------------------------------

namespace khmer {
enum : std::uint8_t { H = 4, DOTTEDCIRCLE = 11, Ra = 15, VPre = 22 };
enum : std::uint8_t { ConsonantSyllable, BrokenCluster, NonKhmer };

struct Feature {
    std::uint32_t tag;
    std::uint32_t flags;
};
constexpr std::uint32_t kSyllable = kFeatureManualJoiners | kFeaturePerSyllable;
constexpr Feature kFeatures[] = {
    {tag("pref"), kSyllable},
    {tag("blwf"), kSyllable},
    {tag("abvf"), kSyllable},
    {tag("pstf"), kSyllable},
    {tag("cfar"), kSyllable},
    // after the syllables
    {tag("pres"), kFeatureGlobalManualJoiners},
    {tag("abvs"), kFeatureGlobalManualJoiners},
    {tag("blws"), kFeatureGlobalManualJoiners},
    {tag("psts"), kFeatureGlobalManualJoiners},
};
enum { Pref, Blwf, Abvf, Pstf, Cfar, Count = 9, Basic = 5 };
} // namespace khmer

class KhmerShaper : public ScriptShaper {
public:
    [[nodiscard]] bool hasCollectFeatures() const override { return true; }
    void collectFeatures(Planner& p) override {
        using namespace khmer;
        p.addGsubPause([](Run& run) { findRunSyllables(run, Grammar::Khmer); });
        p.addGsubPause([this](Run& run) { reorder(run); });
        p.enableFeature(tag("locl"), kFeaturePerSyllable);
        p.enableFeature(tag("ccmp"), kFeaturePerSyllable);
        int i = 0;
        for (; i < Basic; ++i)
            p.addFeature(kFeatures[i].tag, kFeatures[i].flags);
        p.addGsubPause([](Run& run) { clearSyllables(run); });
        for (; i < Count; ++i)
            p.addFeature(kFeatures[i].tag, kFeatures[i].flags);
    }
    void overrideFeatures(Planner& p) override {
        p.enableFeature(tag("clig"));
        p.disableFeature(tag("liga"));
    }
    void planned(const Map& map, const OutlineFont&, Script) override {
        for (int i = 0; i < khmer::Count; ++i) {
            const khmer::Feature& f = khmer::kFeatures[i];
            m_masks[i] = (f.flags & kFeatureGlobal) != 0 ? 0 : map.oneMask(f.tag);
        }
    }
    bool decompose(Run& run, char32_t ab, char32_t& a, char32_t& b) override {
        switch (ab) {
        // The split vowels: the part before the letter is the E sign.
        case 0x17BE:
        case 0x17BF:
        case 0x17C0:
        case 0x17C4:
        case 0x17C5:
            a = 0x17C1;
            b = ab;
            return true;
        default: return ScriptShaper::decompose(run, ab, a, b);
        }
    }
    bool compose(Run& run, char32_t a, char32_t b, char32_t& ab) override {
        const Category c = category(a);
        if (c == Category::Mn || c == Category::Mc || c == Category::Me) return false;
        return ScriptShaper::compose(run, a, b, ab);
    }
    void setupMasks(Run& run) override {
        for (Item& it : run.items)
            it.category = shapingCategories(it.codepoint).indic;
    }
    [[nodiscard]] Normalization normalization() const override {
        return Normalization::ComposedDiacriticsNoShortCircuit;
    }
    [[nodiscard]] ZeroWidthMarks zeroWidthMarks() const override { return ZeroWidthMarks::None; }
    [[nodiscard]] bool fallbackPosition() const override { return false; }

private:
    std::uint32_t m_masks[khmer::Count] = {};

    void reorder(Run& run) const {
        using namespace khmer;
        run.insertDottedCircles(BrokenCluster, DOTTEDCIRCLE, -1, -1);
        for (std::size_t start = 0; start < run.items.size();) {
            const std::size_t end = run.nextSyllable(start);
            const unsigned kind = run.items[start].syllable & 0x0F;
            if (kind == ConsonantSyllable || kind == BrokenCluster) reorderSyllable(run, start, end);
            start = end;
        }
    }

    void reorderSyllable(Run& run, std::size_t start, std::size_t end) const {
        using namespace khmer;
        std::vector<Item>& info = run.items;
        const std::uint32_t mask = m_masks[Blwf] | m_masks[Abvf] | m_masks[Pstf];
        for (std::size_t i = start + 1; i < end; ++i)
            info[i].mask |= mask;
        unsigned coengs = 0;
        for (std::size_t i = start + 1; i < end; ++i) {
            if (info[i].category == H && coengs <= 2 && i + 1 < end) {
                ++coengs;
                if (info[i + 1].category == Ra) {
                    // Coeng Ra: its pre-base form goes to the front.
                    for (std::size_t j = 0; j < 2; ++j)
                        info[i + j].mask |= m_masks[Pref];
                    run.mergeClusters(start, i + 2);
                    const Item t0 = info[i], t1 = info[i + 1];
                    std::move_backward(info.begin() + static_cast<std::ptrdiff_t>(start),
                                       info.begin() + static_cast<std::ptrdiff_t>(i),
                                       info.begin() + static_cast<std::ptrdiff_t>(i + 2));
                    info[start] = t0;
                    info[start + 1] = t1;
                    if (m_masks[Cfar] != 0) {
                        for (std::size_t j = i + 2; j < end; ++j)
                            info[j].mask |= m_masks[Cfar];
                    }
                    coengs = 2; // done
                }
            } else if (info[i].category == VPre) {
                // A pre-base vowel goes to the front.
                run.mergeClusters(start, i + 1);
                const Item t = info[i];
                std::move_backward(info.begin() + static_cast<std::ptrdiff_t>(start),
                                   info.begin() + static_cast<std::ptrdiff_t>(i),
                                   info.begin() + static_cast<std::ptrdiff_t>(i + 1));
                info[start] = t;
            }
        }
    }
};

// --- Myanmar ---------------------------------------------------------------------------------

namespace myanmar {
enum : std::uint8_t {
    C = 1,
    IV = 2,
    H = 4,
    A = 9,
    GB = 10,
    DOTTEDCIRCLE = 11,
    Ra = 15,
    CS = 18,
    VBlw = 21,
    VPre = 22,
    As = 32,
    MR = 36,
    VS = 40,
};
enum : std::uint8_t {
    PosPreM = 2,
    PosPreC = 3,
    PosBaseC = 4,
    PosAfterMain = 5,
    PosBeforeSub = 7,
    PosBelowC = 8,
    PosAfterSub = 9,
};
enum : std::uint8_t { ConsonantSyllable, BrokenCluster, NonMyanmar };
constexpr std::uint32_t kConsonantFlags = flag(C) | flag(CS) | flag(Ra) | flag(IV) | flag(GB) | flag(DOTTEDCIRCLE);
bool isConsonant(const Item& it) { return !it.ligated && (flag(it.category) & kConsonantFlags) != 0; }
} // namespace myanmar

class MyanmarShaper : public ScriptShaper {
public:
    [[nodiscard]] bool hasCollectFeatures() const override { return true; }
    void collectFeatures(Planner& p) override {
        p.addGsubPause([](Run& run) { findRunSyllables(run, Grammar::Myanmar); });
        p.enableFeature(tag("locl"), kFeaturePerSyllable);
        p.enableFeature(tag("ccmp"), kFeaturePerSyllable);
        p.addGsubPause([](Run& run) { reorder(run); });
        for (std::uint32_t f : {tag("rphf"), tag("pref"), tag("blwf"), tag("pstf")}) {
            p.enableFeature(f, kFeatureManualZwj | kFeaturePerSyllable);
            p.addGsubPause(nullptr);
        }
        p.addGsubPause([](Run& run) { clearSyllables(run); });
        for (std::uint32_t f : {tag("pres"), tag("abvs"), tag("blws"), tag("psts")})
            p.enableFeature(f, kFeatureManualZwj);
    }
    void setupMasks(Run& run) override {
        for (Item& it : run.items)
            it.category = shapingCategories(it.codepoint).indic;
    }
    [[nodiscard]] Normalization normalization() const override {
        return Normalization::ComposedDiacriticsNoShortCircuit;
    }
    [[nodiscard]] ZeroWidthMarks zeroWidthMarks() const override { return ZeroWidthMarks::ByGdefEarly; }
    [[nodiscard]] bool fallbackPosition() const override { return false; }

private:
    static void reorder(Run& run) {
        using namespace myanmar;
        run.insertDottedCircles(BrokenCluster, DOTTEDCIRCLE, -1, -1);
        for (std::size_t start = 0; start < run.items.size();) {
            const std::size_t end = run.nextSyllable(start);
            const unsigned kind = run.items[start].syllable & 0x0F;
            if (kind == ConsonantSyllable || kind == BrokenCluster) reorderSyllable(run, start, end);
            start = end;
        }
    }

    static void reorderSyllable(Run& run, std::size_t start, std::size_t end) {
        using namespace myanmar;
        std::vector<Item>& info = run.items;
        std::size_t base = end;
        bool hasReph = false;
        {
            std::size_t limit = start;
            // The kinzi (Ra, asat, virama) is drawn after the base.
            if (start + 3 <= end && info[start].category == Ra && info[start + 1].category == As &&
                info[start + 2].category == H) {
                limit += 3;
                base = start;
                hasReph = true;
            }
            if (!hasReph) base = limit;
            for (std::size_t i = limit; i < end; ++i) {
                if (isConsonant(info[i])) {
                    base = i;
                    break;
                }
            }
        }
        std::size_t i = start;
        for (; i < start + (hasReph ? 3 : 0); ++i)
            info[i].position = PosAfterMain;
        for (; i < base; ++i)
            info[i].position = PosPreC;
        if (i < end) {
            info[i].position = PosBaseC;
            ++i;
        }
        std::uint8_t pos = PosAfterMain;
        for (; i < end; ++i) {
            const std::uint8_t c = info[i].category;
            if (c == MR) { // medial Ra: before the base
                info[i].position = PosPreC;
            } else if (c == VPre) { // the E vowel: before the base
                info[i].position = PosPreM;
            } else if (c == VS) {
                info[i].position = info[i - 1].position;
            } else if (pos == PosAfterMain && c == VBlw) {
                pos = PosBelowC;
                info[i].position = pos;
            } else if (pos == PosBelowC && c == A) {
                info[i].position = PosBeforeSub;
            } else if (pos == PosBelowC && c == VBlw) {
                info[i].position = pos;
            } else if (pos == PosBelowC && c != A) {
                pos = PosAfterSub;
                info[i].position = pos;
            } else {
                info[i].position = pos;
            }
        }
        sortMerging(run, start, end, [](const Item& a, const Item& b) { return a.position < b.position; });

        // Several pre-base vowels keep their order (HarfBuzz issue 3863).
        std::size_t firstLeftMatra = end, lastLeftMatra = end;
        for (std::size_t k = start; k < end; ++k) {
            if (info[k].position == PosPreM) {
                if (firstLeftMatra == end) firstLeftMatra = k;
                lastLeftMatra = k;
            }
        }
        if (firstLeftMatra < lastLeftMatra) {
            const auto reverse = [&](std::size_t a, std::size_t b) {
                std::reverse(info.begin() + static_cast<std::ptrdiff_t>(a),
                             info.begin() + static_cast<std::ptrdiff_t>(b));
            };
            reverse(firstLeftMatra, lastLeftMatra + 1);
            std::size_t k = firstLeftMatra;
            for (std::size_t j = k; j <= lastLeftMatra; ++j) {
                if (info[j].category == VPre) {
                    reverse(k, j + 1);
                    k = j + 1;
                }
            }
        }
    }
};

} // namespace

std::unique_ptr<ScriptShaper> makeKhmerShaper() { return std::make_unique<KhmerShaper>(); }
std::unique_ptr<ScriptShaper> makeMyanmarShaper() { return std::make_unique<MyanmarShaper>(); }

} // namespace px::text::detail

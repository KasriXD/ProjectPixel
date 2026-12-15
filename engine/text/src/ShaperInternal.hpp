#pragma once

// The parts of the shaper its script shapers share (Shaper.cpp, ShaperIndic.cpp
// and friends). The order of everything follows HarfBuzz 8.3 (hb-ot-shape.cc,
// hb-ot-map.cc, hb-ot-layout-gsubgpos.hh, hb-ot-shaper-*.cc), so a font's rules do
// what its maker saw them do in a browser.

#include "px/project/OutlineFont.hpp"
#include "px/text/Unicode.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace px::text::detail {

using project::GlyphId;
using project::OutlineFont;

// Glyph properties, as OpenType's GDEF gives them (HarfBuzz's values).
inline constexpr std::uint16_t kBase = 0x02;
inline constexpr std::uint16_t kLigature = 0x04;
inline constexpr std::uint16_t kMark = 0x08;

// One letter on its way through the shaper (HarfBuzz's hb_glyph_info_t and its variables).
struct Item {
    char32_t codepoint = 0; // the character it came from (the first, for a ligature)
    GlyphId glyph = 0;
    std::uint32_t cluster = 0;
    std::uint32_t mask = 0;
    std::uint16_t props = 0; // kBase, kLigature, kMark | mark attachment class << 8
    Category gc = Category::Cn;
    std::uint8_t ligId = 0;
    std::uint8_t ligComp = 0;  // for marks and components: which part of a ligature
    std::uint8_t ligCount = 1; // for ligatures: how many parts
    bool ligBase = false;      // a ligature glyph (ligCount is its own)
    bool substituted = false;  // a rule changed it
    bool ligated = false;      // a ligature rule made it
    bool multiplied = false;   // one of several letters one became
    bool ignorable = false;    // a default ignorable character (drawn as nothing unless a rule changed it)
    bool uHidden = false;      // an ignorable that rules see (CGJ, Mongolian variation selectors, tags)
    bool zwj = false;
    bool zwnj = false;
    bool continuation = false; // joins the cluster before it
    bool hidden = false;       // the font lacks it: drawn as nothing
    bool notFound = false;     // the font has no letter for its character (until letters are chosen)
    bool tab = false;
    std::uint8_t ccc = 0;      // modified combining class (marks)
    std::uint8_t syllable = 0; // (serial << 4) | kind, for the script shapers
    std::uint8_t category = 0; // the script shaper's category (Indic, USE...)
    std::uint8_t position = 0; // the Indic shapers' position in a syllable
    std::uint8_t action = 7;   // Arabic joining: which form (7: none)
    std::int32_t advance = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t chain = 0;  // attached to the glyph this far away
    std::uint8_t attach = 0; // 1: as a mark, 2: cursive
};

[[nodiscard]] inline bool isUnicodeMark(const Item& it) {
    return it.gc == Category::Mn || it.gc == Category::Mc || it.gc == Category::Me;
}
// _hb_glyph_info_is_default_ignorable: rules that changed it make it a letter.
[[nodiscard]] inline bool isDefaultIgnorable(const Item& it) { return it.ignorable && !it.substituted; }
[[nodiscard]] inline bool ligatedAndDidntMultiply(const Item& it) { return it.ligated && !it.multiplied; }

// --- the plan: which rules run, in which stages, on which letters (hb-ot-map.cc) -------------

enum FeatureFlags : std::uint32_t {
    kFeatureNone = 0,
    kFeatureGlobal = 1,
    kFeatureHasFallback = 2,
    kFeatureManualZwnj = 4,
    kFeatureManualZwj = 8,
    kFeatureManualJoiners = kFeatureManualZwnj | kFeatureManualZwj,
    kFeatureGlobalManualJoiners = kFeatureGlobal | kFeatureManualJoiners,
    kFeatureGlobalSearch = 16,
    kFeatureRandom = 32,
    kFeaturePerSyllable = 64,
};

class Run;
using Pause = std::function<void(Run&)>;

struct PlannedLookup {
    std::uint16_t index = 0;
    std::uint32_t mask = 0;
    bool autoZwnj = true;
    bool autoZwj = true;
    bool perSyllable = false;
};

struct Stage {
    std::size_t lastLookup = 0; // lookups [previous stage's lastLookup, lastLookup)
    Pause pause;
};

struct FeatureMap {
    std::uint32_t tag = 0;
    bool found[2] = {false, false};
    int stage[2] = {0, 0};
    std::uint32_t mask = 0;
    std::uint32_t oneMask = 0;
    bool autoZwnj = true;
    bool autoZwj = true;
    bool perSyllable = false;
};

struct Map {
    std::uint32_t globalMask = 0;
    std::uint32_t chosenScript[2] = {0, 0}; // GSUB, GPOS
    std::vector<FeatureMap> features;       // sorted by tag
    std::vector<PlannedLookup> lookups[2];
    std::vector<Stage> stages[2];

    [[nodiscard]] const FeatureMap* feature(std::uint32_t tag) const;
    [[nodiscard]] std::uint32_t mask(std::uint32_t tag) const;
    [[nodiscard]] std::uint32_t oneMask(std::uint32_t tag) const;
    [[nodiscard]] bool found(int table, std::uint32_t tag) const;
    // The lookups of the stage the feature is in (HarfBuzz's get_stage_lookups).
    [[nodiscard]] std::vector<std::uint16_t> stageLookups(int table, std::uint32_t tag) const;
};

struct Planner;

enum class Normalization { None, Decomposed, ComposedDiacritics, ComposedDiacriticsNoShortCircuit, Auto };
enum class ZeroWidthMarks { None, ByGdefEarly, ByGdefLate };

// A script shaper (HarfBuzz's hb_ot_shaper_t); one is made for each run it shapes.
class ScriptShaper {
public:
    virtual ~ScriptShaper() = default;
    virtual void collectFeatures(Planner&) {}
    [[nodiscard]] virtual bool hasCollectFeatures() const { return false; }
    virtual void overrideFeatures(Planner&) {}
    virtual void planned(const Map&, const OutlineFont&, Script) {} // data_create
    virtual void preprocessText(Run&) {}
    virtual void postprocessGlyphs(Run&) {}
    // Characters taken apart and put together (false: the general rule).
    virtual bool decompose(Run&, char32_t ab, char32_t& a, char32_t& b);
    virtual bool compose(Run&, char32_t a, char32_t b, char32_t& ab);
    virtual void setupMasks(Run&) {}
    virtual void reorderMarks(Run&, std::size_t, std::size_t) {}
    [[nodiscard]] virtual bool hasReorderMarks() const { return false; }
    [[nodiscard]] virtual Normalization normalization() const { return Normalization::Auto; }
    [[nodiscard]] virtual ZeroWidthMarks zeroWidthMarks() const { return ZeroWidthMarks::ByGdefLate; }
    [[nodiscard]] virtual bool fallbackPosition() const { return true; }
    // The only script whose positioning rules it uses (0: any).
    [[nodiscard]] virtual std::uint32_t gposTag() const { return 0; }
};

struct Planner {
    Planner(const OutlineFont& f, Script s, bool rtl);
    const OutlineFont& font;
    Script script;
    bool rightToLeft = false;
    bool simple = true;
    std::uint32_t chosenScript[2] = {0, 0};
    const project::ScriptFeatures* scripts[2] = {nullptr, nullptr};
    // Whether the font has the feature for this script, in either table (has_feature).
    [[nodiscard]] bool hasFeature(std::uint32_t tag) const;

    struct FeatureInfo {
        std::uint32_t tag = 0;
        unsigned seq = 0;
        unsigned maxValue = 1;
        std::uint32_t flags = 0;
        unsigned defaultValue = 0;
        int stage[2] = {0, 0};
    };
    std::vector<FeatureInfo> infos;
    struct PauseAt {
        int index = 0;
        Pause pause;
    };
    std::vector<PauseAt> pauses[2];
    int currentStage[2] = {0, 0};

    void addFeature(std::uint32_t tag, std::uint32_t flags = kFeatureNone, unsigned value = 1);
    void enableFeature(std::uint32_t tag, std::uint32_t flags = kFeatureNone, unsigned value = 1) {
        addFeature(tag, flags | kFeatureGlobal, value);
    }
    void disableFeature(std::uint32_t tag) { addFeature(tag, kFeatureGlobal, 0); }
    void addGsubPause(Pause p);
    void addGposPause(Pause p);
    [[nodiscard]] Map compile() const;
};

// The letters of one run and what is known of them (HarfBuzz's buffer and plan).
class Run {
public:
    Run(const OutlineFont& f, Script s) : font(f), script(s) {}
    const OutlineFont& font;
    Script script;
    std::vector<Item> items;
    bool rightToLeft = false;
    Map map;
    ScriptShaper* shaper = nullptr;
    // The whole text and where this run is in it (the rest is context).
    std::span<const char32_t> text;
    std::size_t runStart = 0;
    std::size_t runEnd = 0;

    // merge_clusters: one cluster from `start` to `end`, grown to whole clusters.
    void mergeClusters(std::size_t start, std::size_t end);
    // The next syllable after the one at `start` (foreach_syllable).
    [[nodiscard]] std::size_t nextSyllable(std::size_t start) const;
    // The font's letter for a character (-1: none).
    [[nodiscard]] int glyphOf(char32_t c) const { return font.glyphOf(c); }
    // Sets the GDEF properties of a glyph (_hb_ot_layout_set_glyph_props).
    void setGlyphProps(Item& it) const;
    // Dotted circles in broken syllables (hb_syllabic_insert_dotted_circles); false: none.
    bool insertDottedCircles(std::uint8_t brokenKind, std::uint8_t circleCategory, int rephaCategory,
                             int circlePosition);
};

// Whether the lookups of a feature's stage would change these letters, as
// one sequence (HarfBuzz's would_substitute; `zeroContext`: rules that look
// at letters around their input do not count).
class WouldSubstitute {
public:
    WouldSubstitute() = default;
    WouldSubstitute(const Map& map, std::uint32_t tag, bool zeroContext);
    [[nodiscard]] bool operator()(const OutlineFont& font, std::span<const GlyphId> glyphs) const;

private:
    std::vector<std::uint16_t> m_lookups;
    bool m_zeroContext = false;
};

// Script shapers (made per run).
std::unique_ptr<ScriptShaper> makeIndicShaper(Script script);
std::unique_ptr<ScriptShaper> makeKhmerShaper();
std::unique_ptr<ScriptShaper> makeMyanmarShaper();
std::unique_ptr<ScriptShaper> makeUseShaper(Script script);
std::unique_ptr<ScriptShaper> makeThaiShaper(Script script);

// Arabic joining: each letter's form in Item::action (HarfBuzz's order: 0
// isol, 1 fina, 2 fin2, 3 fin3, 4 medi, 5 med2, 6 init, 7 none), and the
// masks of those forms' features.
void arabicJoining(Run& run);
[[nodiscard]] std::array<std::uint32_t, 8> arabicFormMasks(const Map& map);
// Pauses some shapers share (_hb_clear_substitution_flags, hb_syllabic_clear_var).
void clearSubstitutionFlags(Run& run);
void clearSyllables(Run& run);
// The modified combining class of a mark (0 for anything else).
[[nodiscard]] inline std::uint8_t combiningClassOf(const Item& it) { return isUnicodeMark(it) ? it.ccc : 0; }

// Each letter's syllable (Item::syllable) from its category (Item::category).
enum class Grammar : std::uint8_t;
void findRunSyllables(Run& run, Grammar grammar);
// HarfBuzz's buffer sort: a stable insertion sort that merges the clusters of what moved.
void sortMerging(Run& run, std::size_t start, std::size_t end, bool (*less)(const Item&, const Item&));

// The vowel sequences that look like another vowel get a dotted circle between them.
void preprocessVowelConstraints(Run& run);

[[nodiscard]] constexpr std::uint32_t tag(const char (&t)[5]) {
    return (static_cast<std::uint32_t>(static_cast<unsigned char>(t[0])) << 24) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(t[1])) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(t[2])) << 8) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(t[3]));
}

} // namespace px::text::detail

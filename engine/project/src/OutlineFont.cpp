#include "px/project/OutlineFont.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <stdexcept>

namespace px::project {

bool GlyphSet::contains(GlyphId glyph) const {
    const auto it = std::upper_bound(ranges.begin(), ranges.end(), glyph,
                                     [](GlyphId g, const GlyphRange& r) { return g < r.first; });
    return it != ranges.begin() && glyph <= std::prev(it)->last;
}

std::uint16_t PairClasses::classOf(const std::vector<ClassRange>& classes, GlyphId glyph) {
    const auto it = std::upper_bound(classes.begin(), classes.end(), glyph,
                                     [](GlyphId g, const ClassRange& r) { return g < r.first; });
    return it != classes.begin() && glyph <= std::prev(it)->last ? std::prev(it)->cls : 0;
}

bool isPositioning(LookupKind kind) { return static_cast<int>(kind) > 10; }

std::string tagName(std::uint32_t t) {
    std::string s;
    for (int shift = 24; shift >= 0; shift -= 8) {
        const char c = static_cast<char>((t >> shift) & 0xFF);
        s += c >= 0x20 && c < 0x7F ? c : '?';
    }
    return s;
}

int OutlineFont::glyphOf(char32_t codepoint) const {
    const auto it = std::lower_bound(characters.begin(), characters.end(), codepoint,
                                     [](const CharacterGlyph& g, char32_t c) { return g.codepoint < c; });
    if (it == characters.end() || it->codepoint != codepoint || it->glyph >= glyphs.size()) return -1;
    return it->glyph;
}

const OutlineGlyph* OutlineFont::find(char32_t codepoint) const {
    const int g = glyphOf(codepoint);
    return g >= 0 ? &glyphs[static_cast<std::size_t>(g)] : nullptr;
}

void OutlineFont::mapCharacters() {
    characters.clear();
    for (std::size_t i = 0; i < glyphs.size() && i <= 0xFFFF; ++i) {
        if (glyphs[i].codepoint != 0) characters.push_back({glyphs[i].codepoint, static_cast<GlyphId>(i)});
    }
    std::stable_sort(characters.begin(), characters.end(),
                     [](const CharacterGlyph& a, const CharacterGlyph& b) { return a.codepoint < b.codepoint; });
    characters.erase(
        std::unique(characters.begin(), characters.end(),
                    [](const CharacterGlyph& a, const CharacterGlyph& b) { return a.codepoint == b.codepoint; }),
        characters.end());
}

std::size_t OutlineFont::kerningPairs() const {
    std::size_t n = 0;
    for (const Lookup& l : shaping.positions) {
        if (l.kind != LookupKind::PairPosition) continue;
        for (const Subtable& s : l.subtables) {
            n += s.pairs.size();
            for (const PairClasses& c : s.pairClasses) {
                for (const PositionValue& v : c.values)
                    n += v.empty() ? 0 : 1;
            }
        }
    }
    return n;
}

void packOutline(const OutlineGlyph& box, std::span<const OutlineCommand> steps, std::vector<std::uint8_t>& out) {
    // The kinds, four to a byte (the first in the lowest bits).
    for (std::size_t i = 0; i < steps.size(); i += 4) {
        std::uint8_t b = 0;
        for (std::size_t k = 0; k < 4 && i + k < steps.size(); ++k)
            b = static_cast<std::uint8_t>(b | (static_cast<unsigned>(steps[i + k].kind) << (2 * k)));
        out.push_back(b);
    }
    int px = box.xMin;
    int py = box.yMin;
    const auto put = [&](int v) {
        // Zigzag: small differences either way take one byte.
        std::uint32_t z = v >= 0 ? static_cast<std::uint32_t>(v) << 1 : (static_cast<std::uint32_t>(-v) << 1) - 1;
        while (z >= 0x80) {
            out.push_back(static_cast<std::uint8_t>((z & 0x7F) | 0x80));
            z >>= 7;
        }
        out.push_back(static_cast<std::uint8_t>(z));
    };
    const auto point = [&](int x, int y) {
        put(x - px);
        put(y - py);
        px = x;
        py = y;
    };
    for (const OutlineCommand& c : steps) {
        if (c.kind == OutlineCommand::Kind::Curve) point(c.cx, c.cy);
        point(c.x, c.y);
    }
}

std::string unpackOutline(std::span<const std::uint8_t> bytes, std::size_t& pos, std::size_t count,
                          const OutlineGlyph& box, std::vector<OutlineCommand>& out) {
    out.clear();
    if (count > kMaxOutlineCommands) return std::format("{} outline steps; at most {}", count, kMaxOutlineCommands);
    const std::size_t kindBytes = (count + 3) / 4;
    if (kindBytes > bytes.size() - std::min(pos, bytes.size())) return "the file ends inside its outline";
    out.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        const unsigned kind = (bytes[pos + i / 4] >> (2 * (i % 4))) & 3u;
        if (kind > 2) return "an unknown outline step";
        out[i].kind = static_cast<OutlineCommand::Kind>(kind);
    }
    // Bits after the last step are zero, so each outline has one way to be written.
    if (count % 4 != 0 && (bytes[pos + kindBytes - 1] >> (2 * (count % 4))) != 0) return "stray bits after its steps";
    if (count > 0 && out[0].kind != OutlineCommand::Kind::Move) return "an outline that does not start with a move";
    pos += kindBytes;
    int px = box.xMin;
    int py = box.yMin;
    std::string problem;
    const auto get = [&]() -> int {
        std::uint32_t z = 0;
        for (int shift = 0; shift < 21; shift += 7) {
            if (pos >= bytes.size()) {
                problem = "the file ends inside its outline";
                return 0;
            }
            const std::uint8_t b = bytes[pos++];
            z |= static_cast<std::uint32_t>(b & 0x7F) << shift;
            if ((b & 0x80) == 0) {
                if (b == 0 && shift > 0) problem = "a point written in more bytes than it needs";
                return (z & 1) != 0 ? -static_cast<int>((z + 1) >> 1) : static_cast<int>(z >> 1);
            }
        }
        problem = "a point written in more than three bytes";
        return 0;
    };
    // Every point inside the letter's box: the drawing code relies on it.
    const auto point = [&](std::int16_t& x, std::int16_t& y) {
        const int nx = px + get();
        const int ny = py + get();
        if (!problem.empty()) return false;
        if (nx < box.xMin || nx > box.xMax || ny < box.yMin || ny > box.yMax) {
            problem = "an outline point outside its box";
            return false;
        }
        x = static_cast<std::int16_t>(nx);
        y = static_cast<std::int16_t>(ny);
        px = nx;
        py = ny;
        return true;
    };
    for (OutlineCommand& c : out) {
        if (c.kind == OutlineCommand::Kind::Curve && !point(c.cx, c.cy)) break;
        if (!point(c.x, c.y)) break;
    }
    if (!problem.empty()) out.clear();
    return problem;
}

std::span<const OutlineCommand> OutlineFont::outline(GlyphId glyph, std::vector<OutlineCommand>& scratch) const {
    if (glyph >= glyphs.size()) return {};
    const OutlineGlyph& g = glyphs[glyph];
    if (!g.commands.empty() || g.packedSteps == 0) return g.commands;
    std::size_t pos = g.packedAt;
    // Checked when the font was read; a font changed in memory since is drawn blank, not read past its end.
    if (!unpackOutline(packed, pos, g.packedSteps, g, scratch).empty()) scratch.clear();
    return scratch;
}

bool isOutlineFontPath(std::string_view path) { return path.ends_with(".pxfont"); }

bool isOutlineFont(const assets::AssetRegistry& assets, assets::AssetId id) {
    const auto* entry = assets.find(id);
    return entry != nullptr && entry->type == assets::AssetType::Font && isOutlineFontPath(entry->path);
}

Result<OutlineFont> loadOutlineFont(const IFileSystem& fs, const assets::AssetRegistry& assets, assets::AssetId id) {
    const auto* entry = assets.find(id);
    if (entry == nullptr) return makeError(ErrorCode::NotFound, "Font {} is not in the project", id.toString());
    if (entry->type != assets::AssetType::Font || !isOutlineFontPath(entry->path)) {
        return makeError(ErrorCode::InvalidArgument, "Asset '{}' is not an outline font", entry->name);
    }
    auto bytes = fs.readBinary(entry->path);
    if (!bytes) return bytes.error();
    return decodeOutlineFont(bytes.value(), fs.describe(entry->path));
}

namespace {

constexpr std::array<std::uint8_t, 4> kMagic{'P', 'X', 'O', 'F'};
constexpr std::size_t kMaxSequence = 64; // letters in one context rule's part, one multiple substitution, one ligature
constexpr std::size_t kMaxMarkClasses = 1024;
constexpr std::size_t kMaxComponents = 64;
constexpr std::size_t kMaxClassValues = 1u << 20;

class Writer {
public:
    void u8(std::uint32_t v) { m_out.push_back(static_cast<std::uint8_t>(v)); }
    void u16(std::uint32_t v) {
        u8(v & 0xFF);
        u8((v >> 8) & 0xFF);
    }
    void i16(int v) { u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(v))); }
    void u32(std::uint32_t v) {
        u16(v & 0xFFFF);
        u16(v >> 16);
    }
    void count(std::size_t n) { u32(static_cast<std::uint32_t>(n)); }
    void bytes(std::string_view s) { m_out.insert(m_out.end(), s.begin(), s.end()); }
    void raw(std::span<const std::uint8_t> s) { m_out.insert(m_out.end(), s.begin(), s.end()); }
    void value(const PositionValue& v) {
        i16(v.x);
        i16(v.y);
        i16(v.advance);
    }
    void anchor(const Anchor& a) {
        u8(a.present ? 1 : 0);
        if (a.present) {
            i16(a.x);
            i16(a.y);
        }
    }
    std::vector<std::uint8_t> take() { return std::move(m_out); }

private:
    std::vector<std::uint8_t> m_out;
};

// Every read is checked against the end; a mistake throws with what and where.
class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> bytes) : m_bytes(bytes) {}
    std::uint32_t u8(const char* what) {
        need(1, what);
        return m_bytes[m_at++];
    }
    std::uint32_t u16(const char* what) {
        need(2, what);
        const std::uint32_t v = m_bytes[m_at] | (static_cast<std::uint32_t>(m_bytes[m_at + 1]) << 8);
        m_at += 2;
        return v;
    }
    int i16(const char* what) { return static_cast<std::int16_t>(static_cast<std::uint16_t>(u16(what))); }
    std::uint32_t u32(const char* what) {
        const std::uint32_t lo = u16(what);
        return lo | (u16(what) << 16);
    }
    [[nodiscard]] std::size_t position() const { return m_at; }
    void skip(std::size_t n) {
        need(n, "a letter's outline");
        m_at += n;
    }
    std::string text(std::size_t n, const char* what) {
        need(n, what);
        std::string s(reinterpret_cast<const char*>(m_bytes.data() + m_at), n);
        m_at += n;
        return s;
    }
    // A count of things of at least `minBytes` each: refused before anything
    // is reserved for it when the rest of the file cannot hold them.
    std::size_t count(std::size_t limit, std::size_t minBytes, const char* what) {
        const std::uint32_t n = u32(what);
        if (n > limit) throw std::runtime_error(std::format("{}: {} of them; at most {}", what, n, limit));
        if (static_cast<std::uint64_t>(n) * minBytes > remaining()) {
            throw std::runtime_error(std::format("the file ends inside {}", what));
        }
        return n;
    }
    std::size_t smallCount(std::size_t limit, std::size_t minBytes, const char* what) {
        const std::uint32_t n = u8(what);
        if (n > limit) throw std::runtime_error(std::format("{}: {} of them; at most {}", what, n, limit));
        if (static_cast<std::uint64_t>(n) * minBytes > remaining()) {
            throw std::runtime_error(std::format("the file ends inside {}", what));
        }
        return n;
    }
    [[nodiscard]] bool atEnd() const { return m_at == m_bytes.size(); }
    [[nodiscard]] std::size_t remaining() const { return m_bytes.size() - m_at; }

private:
    void need(std::size_t n, const char* what) const {
        if (m_bytes.size() - m_at < n) throw std::runtime_error(std::format("the file ends inside {}", what));
    }
    std::span<const std::uint8_t> m_bytes;
    std::size_t m_at = 0;
};

[[noreturn]] void bad(const std::string& message) { throw std::runtime_error(message); }

bool validCodepoint(std::uint32_t c) { return c <= 0x10FFFF && !(c >= 0xD800 && c <= 0xDFFF); }

std::string glyphName(char32_t c) { return std::format("the letter U+{:04X}", static_cast<std::uint32_t>(c)); }

// --- writing the rules ---

void writeRule(Writer& w, const ContextRule& r) {
    for (const auto* part : {&r.backtrack, &r.input, &r.lookahead}) {
        w.u8(static_cast<std::uint32_t>(part->size()));
        for (std::uint16_t s : *part)
            w.u16(s);
    }
    w.u8(static_cast<std::uint32_t>(r.lookups.size()));
    for (const NestedLookup& n : r.lookups) {
        w.u16(n.position);
        w.u16(n.lookup);
    }
}

void writeSubtable(Writer& w, LookupKind kind, const Subtable& s) {
    switch (kind) {
    case LookupKind::Single:
        w.count(s.singles.size());
        for (const auto& [from, to] : s.singles) {
            w.u16(from);
            w.u16(to);
        }
        break;
    case LookupKind::Multiple:
        w.count(s.sequences.size());
        for (const auto& [from, to] : s.sequences) {
            w.u16(from);
            w.u8(static_cast<std::uint32_t>(to.size()));
            for (GlyphId g : to)
                w.u16(g);
        }
        break;
    case LookupKind::Ligature:
        w.count(s.ligatures.size());
        for (const LigatureRule& l : s.ligatures) {
            w.u16(l.glyph);
            w.u8(static_cast<std::uint32_t>(l.components.size()));
            for (GlyphId g : l.components)
                w.u16(g);
        }
        break;
    case LookupKind::Context:
    case LookupKind::ContextPosition:
        w.count(s.rules.size());
        for (const ContextRule& r : s.rules)
            writeRule(w, r);
        break;
    case LookupKind::ReverseChain:
        writeRule(w, s.rules.empty() ? ContextRule{} : s.rules.front());
        w.count(s.singles.size());
        for (const auto& [from, to] : s.singles) {
            w.u16(from);
            w.u16(to);
        }
        break;
    case LookupKind::SinglePosition:
        w.count(s.values.size());
        for (const auto& [g, v] : s.values) {
            w.u16(g);
            w.value(v);
        }
        break;
    case LookupKind::PairPosition:
        w.count(s.pairs.size());
        for (const PairRule& p : s.pairs) {
            w.u16(p.first);
            w.u16(p.second);
            w.value(p.a);
            w.value(p.b);
        }
        w.u8((s.pairClasses.empty() ? 0 : 1) | (s.skipSecond ? 2 : 0));
        if (!s.pairClasses.empty()) {
            const PairClasses& c = s.pairClasses.front();
            w.u16(c.coverage);
            w.u16(c.firstCount);
            w.u16(c.secondCount);
            for (const auto* classes : {&c.firstClasses, &c.secondClasses}) {
                w.count(classes->size());
                for (const ClassRange& r : *classes) {
                    w.u16(r.first);
                    w.u16(r.last);
                    w.u16(r.cls);
                }
            }
            for (const PositionValue& v : c.values)
                w.value(v);
        }
        break;
    case LookupKind::Cursive:
        w.count(s.cursive.size());
        for (const CursiveGlyph& c : s.cursive) {
            w.u16(c.glyph);
            w.anchor(c.entry);
            w.anchor(c.exit);
        }
        break;
    case LookupKind::MarkToBase:
    case LookupKind::MarkToLigature:
    case LookupKind::MarkToMark:
        w.u16(s.markClasses);
        w.count(s.marks.size());
        for (const MarkGlyph& m : s.marks) {
            w.u16(m.glyph);
            w.u16(m.cls);
            w.anchor(m.anchor);
        }
        w.count(s.bases.size());
        for (const BaseGlyph& b : s.bases) {
            w.u16(b.glyph);
            w.u16(b.components);
            for (const Anchor& a : b.anchors)
                w.anchor(a);
        }
        break;
    }
}

void writeScripts(Writer& w, const std::vector<ScriptFeatures>& scripts) {
    w.u16(static_cast<std::uint32_t>(scripts.size()));
    for (const ScriptFeatures& s : scripts) {
        w.u32(s.tag);
        w.u16(static_cast<std::uint32_t>(s.features.size()));
        for (const FeatureLookups& f : s.features) {
            w.u32(f.tag);
            w.u16(static_cast<std::uint32_t>(f.lookups.size()));
            for (std::uint16_t l : f.lookups)
                w.u16(l);
        }
    }
}

// --- reading the rules, checking every number ---

class RuleReader {
public:
    RuleReader(Reader& r, std::size_t glyphCount) : m_r(r), m_glyphs(glyphCount) {}

    GlyphId glyph(const char* what) {
        const std::uint32_t g = m_r.u16(what);
        if (g >= m_glyphs) bad(std::format("{} names letter {}; the font has {}", what, g, m_glyphs));
        return static_cast<GlyphId>(g);
    }
    std::uint16_t set(const char* what) {
        const std::uint32_t s = m_r.u16(what);
        if (s >= m_sets) bad(std::format("{} names set {}; there are {}", what, s, m_sets));
        return static_cast<std::uint16_t>(s);
    }
    PositionValue value() {
        PositionValue v;
        v.x = static_cast<std::int16_t>(m_r.i16("a move"));
        v.y = static_cast<std::int16_t>(m_r.i16("a move"));
        v.advance = static_cast<std::int16_t>(m_r.i16("a move"));
        return v;
    }
    Anchor anchor() {
        Anchor a;
        const std::uint32_t present = m_r.u8("an anchor");
        if (present > 1) bad("an anchor is neither there nor missing");
        a.present = present == 1;
        if (a.present) {
            a.x = static_cast<std::int16_t>(m_r.i16("an anchor"));
            a.y = static_cast<std::int16_t>(m_r.i16("an anchor"));
        }
        return a;
    }

    std::vector<GlyphSet> sets() {
        const std::size_t n = m_r.count(0xFFFF, 2, "the sets of letters");
        std::vector<GlyphSet> out(n);
        for (GlyphSet& s : out) {
            const std::uint32_t ranges = m_r.u16("a set of letters");
            if (static_cast<std::uint64_t>(ranges) * 4 > m_r.remaining()) bad("the file ends inside a set of letters");
            s.ranges.reserve(ranges);
            for (std::uint32_t i = 0; i < ranges; ++i) {
                GlyphRange r{glyph("a set of letters"), glyph("a set of letters")};
                if (r.first > r.last) bad("a set of letters has a range that ends before it starts");
                if (!s.ranges.empty() && r.first <= s.ranges.back().last) {
                    bad("a set of letters has ranges out of order or overlapping");
                }
                s.ranges.push_back(r);
            }
        }
        m_sets = out.size();
        return out;
    }

    std::vector<Lookup> lookups(bool positioning) {
        const std::uint32_t n = m_r.u16("the number of rules");
        if (static_cast<std::uint64_t>(n) * 7 > m_r.remaining()) bad("the file ends inside the rules");
        m_lookupCount = n;
        std::vector<Lookup> out(n);
        for (Lookup& l : out) {
            const std::uint32_t kind = m_r.u8("a rule's kind");
            static constexpr std::array kKinds{1, 2, 4, 6, 8, 11, 12, 13, 14, 15, 16, 18};
            if (std::find(kKinds.begin(), kKinds.end(), static_cast<int>(kind)) == kKinds.end()) {
                bad(std::format("a rule is of an unknown kind ({})", kind));
            }
            l.kind = static_cast<LookupKind>(kind);
            if (isPositioning(l.kind) != positioning) {
                bad(positioning ? "a rule that moves letters changes them" : "a rule that changes letters moves them");
            }
            l.flags = static_cast<std::uint16_t>(m_r.u16("a rule's flags"));
            const std::uint32_t filter = m_r.u16("a rule's marks");
            if (filter != kNoSet && filter >= m_sets) bad("a rule names a set of marks that is not there");
            l.markFilter = static_cast<std::uint16_t>(filter);
            const std::uint32_t subtables = m_r.u16("a rule's parts");
            if (subtables > 1024) bad("a rule has more than 1024 parts");
            if (static_cast<std::uint64_t>(subtables) * 4 > m_r.remaining()) bad("the file ends inside a rule");
            l.subtables.resize(subtables);
            for (Subtable& s : l.subtables)
                subtable(l.kind, s);
        }
        return out;
    }

    std::vector<ScriptFeatures> scripts(std::size_t lookupCount) {
        const std::uint32_t n = m_r.u16("the scripts");
        if (static_cast<std::uint64_t>(n) * 6 > m_r.remaining()) bad("the file ends inside the scripts");
        std::vector<ScriptFeatures> out(n);
        for (ScriptFeatures& s : out) {
            s.tag = m_r.u32("a script");
            const std::uint32_t features = m_r.u16("a script's features");
            if (static_cast<std::uint64_t>(features) * 6 > m_r.remaining()) bad("the file ends inside a script");
            s.features.resize(features);
            for (FeatureLookups& f : s.features) {
                f.tag = m_r.u32("a feature");
                const std::uint32_t count = m_r.u16("a feature's rules");
                if (static_cast<std::uint64_t>(count) * 2 > m_r.remaining()) bad("the file ends inside a feature");
                f.lookups.reserve(count);
                for (std::uint32_t i = 0; i < count; ++i) {
                    const std::uint32_t l = m_r.u16("a feature's rule");
                    if (l >= lookupCount) bad(std::format("feature {} names a rule that is not there", tagName(f.tag)));
                    f.lookups.push_back(static_cast<std::uint16_t>(l));
                }
            }
        }
        return out;
    }

private:
    ContextRule rule() {
        ContextRule r;
        for (auto* part : {&r.backtrack, &r.input, &r.lookahead}) {
            const std::size_t n = m_r.smallCount(kMaxSequence, 2, "a rule's letters");
            part->reserve(n);
            for (std::size_t i = 0; i < n; ++i)
                part->push_back(set("a rule's letters"));
        }
        if (r.input.empty()) bad("a rule has no letters to start at");
        const std::size_t n = m_r.smallCount(kMaxSequence, 4, "a rule's inner rules");
        for (std::size_t i = 0; i < n; ++i) {
            NestedLookup nested;
            nested.position = static_cast<std::uint16_t>(m_r.u16("a rule's inner rule"));
            nested.lookup = static_cast<std::uint16_t>(m_r.u16("a rule's inner rule"));
            if (nested.position >= r.input.size()) bad("a rule's inner rule is past its letters");
            if (nested.lookup >= m_lookupCount) bad("a rule names an inner rule that is not there");
            r.lookups.push_back(nested);
        }
        return r;
    }

    std::vector<std::pair<GlyphId, GlyphId>> singles() {
        const std::size_t n = m_r.count(0xFFFF, 4, "a rule's letters");
        std::vector<std::pair<GlyphId, GlyphId>> out;
        out.reserve(n);
        for (std::size_t i = 0; i < n; ++i) {
            const GlyphId from = glyph("a rule's letter");
            const GlyphId to = glyph("a rule's letter");
            if (!out.empty() && out.back().first >= from) bad("a rule's letters are out of order or there twice");
            out.emplace_back(from, to);
        }
        return out;
    }

    void subtable(LookupKind kind, Subtable& s) {
        switch (kind) {
        case LookupKind::Single: s.singles = singles(); break;
        case LookupKind::Multiple: {
            const std::size_t n = m_r.count(0xFFFF, 3, "a rule's letters");
            s.sequences.reserve(n);
            for (std::size_t i = 0; i < n; ++i) {
                const GlyphId from = glyph("a rule's letter");
                if (!s.sequences.empty() && s.sequences.back().first >= from) {
                    bad("a rule's letters are out of order or there twice");
                }
                const std::size_t count = m_r.smallCount(kMaxSequence, 2, "a rule's letters");
                std::vector<GlyphId> to;
                for (std::size_t k = 0; k < count; ++k)
                    to.push_back(glyph("a rule's letter"));
                s.sequences.emplace_back(from, std::move(to));
            }
            break;
        }
        case LookupKind::Ligature: {
            const std::size_t n = m_r.count(0xFFFF, 5, "a rule's ligatures");
            s.ligatures.reserve(n);
            for (std::size_t i = 0; i < n; ++i) {
                LigatureRule l;
                l.glyph = glyph("a ligature");
                const std::size_t count = m_r.smallCount(kMaxSequence, 2, "a ligature's letters");
                if (count < 1) bad("a ligature has no letters");
                for (std::size_t k = 0; k < count; ++k)
                    l.components.push_back(glyph("a ligature's letter"));
                if (!s.ligatures.empty() && s.ligatures.back().components.front() > l.components.front()) {
                    bad("a rule's ligatures are out of order");
                }
                s.ligatures.push_back(std::move(l));
            }
            break;
        }
        case LookupKind::Context:
        case LookupKind::ContextPosition: {
            const std::size_t n = m_r.count(0xFFFF, 4, "a rule's cases");
            s.rules.reserve(n);
            for (std::size_t i = 0; i < n; ++i)
                s.rules.push_back(rule());
            break;
        }
        case LookupKind::ReverseChain: {
            ContextRule r = rule();
            if (r.input.size() != 1 || !r.lookups.empty())
                bad("a backwards rule must start at one letter and hold no rules");
            s.rules.push_back(std::move(r));
            s.singles = singles();
            break;
        }
        case LookupKind::SinglePosition: {
            const std::size_t n = m_r.count(0xFFFF, 8, "a rule's letters");
            s.values.reserve(n);
            for (std::size_t i = 0; i < n; ++i) {
                const GlyphId g = glyph("a rule's letter");
                if (!s.values.empty() && s.values.back().first >= g)
                    bad("a rule's letters are out of order or there twice");
                s.values.emplace_back(g, value());
            }
            break;
        }
        case LookupKind::PairPosition: {
            const std::size_t n = m_r.count(1u << 22, 16, "kerning pairs");
            s.pairs.reserve(n);
            for (std::size_t i = 0; i < n; ++i) {
                PairRule p;
                p.first = glyph("a kerning pair");
                p.second = glyph("a kerning pair");
                p.a = value();
                p.b = value();
                if (!s.pairs.empty()) {
                    const PairRule& q = s.pairs.back();
                    if (q.first > p.first || (q.first == p.first && q.second >= p.second)) {
                        bad("kerning pairs are out of order or there twice");
                    }
                }
                s.pairs.push_back(p);
            }
            const std::uint32_t pairFlags = m_r.u8("kerning classes");
            if (pairFlags > 3) bad("kerning pairs have unknown flags");
            s.skipSecond = (pairFlags & 2) != 0;
            if ((pairFlags & 1) != 0) {
                PairClasses c;
                c.coverage = set("kerning classes");
                c.firstCount = static_cast<std::uint16_t>(m_r.u16("kerning classes"));
                c.secondCount = static_cast<std::uint16_t>(m_r.u16("kerning classes"));
                if (c.firstCount == 0 || c.secondCount == 0) bad("kerning classes must have at least one class each");
                if (static_cast<std::size_t>(c.firstCount) * c.secondCount > kMaxClassValues) {
                    bad("kerning classes have too many values");
                }
                for (auto [classes, count] :
                     {std::pair{&c.firstClasses, c.firstCount}, std::pair{&c.secondClasses, c.secondCount}}) {
                    const std::size_t ranges = m_r.count(0xFFFF, 6, "kerning classes");
                    classes->reserve(ranges);
                    for (std::size_t i = 0; i < ranges; ++i) {
                        ClassRange r;
                        r.first = glyph("a kerning class");
                        r.last = glyph("a kerning class");
                        r.cls = static_cast<std::uint16_t>(m_r.u16("a kerning class"));
                        if (r.first > r.last || r.cls >= count) bad("a kerning class is out of range");
                        if (!classes->empty() && r.first <= classes->back().last) {
                            bad("kerning classes are out of order or overlapping");
                        }
                        classes->push_back(r);
                    }
                }
                const std::size_t values = static_cast<std::size_t>(c.firstCount) * c.secondCount * 2;
                if (values * 6 > m_r.remaining()) bad("the file ends inside kerning classes");
                c.values.reserve(values);
                for (std::size_t i = 0; i < values; ++i)
                    c.values.push_back(value());
                s.pairClasses.push_back(std::move(c));
            }
            break;
        }
        case LookupKind::Cursive: {
            const std::size_t n = m_r.count(0xFFFF, 4, "joined letters");
            s.cursive.reserve(n);
            for (std::size_t i = 0; i < n; ++i) {
                CursiveGlyph c;
                c.glyph = glyph("a joined letter");
                if (!s.cursive.empty() && s.cursive.back().glyph >= c.glyph) bad("joined letters are out of order");
                c.entry = anchor();
                c.exit = anchor();
                s.cursive.push_back(c);
            }
            break;
        }
        case LookupKind::MarkToBase:
        case LookupKind::MarkToLigature:
        case LookupKind::MarkToMark: {
            s.markClasses = static_cast<std::uint16_t>(m_r.u16("mark classes"));
            if (s.markClasses == 0 || s.markClasses > kMaxMarkClasses)
                bad("a rule for marks has no or too many classes");
            const std::size_t marks = m_r.count(0xFFFF, 5, "marks");
            s.marks.reserve(marks);
            for (std::size_t i = 0; i < marks; ++i) {
                MarkGlyph m;
                m.glyph = glyph("a mark");
                if (!s.marks.empty() && s.marks.back().glyph >= m.glyph) bad("marks are out of order or there twice");
                m.cls = static_cast<std::uint16_t>(m_r.u16("a mark's class"));
                if (m.cls >= s.markClasses) bad("a mark's class is out of range");
                m.anchor = anchor();
                s.marks.push_back(m);
            }
            const std::size_t bases = m_r.count(0xFFFF, 4, "letters marks go on");
            s.bases.reserve(bases);
            for (std::size_t i = 0; i < bases; ++i) {
                BaseGlyph b;
                b.glyph = glyph("a letter marks go on");
                if (!s.bases.empty() && s.bases.back().glyph >= b.glyph) bad("letters marks go on are out of order");
                b.components = static_cast<std::uint16_t>(m_r.u16("a ligature's parts"));
                if (b.components < 1 || b.components > kMaxComponents ||
                    (kind != LookupKind::MarkToLigature && b.components != 1)) {
                    bad("a letter marks go on has a wrong number of parts");
                }
                const std::size_t anchors = static_cast<std::size_t>(b.components) * s.markClasses;
                if (anchors > m_r.remaining()) bad("the file ends inside a letter marks go on");
                b.anchors.reserve(anchors);
                for (std::size_t k = 0; k < anchors; ++k)
                    b.anchors.push_back(anchor());
                s.bases.push_back(std::move(b));
            }
            break;
        }
        }
    }

    Reader& m_r;
    std::size_t m_glyphs = 0;
    std::size_t m_sets = 0;
    std::size_t m_lookupCount = 0;
};

void readOutline(Reader& r, OutlineGlyph& g, const std::string& name) {
    g.advance = static_cast<std::int16_t>(r.i16("a letter's advance"));
    g.xMin = static_cast<std::int16_t>(r.i16("a letter's box"));
    g.yMin = static_cast<std::int16_t>(r.i16("a letter's box"));
    g.xMax = static_cast<std::int16_t>(r.i16("a letter's box"));
    g.yMax = static_cast<std::int16_t>(r.i16("a letter's box"));
    if (g.xMin > g.xMax || g.yMin > g.yMax) bad(std::format("{} has an upside-down box", name));
}

void readCommands(Reader& r, OutlineGlyph& g, const std::string& name) {
    const std::uint32_t count = r.u16("a letter's outline");
    if (count > kMaxOutlineCommands) {
        bad(std::format("{} has {} outline steps; at most {}", name, count, kMaxOutlineCommands));
    }
    if (static_cast<std::uint64_t>(count) * 5 > r.remaining()) bad("the file ends inside a letter's outline");
    g.commands.reserve(count);
    for (std::uint32_t k = 0; k < count; ++k) {
        OutlineCommand cmd;
        const std::uint32_t kind = r.u8("an outline step");
        if (kind > 2) bad(std::format("{} has an unknown outline step ({})", name, kind));
        cmd.kind = static_cast<OutlineCommand::Kind>(kind);
        if (k == 0 && cmd.kind != OutlineCommand::Kind::Move) {
            bad(std::format("{}'s outline does not start with a move", name));
        }
        cmd.x = static_cast<std::int16_t>(r.i16("an outline point"));
        cmd.y = static_cast<std::int16_t>(r.i16("an outline point"));
        if (cmd.kind == OutlineCommand::Kind::Curve) {
            cmd.cx = static_cast<std::int16_t>(r.i16("an outline point"));
            cmd.cy = static_cast<std::int16_t>(r.i16("an outline point"));
        }
        // Every point inside the letter's box: the drawing code relies on it.
        const auto inside = [&](int x, int y) { return x >= g.xMin && x <= g.xMax && y >= g.yMin && y <= g.yMax; };
        if (!inside(cmd.x, cmd.y) || (cmd.kind == OutlineCommand::Kind::Curve && !inside(cmd.cx, cmd.cy))) {
            bad(std::format("{} has an outline point outside its box", name));
        }
        g.commands.push_back(cmd);
    }
}

// Version 1 (0.47.0): letters by character, and kerning pairs between characters.
void readVersion1(Reader& r, OutlineFont& font) {
    const std::uint32_t glyphCount = r.u32("the number of letters");
    const std::uint32_t kernCount = r.u32("the number of kerning pairs");
    const std::uint32_t sourceLength = r.u32("the length of its source");
    if (glyphCount > kMaxOutlineGlyphs)
        bad(std::format("it has {} letters; at most {}", glyphCount, kMaxOutlineGlyphs));
    if (kernCount > kMaxOutlineKerning) {
        bad(std::format("it has {} kerning pairs; at most {}", kernCount, kMaxOutlineKerning));
    }
    if (sourceLength > 4096) bad("its source text is longer than 4096 bytes");
    font.source = r.text(sourceLength, "its source");
    if (static_cast<std::uint64_t>(glyphCount) * 15 > r.remaining()) bad("the file ends inside its letters");
    font.glyphs.reserve(glyphCount);
    for (std::uint32_t i = 0; i < glyphCount; ++i) {
        OutlineGlyph g;
        const std::uint32_t c = r.u32("a letter");
        if (!validCodepoint(c)) bad(std::format("letter {} is not a character (U+{:X})", i + 1, c));
        g.codepoint = static_cast<char32_t>(c);
        if (!font.glyphs.empty() && font.glyphs.back().codepoint >= g.codepoint) {
            bad(std::format("{} is out of order or there twice", glyphName(g.codepoint)));
        }
        const std::string name = glyphName(g.codepoint);
        readOutline(r, g, name);
        readCommands(r, g, name);
        font.glyphs.push_back(std::move(g));
    }
    font.mapCharacters();
    // The kerning pairs become one kerning rule.
    Subtable pairs;
    pairs.pairs.reserve(kernCount);
    std::pair<std::uint32_t, std::uint32_t> previous{0, 0};
    for (std::uint32_t i = 0; i < kernCount; ++i) {
        const std::uint32_t a = r.u32("a kerning pair");
        const std::uint32_t b = r.u32("a kerning pair");
        if (!validCodepoint(a) || !validCodepoint(b)) bad("a kerning pair names something that is not a character");
        const int value = r.i16("a kerning pair");
        const int ga = font.glyphOf(static_cast<char32_t>(a));
        const int gb = font.glyphOf(static_cast<char32_t>(b));
        if (i > 0 && (a < previous.first || (a == previous.first && b <= previous.second))) {
            bad("its kerning pairs are out of order or there twice");
        }
        previous = {a, b};
        // Letters are numbered in the order of their characters: the pairs stay sorted.
        if (ga < 0 || gb < 0) continue;
        PairRule p;
        p.first = static_cast<GlyphId>(ga);
        p.second = static_cast<GlyphId>(gb);
        p.a.advance = static_cast<std::int16_t>(value);
        pairs.pairs.push_back(p);
    }
    if (!pairs.pairs.empty()) {
        Lookup kern;
        kern.kind = LookupKind::PairPosition;
        kern.subtables.push_back(std::move(pairs));
        font.shaping.positions.push_back(std::move(kern));
        font.shaping.positionScripts.push_back({tag("DFLT"), {{tag("kern"), {0}}}});
    }
}

} // namespace

std::vector<std::uint8_t> encodeOutlineFont(const OutlineFont& font) {
    Writer w;
    for (std::uint8_t b : kMagic)
        w.u8(b);
    w.u16(kOutlineFontVersion);
    w.u16(static_cast<std::uint32_t>(font.unitsPerEm));
    w.i16(font.ascent);
    w.i16(font.descent);
    w.i16(font.lineGap);
    w.u8(font.smooth ? 1 : 0);
    w.u8(static_cast<std::uint32_t>(std::clamp(font.threshold, 1, 255)));
    w.u16(static_cast<std::uint32_t>(std::clamp(font.size, 1, kMaxOutlineSize)));
    w.count(font.glyphs.size());
    w.count(font.characters.size());
    w.count(font.source.size());
    w.bytes(font.source);
    std::vector<OutlineCommand> scratch;
    std::vector<std::uint8_t> packed;
    for (const OutlineGlyph& g : font.glyphs) {
        w.i16(g.advance);
        w.i16(g.xMin);
        w.i16(g.yMin);
        w.i16(g.xMax);
        w.i16(g.yMax);
        w.u8(static_cast<std::uint32_t>(g.kind));
        w.u8(g.markClass);
        const auto steps = font.outline(static_cast<GlyphId>(&g - font.glyphs.data()), scratch);
        w.u16(static_cast<std::uint32_t>(steps.size()));
        packed.clear();
        packOutline(g, steps, packed);
        w.raw(packed);
    }
    for (const CharacterGlyph& c : font.characters) {
        w.u32(c.codepoint);
        w.u16(c.glyph);
    }
    const ShapingTables& s = font.shaping;
    w.count(s.sets.size());
    for (const GlyphSet& set : s.sets) {
        w.u16(static_cast<std::uint32_t>(set.ranges.size()));
        for (const GlyphRange& r : set.ranges) {
            w.u16(r.first);
            w.u16(r.last);
        }
    }
    for (const auto* table : {&s.substitutions, &s.positions}) {
        w.u16(static_cast<std::uint32_t>(table->size()));
        for (const Lookup& l : *table) {
            w.u8(static_cast<std::uint32_t>(l.kind));
            w.u16(l.flags);
            w.u16(l.markFilter);
            w.u16(static_cast<std::uint32_t>(l.subtables.size()));
            for (const Subtable& sub : l.subtables)
                writeSubtable(w, l.kind, sub);
        }
    }
    writeScripts(w, s.substitutionScripts);
    writeScripts(w, s.positionScripts);
    return w.take();
}

std::uint64_t newOutlineFontSerial() {
    static std::atomic<std::uint64_t> next{1};
    return next.fetch_add(1);
}

Result<OutlineFont> decodeOutlineFont(std::span<const std::uint8_t> bytes, std::string_view sourceName) {
    try {
        if (bytes.size() > kMaxOutlineFontBytes) {
            bad(std::format("it is {} bytes; an outline font may have at most {}", bytes.size(), kMaxOutlineFontBytes));
        }
        Reader r(bytes);
        for (std::uint8_t b : kMagic) {
            if (r.u8("its first four bytes") != b) bad("it is not an outline font (it does not start with PXOF)");
        }
        const std::uint32_t version = r.u16("its version");
        if (version < 1 || version > static_cast<std::uint32_t>(kOutlineFontVersion)) {
            bad(std::format("it is version {}; this engine reads versions 1 to {} (update Project Pixel)", version,
                            kOutlineFontVersion));
        }
        OutlineFont font;
        font.unitsPerEm = static_cast<int>(r.u16("its units per em"));
        if (font.unitsPerEm < 16 || font.unitsPerEm > 16384) {
            bad(std::format("its units per em are {}; must be 16 to 16384", font.unitsPerEm));
        }
        font.ascent = r.i16("its ascent");
        font.descent = r.i16("its descent");
        font.lineGap = r.i16("its line gap");
        if (font.ascent < 0 || font.descent < 0 || font.lineGap < 0 || font.ascent + font.descent <= 0) {
            bad("its ascent, descent and line gap must not be negative, and a line must have a height");
        }
        const std::uint32_t smooth = r.u8("whether it is smooth");
        if (smooth > 1) bad("its smooth setting must be 0 or 1");
        font.smooth = smooth == 1;
        font.threshold = static_cast<int>(r.u8("its threshold"));
        if (font.threshold < 1) bad("its threshold must be 1 to 255");
        font.size = static_cast<int>(r.u16("its size"));
        if (font.size < 1 || font.size > kMaxOutlineSize) {
            bad(std::format("its size is {}; must be 1 to {}", font.size, kMaxOutlineSize));
        }
        if (version == 1) {
            readVersion1(r, font);
        } else {
            const std::uint32_t glyphCount = r.u32("the number of letters");
            const std::uint32_t characterCount = r.u32("the number of characters");
            const std::uint32_t sourceLength = r.u32("the length of its source");
            if (glyphCount > kMaxOutlineGlyphs) {
                bad(std::format("it has {} letters; at most {}", glyphCount, kMaxOutlineGlyphs));
            }
            if (characterCount > 0x110000) bad("it maps more characters than there are");
            if (sourceLength > 4096) bad("its source text is longer than 4096 bytes");
            font.source = r.text(sourceLength, "its source");
            // Each letter takes at least 14 bytes and each character 6.
            if (static_cast<std::uint64_t>(glyphCount) * 14 + static_cast<std::uint64_t>(characterCount) * 6 >
                r.remaining()) {
                bad("the file ends inside its letters");
            }
            font.glyphs.resize(glyphCount);
            std::vector<OutlineCommand> scratch;
            for (std::uint32_t i = 0; i < glyphCount; ++i) {
                OutlineGlyph& g = font.glyphs[i];
                const std::string name = std::format("letter {}", i);
                readOutline(r, g, name);
                const std::uint32_t kind = r.u8("a letter's kind");
                if (kind > 4) bad(std::format("{} is of an unknown kind ({})", name, kind));
                g.kind = static_cast<GlyphKind>(kind);
                g.markClass = static_cast<std::uint8_t>(r.u8("a letter's mark class"));
                if (version == 2) {
                    readCommands(r, g, name);
                } else {
                    const std::uint32_t steps = r.u16("a letter's outline");
                    const std::size_t at = r.position();
                    std::size_t pos = at;
                    const std::string problem = unpackOutline(bytes, pos, steps, g, scratch);
                    if (!problem.empty()) bad(std::format("{} has {}", name, problem));
                    if (steps > 0) {
                        g.packedAt = static_cast<std::uint32_t>(font.packed.size());
                        g.packedSteps = static_cast<std::uint16_t>(steps);
                        font.packed.insert(font.packed.end(), bytes.begin() + static_cast<std::ptrdiff_t>(at),
                                           bytes.begin() + static_cast<std::ptrdiff_t>(pos));
                    }
                    r.skip(pos - at);
                }
            }
            font.characters.reserve(characterCount);
            for (std::uint32_t i = 0; i < characterCount; ++i) {
                CharacterGlyph c;
                const std::uint32_t cp = r.u32("a character");
                if (!validCodepoint(cp)) bad(std::format("character {} is not a character (U+{:X})", i + 1, cp));
                c.codepoint = static_cast<char32_t>(cp);
                const std::uint32_t glyph = r.u16("a character's letter");
                if (glyph >= glyphCount)
                    bad(std::format("{} names a letter that is not there", glyphName(c.codepoint)));
                c.glyph = static_cast<GlyphId>(glyph);
                if (!font.characters.empty() && font.characters.back().codepoint >= c.codepoint) {
                    bad(std::format("{} is out of order or there twice", glyphName(c.codepoint)));
                }
                font.characters.push_back(c);
                OutlineGlyph& g = font.glyphs[glyph];
                if (g.codepoint == 0) g.codepoint = c.codepoint;
            }
            RuleReader rules(r, glyphCount);
            font.shaping.sets = rules.sets();
            font.shaping.substitutions = rules.lookups(false);
            font.shaping.positions = rules.lookups(true);
            // Each table's features name rules of that table.
            font.shaping.substitutionScripts = rules.scripts(font.shaping.substitutions.size());
            font.shaping.positionScripts = rules.scripts(font.shaping.positions.size());
        }
        if (!r.atEnd()) bad("there is more in the file after its end");
        font.serial = newOutlineFontSerial();
        return font;
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InvalidData, "{}: {}", sourceName, e.what());
    }
}

} // namespace px::project

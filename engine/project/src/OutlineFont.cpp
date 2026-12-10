#include "px/project/OutlineFont.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>

namespace px::project {

const OutlineGlyph* OutlineFont::find(char32_t codepoint) const {
    const auto it = std::lower_bound(glyphs.begin(), glyphs.end(), codepoint,
                                     [](const OutlineGlyph& g, char32_t c) { return g.codepoint < c; });
    return it != glyphs.end() && it->codepoint == codepoint ? &*it : nullptr;
}

int OutlineFont::kern(char32_t left, char32_t right) const {
    const auto it = std::lower_bound(kerning.begin(), kerning.end(), std::pair{left, right},
                                     [](const KerningPair& k, const std::pair<char32_t, char32_t>& p) {
                                         return k.left != p.first ? k.left < p.first : k.right < p.second;
                                     });
    return it != kerning.end() && it->left == left && it->right == right ? it->value : 0;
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
    void bytes(std::string_view s) { m_out.insert(m_out.end(), s.begin(), s.end()); }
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
    std::string text(std::size_t n, const char* what) {
        need(n, what);
        std::string s(reinterpret_cast<const char*>(m_bytes.data() + m_at), n);
        m_at += n;
        return s;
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
    w.u32(static_cast<std::uint32_t>(font.glyphs.size()));
    w.u32(static_cast<std::uint32_t>(font.kerning.size()));
    w.u32(static_cast<std::uint32_t>(font.source.size()));
    w.bytes(font.source);
    for (const OutlineGlyph& g : font.glyphs) {
        w.u32(g.codepoint);
        w.i16(g.advance);
        w.i16(g.xMin);
        w.i16(g.yMin);
        w.i16(g.xMax);
        w.i16(g.yMax);
        w.u16(static_cast<std::uint32_t>(g.commands.size()));
        for (const OutlineCommand& c : g.commands) {
            w.u8(static_cast<std::uint32_t>(c.kind));
            w.i16(c.x);
            w.i16(c.y);
            if (c.kind == OutlineCommand::Kind::Curve) {
                w.i16(c.cx);
                w.i16(c.cy);
            }
        }
    }
    for (const KerningPair& k : font.kerning) {
        w.u32(k.left);
        w.u32(k.right);
        w.i16(k.value);
    }
    return w.take();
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
        if (version != static_cast<std::uint32_t>(kOutlineFontVersion)) {
            bad(std::format("it is version {}; this engine reads version {} (update Project Pixel)", version,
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
        const std::uint32_t glyphCount = r.u32("the number of letters");
        const std::uint32_t kernCount = r.u32("the number of kerning pairs");
        const std::uint32_t sourceLength = r.u32("the length of its source");
        if (glyphCount > kMaxOutlineGlyphs) {
            bad(std::format("it has {} letters; at most {}", glyphCount, kMaxOutlineGlyphs));
        }
        if (kernCount > kMaxOutlineKerning) {
            bad(std::format("it has {} kerning pairs; at most {}", kernCount, kMaxOutlineKerning));
        }
        if (sourceLength > 4096) bad("its source text is longer than 4096 bytes");
        font.source = r.text(sourceLength, "its source");
        // Each letter takes at least 15 bytes: a count that the rest of the file
        // cannot hold is refused before anything is reserved for it.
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
            g.advance = static_cast<std::int16_t>(r.i16("a letter's advance"));
            g.xMin = static_cast<std::int16_t>(r.i16("a letter's box"));
            g.yMin = static_cast<std::int16_t>(r.i16("a letter's box"));
            g.xMax = static_cast<std::int16_t>(r.i16("a letter's box"));
            g.yMax = static_cast<std::int16_t>(r.i16("a letter's box"));
            if (g.xMin > g.xMax || g.yMin > g.yMax) bad(std::format("{} has an upside-down box", glyphName(c)));
            const std::uint32_t count = r.u16("a letter's outline");
            if (count > kMaxOutlineCommands) {
                bad(std::format("{} has {} outline steps; at most {}", glyphName(c), count, kMaxOutlineCommands));
            }
            g.commands.reserve(count);
            for (std::uint32_t k = 0; k < count; ++k) {
                OutlineCommand cmd;
                const std::uint32_t kind = r.u8("an outline step");
                if (kind > 2) bad(std::format("{} has an unknown outline step ({})", glyphName(c), kind));
                cmd.kind = static_cast<OutlineCommand::Kind>(kind);
                if (k == 0 && cmd.kind != OutlineCommand::Kind::Move) {
                    bad(std::format("{}'s outline does not start with a move", glyphName(c)));
                }
                cmd.x = static_cast<std::int16_t>(r.i16("an outline point"));
                cmd.y = static_cast<std::int16_t>(r.i16("an outline point"));
                if (cmd.kind == OutlineCommand::Kind::Curve) {
                    cmd.cx = static_cast<std::int16_t>(r.i16("an outline point"));
                    cmd.cy = static_cast<std::int16_t>(r.i16("an outline point"));
                }
                // Every point inside the letter's box: the drawing code relies on it.
                const auto inside = [&](int x, int y) {
                    return x >= g.xMin && x <= g.xMax && y >= g.yMin && y <= g.yMax;
                };
                if (!inside(cmd.x, cmd.y) || (cmd.kind == OutlineCommand::Kind::Curve && !inside(cmd.cx, cmd.cy))) {
                    bad(std::format("{} has an outline point outside its box", glyphName(c)));
                }
                g.commands.push_back(cmd);
            }
            font.glyphs.push_back(std::move(g));
        }
        font.kerning.reserve(kernCount);
        for (std::uint32_t i = 0; i < kernCount; ++i) {
            KerningPair k;
            const std::uint32_t a = r.u32("a kerning pair");
            const std::uint32_t b = r.u32("a kerning pair");
            if (!validCodepoint(a) || !validCodepoint(b)) bad("a kerning pair names something that is not a character");
            k.left = static_cast<char32_t>(a);
            k.right = static_cast<char32_t>(b);
            k.value = static_cast<std::int16_t>(r.i16("a kerning pair"));
            if (!font.kerning.empty()) {
                const KerningPair& p = font.kerning.back();
                if (p.left > k.left || (p.left == k.left && p.right >= k.right)) {
                    bad("its kerning pairs are out of order or there twice");
                }
            }
            font.kerning.push_back(k);
        }
        if (!r.atEnd()) bad("there is more in the file after its last kerning pair");
        return font;
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InvalidData, "{}: {}", sourceName, e.what());
    }
}

} // namespace px::project

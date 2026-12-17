#include "px/text/RichText.hpp"

#include "px/core/Utf8.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>

namespace px::text {

namespace {

constexpr std::array<NamedColor, 18> kNamedColors{{
    {"white", {255, 255, 255, 255}},
    {"black", {0, 0, 0, 255}},
    {"grey", {150, 150, 150, 255}},
    {"gray", {150, 150, 150, 255}},
    {"red", {235, 64, 52, 255}},
    {"orange", {255, 150, 40, 255}},
    {"yellow", {255, 226, 64, 255}},
    {"gold", {255, 200, 40, 255}},
    {"green", {72, 200, 90, 255}},
    {"lime", {170, 240, 60, 255}},
    {"cyan", {80, 220, 235, 255}},
    {"blue", {70, 130, 255, 255}},
    {"purple", {170, 90, 240, 255}},
    {"pink", {255, 120, 190, 255}},
    {"brown", {150, 95, 50, 255}},
    {"silver", {200, 205, 215, 255}},
    {"magenta", {255, 0, 255, 255}},
    {"teal", {40, 170, 160, 255}},
}};

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool same(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != b[i]) return false;
    return true;
}

bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// The longest tag read (a quoted icon name is the long part).
constexpr std::size_t kMaxTagLength = 256;

struct Attribute {
    std::string_view key;
    std::string_view value;
};

struct Tag {
    std::string_view name;
    bool closing = false;
    bool hasValue = false;
    std::string_view value;
    std::vector<Attribute> attributes;
    std::size_t end = 0; // just after the "]"
};

// A value after "=": in quotes (anything but a quote), or up to a space or "]".
bool readValue(std::string_view s, std::size_t& p, std::string_view& value) {
    if (p < s.size() && s[p] == '"') {
        const std::size_t close = s.find('"', p + 1);
        if (close == std::string_view::npos) return false;
        value = s.substr(p + 1, close - p - 1);
        p = close + 1;
        return true;
    }
    const std::size_t start = p;
    while (p < s.size() && s[p] != ' ' && s[p] != ']' && s[p] != '[' && s[p] != '\n')
        ++p;
    value = s.substr(start, p - start);
    return !value.empty();
}

// The tag starting at s[at] == '[', if it is written like one.
std::optional<Tag> readTag(std::string_view whole, std::size_t at) {
    const std::string_view s = whole.substr(0, std::min(whole.size(), at + kMaxTagLength));
    Tag tag;
    std::size_t p = at + 1;
    if (p < s.size() && s[p] == '/') {
        tag.closing = true;
        ++p;
    }
    const std::size_t nameStart = p;
    while (p < s.size() && letter(s[p]))
        ++p;
    if (p == nameStart) return std::nullopt;
    tag.name = s.substr(nameStart, p - nameStart);
    if (!tag.closing && p < s.size() && s[p] == '=') {
        ++p;
        if (!readValue(s, p, tag.value)) return std::nullopt;
        tag.hasValue = true;
    }
    while (!tag.closing && p < s.size() && s[p] == ' ') {
        while (p < s.size() && s[p] == ' ')
            ++p;
        if (p < s.size() && s[p] == ']') break;
        const std::size_t keyStart = p;
        while (p < s.size() && letter(s[p]))
            ++p;
        if (p == keyStart || p >= s.size() || s[p] != '=') return std::nullopt;
        Attribute a{s.substr(keyStart, p - keyStart), {}};
        ++p;
        if (!readValue(s, p, a.value)) return std::nullopt;
        tag.attributes.push_back(a);
    }
    if (p >= s.size() || s[p] != ']') return std::nullopt;
    tag.end = p + 1;
    return tag;
}

bool readNumber(std::string_view text, float& out) {
    if (text.empty() || text.size() > 16) return false;
    const std::string copy(text);
    char* end = nullptr;
    const float v = std::strtof(copy.c_str(), &end); // Apple's library has no from_chars for floats
    if (end != copy.c_str() + copy.size() || !std::isfinite(v)) return false;
    out = v;
    return true;
}

bool readInteger(std::string_view text, int& out) {
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
    return ec == std::errc{} && ptr == text.data() + text.size();
}

// [icon=NAME size=N tile=N rect=x,y,w,h]
std::optional<IconRef> readIcon(const Tag& tag) {
    if (!tag.hasValue || tag.value.empty()) return std::nullopt;
    IconRef icon;
    icon.name = std::string(tag.value);
    for (const Attribute& a : tag.attributes) {
        if (same(a.key, "size")) {
            if (!readNumber(a.value, icon.size) || icon.size <= 0.0f || icon.size > kMaxIconSize) return std::nullopt;
        } else if (same(a.key, "tile")) {
            if (!readInteger(a.value, icon.tile) || icon.tile < 0 || icon.tile > 65535) return std::nullopt;
        } else if (same(a.key, "rect")) {
            std::array<float, 4> v{};
            std::size_t start = 0;
            for (std::size_t i = 0; i < 4; ++i) {
                const std::size_t comma = i < 3 ? a.value.find(',', start) : a.value.size();
                if (comma == std::string_view::npos) return std::nullopt;
                if (!readNumber(a.value.substr(start, comma - start), v[i])) return std::nullopt;
                start = comma + 1;
            }
            if (v[0] < 0.0f || v[1] < 0.0f || v[2] <= 0.0f || v[3] <= 0.0f || v[0] + v[2] > 16384.0f ||
                v[1] + v[3] > 16384.0f) {
                return std::nullopt;
            }
            icon.rect = {v[0], v[1], v[2], v[3]};
        } else {
            return std::nullopt;
        }
    }
    return icon;
}

class Builder {
public:
    explicit Builder(RichText& out) : m_out(out) { m_out.paragraphs.emplace_back(); }

    void character(char32_t c, const TextStyle& style) {
        if (c == U'\n') {
            m_out.paragraphs.back().breakStyle = indexOf(style);
            m_out.paragraphs.emplace_back();
            ++m_order;
            return;
        }
        // As textParagraphs: carriage returns and control characters other than tabs are left out.
        if (c != U'\t' && (c < 0x20 || (c >= 0x7F && c < 0xA0))) return;
        RichParagraph& p = m_out.paragraphs.back();
        p.text.push_back(c);
        p.styles.push_back(indexOf(style));
        ++m_order;
    }
    // Characters so far in reading order (each line break one).
    [[nodiscard]] std::uint32_t order() const { return m_order; }

private:
    std::uint16_t indexOf(const TextStyle& style) {
        const auto it = std::find(m_out.styles.begin(), m_out.styles.end(), style);
        if (it != m_out.styles.end()) return static_cast<std::uint16_t>(it - m_out.styles.begin());
        if (m_out.styles.size() >= 65535) return 0;
        m_out.styles.push_back(style);
        return static_cast<std::uint16_t>(m_out.styles.size() - 1);
    }
    RichText& m_out;
    std::uint32_t m_order = 0;
};

// [wave], [wave=HEIGHT], [wave speed=N], [wave=HEIGHT speed=N] (and the same for [shake]).
struct Motion {
    float height = 0.0f; // 0: the normal height
    float speed = 1.0f;
};
std::optional<Motion> readMotion(const Tag& tag) {
    Motion m;
    if (tag.hasValue && (!readNumber(tag.value, m.height) || m.height <= 0.0f || m.height > kMaxEffectHeight)) {
        return std::nullopt;
    }
    for (const Attribute& a : tag.attributes) {
        if (!same(a.key, "speed") || !readNumber(a.value, m.speed) || m.speed <= 0.0f || m.speed > kMaxEffectSpeed) {
            return std::nullopt;
        }
    }
    return m;
}

} // namespace

std::optional<Color> parseTextColor(std::string_view text) {
    for (const NamedColor& n : kNamedColors)
        if (same(text, n.name)) return n.color;
    if (text.size() == 4 && text[0] == '#') {
        // "#rgb": each digit doubled.
        std::string longer = "#";
        for (std::size_t i = 1; i < 4; ++i) {
            longer.push_back(text[i]);
            longer.push_back(text[i]);
        }
        return Color::parseHex(longer);
    }
    if ((text.size() == 7 || text.size() == 9) && text[0] == '#') return Color::parseHex(text);
    return std::nullopt;
}

std::span<const NamedColor> namedTextColors() { return kNamedColors; }

RichText parseRichText(std::string_view s) {
    RichText out;
    Builder build(out);
    int bold = 0;
    int italic = 0;
    int underline = 0;
    int strike = 0;
    std::vector<Color> colors;
    // Effects (docs/text.md#text-effects): the innermost of each kind counts.
    std::vector<Motion> waves;
    std::vector<Motion> shakes;
    std::vector<float> speeds;
    const auto current = [&] {
        TextStyle st;
        st.bold = bold > 0;
        st.italic = italic > 0;
        st.underline = underline > 0;
        st.strike = strike > 0;
        if (!colors.empty()) {
            st.hasColor = true;
            st.color = colors.back();
        }
        if (!waves.empty()) {
            st.wave = true;
            st.waveHeight = waves.back().height;
            st.waveSpeed = waves.back().speed;
        }
        if (!shakes.empty()) {
            st.shake = true;
            st.shakeAmount = shakes.back().height;
            st.shakeSpeed = shakes.back().speed;
        }
        if (!speeds.empty()) st.typingSpeed = speeds.back();
        return st;
    };
    // A tag that opens (with its settings) and closes, kept on a stack.
    const auto stacked = [](const Tag& tag, auto& stack, const auto& read) {
        if (tag.closing) {
            if (stack.empty()) return false;
            stack.pop_back();
            return true;
        }
        if (auto value = read(tag)) {
            stack.push_back(*value);
            return true;
        }
        return false;
    };
    std::size_t pos = 0;
    while (pos < s.size()) {
        if (s[pos] == '[') {
            if (pos + 1 < s.size() && s[pos + 1] == '[') {
                build.character(U'[', current());
                pos += 2;
                continue;
            }
            if (const std::optional<Tag> tag = readTag(s, pos)) {
                bool used = false;
                const auto counter = [&](int& n) {
                    if (!tag->closing) {
                        if (tag->hasValue || !tag->attributes.empty()) return;
                        ++n;
                        used = true;
                    } else if (n > 0) {
                        --n;
                        used = true;
                    }
                };
                if (same(tag->name, "b")) {
                    counter(bold);
                } else if (same(tag->name, "i")) {
                    counter(italic);
                } else if (same(tag->name, "u")) {
                    counter(underline);
                } else if (same(tag->name, "s")) {
                    counter(strike);
                } else if (same(tag->name, "color") || same(tag->name, "colour")) {
                    if (tag->closing) {
                        if (!colors.empty()) {
                            colors.pop_back();
                            used = true;
                        }
                    } else if (tag->hasValue && tag->attributes.empty()) {
                        if (const auto c = parseTextColor(tag->value)) {
                            colors.push_back(*c);
                            used = true;
                        }
                    }
                } else if (same(tag->name, "wave")) {
                    used = stacked(*tag, waves, readMotion);
                } else if (same(tag->name, "shake")) {
                    used = stacked(*tag, shakes, readMotion);
                } else if (same(tag->name, "speed")) {
                    used = stacked(*tag, speeds, [](const Tag& t) -> std::optional<float> {
                        float v = 0.0f;
                        if (!t.hasValue || !t.attributes.empty() || !readNumber(t.value, v) || v < kMinTypingSpeedTag ||
                            v > kMaxTypingSpeedTag) {
                            return std::nullopt;
                        }
                        return v;
                    });
                } else if (same(tag->name, "pause") && !tag->closing && tag->attributes.empty()) {
                    float seconds = kDefaultPause;
                    if (!tag->hasValue || (readNumber(tag->value, seconds) && seconds > 0.0f && seconds <= kMaxPause)) {
                        out.pauses.push_back({build.order(), seconds});
                        used = true;
                    }
                } else if (same(tag->name, "icon") && !tag->closing && out.icons.size() < kMaxRichIcons) {
                    if (auto icon = readIcon(*tag)) {
                        TextStyle st = current();
                        st.icon = static_cast<std::int16_t>(out.icons.size());
                        out.icons.push_back(std::move(*icon));
                        build.character(kIconCharacter, st);
                        used = true;
                    }
                }
                if (used) {
                    pos = tag->end;
                    continue;
                }
            }
        }
        const char32_t c = utf8::next(s, pos);
        build.character(c, current());
    }
    return out;
}

RichText plainRichText(std::string_view text) {
    RichText out;
    Builder build(out);
    for (std::size_t pos = 0; pos < text.size();)
        build.character(utf8::next(text, pos), TextStyle{});
    return out;
}

std::string escapeRichText(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        out.push_back(c);
        if (c == '[') out.push_back('[');
    }
    return out;
}

std::string stripRichText(std::string_view markup) {
    const RichText rich = parseRichText(markup);
    std::string out;
    for (std::size_t p = 0; p < rich.paragraphs.size(); ++p) {
        if (p > 0) out.push_back('\n');
        const RichParagraph& para = rich.paragraphs[p];
        for (std::size_t i = 0; i < para.text.size(); ++i) {
            if (rich.styles[para.styles[i]].icon >= 0) continue;
            utf8::append(out, para.text[i]);
        }
    }
    return out;
}

} // namespace px::text

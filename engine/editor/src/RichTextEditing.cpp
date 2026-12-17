#include "px/editor/RichTextEditing.hpp"

#include "px/text/RichText.hpp"

#include <algorithm>

namespace px::editor {
namespace {

// The nearest whole letter at or before `at` (UTF-8 continuation bytes are 10xxxxxx).
std::size_t letterStart(std::string_view text, std::size_t at) {
    at = std::min(at, text.size());
    while (at > 0 && at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80)
        --at;
    return at;
}

TextSelection ordered(std::string_view text, TextSelection s) {
    std::size_t a = letterStart(text, s.start);
    std::size_t b = letterStart(text, s.end);
    if (a > b) std::swap(a, b);
    return {a, b};
}

} // namespace

EditedText wrapInTags(std::string_view text, TextSelection selection, std::string_view open, std::string_view close) {
    const TextSelection s = ordered(text, selection);
    EditedText out;
    out.text.reserve(text.size() + open.size() + close.size());
    out.text.append(text.substr(0, s.start));
    out.text.append(open);
    out.text.append(text.substr(s.start, s.end - s.start));
    out.text.append(close);
    out.text.append(text.substr(s.end));
    out.selection = {s.start + open.size(), s.end + open.size()};
    return out;
}

EditedText insertTag(std::string_view text, TextSelection selection, std::string_view tag) {
    const TextSelection s = ordered(text, selection);
    EditedText out;
    out.text.append(text.substr(0, s.start));
    out.text.append(tag);
    out.text.append(text.substr(s.end));
    out.selection = {s.start + tag.size(), s.start + tag.size()};
    return out;
}

std::string iconTag(const assets::AssetEntry& asset, int tile) {
    std::string name = asset.name;
    std::string tag = "[icon=";
    if (name.empty() || name.find('"') != std::string::npos) {
        tag += asset.id.toString();
    } else if (name.find_first_of(" []\n") != std::string::npos) {
        tag += '"' + name + '"';
    } else {
        tag += name;
    }
    if (tile >= 0) tag += " tile=" + std::to_string(tile);
    tag += ']';
    return tag;
}

std::vector<std::string> missingIcons(const assets::AssetRegistry& assets, std::string_view markup) {
    std::vector<std::string> missing;
    for (const text::IconRef& icon : text::parseRichText(markup).icons) {
        const assets::AssetEntry* entry = assets.findByName(icon.name);
        if (entry == nullptr) {
            if (const auto id = assets::AssetId::parse(icon.name)) entry = assets.find(*id);
        }
        const bool found = entry != nullptr &&
                           (entry->type == assets::AssetType::Texture || entry->type == assets::AssetType::Tileset);
        if (!found && std::find(missing.begin(), missing.end(), icon.name) == missing.end()) {
            missing.push_back(icon.name);
        }
    }
    return missing;
}

bool hasRichTags(std::string_view text) {
    if (text.find('[') == std::string_view::npos) return false;
    // Read as rich text, the words differ from the same words written as they are.
    const text::RichText rich = text::parseRichText(text);
    return !rich.plain() || text::stripRichText(text) != text::stripRichText(text::escapeRichText(text));
}

} // namespace px::editor

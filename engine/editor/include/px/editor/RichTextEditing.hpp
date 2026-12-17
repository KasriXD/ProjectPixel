#pragma once

#include "px/editor/EditorProject.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// Writing rich text in Studio (docs/text.md#rich-text): the Inspector's
// buttons put tags around the selected words of a Text, pictures at the
// cursor, and warn about pictures the game does not have.
namespace px::editor {

// What is selected in a text box: bytes from `start` to `end` (the cursor
// when they are equal; either order).
struct TextSelection {
    std::size_t start = 0;
    std::size_t end = 0;
};

// A text after an edit, and what to select in it afterwards.
struct EditedText {
    std::string text;
    TextSelection selection;
};

// The selected words between `open` and `close` ("[b]" and "[/b]"), still
// selected; with nothing selected both tags go at the cursor, the cursor
// between them. A selection past the end or inside a letter is moved to the
// nearest whole letter.
[[nodiscard]] EditedText wrapInTags(std::string_view text, TextSelection selection, std::string_view open,
                                    std::string_view close);

// `tag` in place of the selection, the cursor after it.
[[nodiscard]] EditedText insertTag(std::string_view text, TextSelection selection, std::string_view tag);

// The tag of a picture inside a text: [icon=coin], [icon="Item Sheet"], with
// " tile=N" for a tileset's tile (tile >= 0). A name that a tag cannot hold
// (empty, or with a quote in it) is written as the asset's id.
[[nodiscard]] std::string iconTag(const assets::AssetEntry& asset, int tile = -1);

// The pictures a rich text names that the game has no picture or tileset
// for (each once, in the order they appear): drawn as checkerboards.
[[nodiscard]] std::vector<std::string> missingIcons(const assets::AssetRegistry& assets, std::string_view markup);

// Whether a text that is not read as rich text has tags rich text would read
// (Studio offers to turn richText on).
[[nodiscard]] bool hasRichTags(std::string_view text);

} // namespace px::editor

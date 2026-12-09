#pragma once

#include "px/editor/SceneDocument.hpp"

#include <cstddef>
#include <span>
#include <string_view>

// Ready-made screen effect looks for Studio's Toolbox (docs/screen-effects.md#in-studio):
// a sunset, a night, under water, an old TV... each one effect with its
// settings chosen, added to the Screen Effects service.
namespace px::editor {

struct EffectLook {
    std::string_view name;
    std::string_view description;
    EntityPreset preset; // which effect it is
};

[[nodiscard]] std::span<const EffectLook> effectLooks();

// Adds look `index` to the scene's Screen Effects service (last in order),
// named after the look, as one undo step, and selects it. Null when the
// index is not a look.
scene::Entity addEffectLook(SceneDocument& document, std::size_t index);

} // namespace px::editor

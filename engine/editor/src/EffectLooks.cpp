#include "px/editor/EffectLooks.hpp"

#include "px/scene/Components.hpp"

#include <array>
#include <string>

namespace px::editor {

namespace {

constexpr std::array kLooks{
    EffectLook{"Glow", "Bright things glow softly: lamps, coins, magic, lava.", EntityPreset::Glow},
    EffectLook{"Sunset", "Warm, golden colours: an evening, a desert, a happy memory.", EntityPreset::ColorGrade},
    EffectLook{"Night", "Darker, colder and bluer, with less colour: night falls.", EntityPreset::ColorGrade},
    EffectLook{"Black and White", "Every colour taken away: an old film, a flashback.", EntityPreset::ColorGrade},
    EffectLook{"Faded Memory", "Washed out and a little warm: a dream or a story being told.",
               EntityPreset::ColorGrade},
    EffectLook{"Under Water", "The picture sways gently in waves.", EntityPreset::Distortion},
    EffectLook{"Heat Haze", "The picture shimmers, as over a fire or hot sand.", EntityPreset::Distortion},
    EffectLook{"Shock Wave", "Rings spread from the middle of the screen: an explosion, a stomp.",
               EntityPreset::Distortion},
    EffectLook{"Out of Focus", "The picture softly blurred: dizzy, asleep, behind a menu.", EntityPreset::Blur},
    EffectLook{"Old TV", "Lines between rows, curved glass, dark corners and grain.", EntityPreset::RetroScreen},
    EffectLook{"Arcade Monitor", "The red, green and blue stripes of an arcade cabinet's screen.",
               EntityPreset::RetroScreen},
    EffectLook{"Handheld", "Only four shades of each colour, as on an old handheld console.",
               EntityPreset::RetroScreen},
};

// The look's settings, on the effect's component (the rest keep their defaults).
void applyLook(scene::Scene& scene, scene::Entity e, std::string_view name) {
    if (auto* grade = scene.tryGet<scene::ColorGrade>(e)) {
        if (name == "Sunset") {
            grade->warmth = 0.45f;
            grade->saturation = 1.15f;
            grade->contrast = 1.05f;
            grade->tint = Color{255, 240, 224, 255};
        } else if (name == "Night") {
            grade->brightness = -0.15f;
            grade->saturation = 0.6f;
            grade->warmth = -0.5f;
            grade->tint = Color{176, 192, 255, 255};
        } else if (name == "Black and White") {
            grade->saturation = 0.0f;
            grade->contrast = 1.1f;
        } else if (name == "Faded Memory") {
            grade->saturation = 0.5f;
            grade->contrast = 0.8f;
            grade->brightness = 0.08f;
            grade->warmth = 0.25f;
        }
    } else if (auto* bend = scene.tryGet<scene::Distortion>(e)) {
        if (name == "Under Water") {
            bend->kind = "wave";
            bend->amount = 1.5f;
            bend->size = 48.0f;
            bend->speed = 0.5f;
        } else if (name == "Heat Haze") {
            bend->kind = "heat";
            bend->amount = 1.0f;
            bend->size = 12.0f;
            bend->speed = 1.0f;
        } else if (name == "Shock Wave") {
            bend->kind = "ripple";
            bend->amount = 3.0f;
            bend->size = 24.0f;
            bend->speed = 1.0f;
        }
    } else if (auto* blur = scene.tryGet<scene::Blur>(e)) {
        blur->radius = 2.0f;
    } else if (auto* old = scene.tryGet<scene::RetroScreen>(e)) {
        if (name == "Old TV") {
            old->flicker = 0.05f;
        } else if (name == "Arcade Monitor") {
            old->grille = 0.4f;
            old->scanlines = 0.25f;
            old->curve = 0.1f;
            old->fringe = 0.3f;
            old->noise = 0.02f;
        } else if (name == "Handheld") {
            old->colors = 4;
            old->scanlines = 0.0f;
            old->curve = 0.0f;
            old->vignette = 0.0f;
            old->fringe = 0.0f;
            old->noise = 0.0f;
        }
    }
}

} // namespace

std::span<const EffectLook> effectLooks() { return kLooks; }

scene::Entity addEffectLook(SceneDocument& document, std::size_t index) {
    if (index >= kLooks.size()) return scene::kNullEntity;
    const EffectLook& look = kLooks[index];
    document.beginEdit(std::string("Add ") + std::string(look.name));
    const scene::Entity e = document.createEntity(look.preset, std::string(look.name));
    if (!e.isNull()) {
        applyLook(document.sceneForEdit(), e, look.name);
        document.markChanged();
    }
    document.endEdit();
    return e;
}

} // namespace px::editor

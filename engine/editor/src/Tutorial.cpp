#include "px/editor/Tutorial.hpp"

#include "px/scene/Components.hpp"

#include <array>

namespace px::editor {

using scene::Entity;

TutorialScene describeForTutorial(const scene::Scene& scene, const assets::AssetRegistry& assets) {
    TutorialScene out;
    for (const Entity e : scene.entities()) {
        if (scene.tryGet<scene::Player>(e) != nullptr) out.hero = true;
        if (const auto* map = scene.tryGet<scene::Tilemap>(e); map != nullptr && map->solid && !map->tiles.empty()) {
            for (const int tile : map->tiles) {
                if (tile >= 0) {
                    out.ground = true;
                    break;
                }
            }
        }
        if (const auto* box = scene.tryGet<scene::BoxCollider>(e);
            box != nullptr && !box->isTrigger && scene.tryGet<scene::KinematicBody>(e) == nullptr &&
            scene.tryGet<scene::Player>(e) == nullptr && scene.tryGet<scene::Scripts>(e) == nullptr) {
            out.ground = true; // a solid block (scripted ones move or vanish: crates, lock blocks)
        }
        if (const auto* tags = scene.tryGet<scene::Tags>(e); tags != nullptr && tags->has("coin")) ++out.coins;
        if (const auto* scripts = scene.tryGet<scene::Scripts>(e)) {
            for (const auto& attached : scripts->items) {
                const auto* entry = assets.find(attached.script);
                if (entry == nullptr) continue;
                const std::string_view path = entry->path;
                if (path.ends_with("goal.luau") || path.ends_with("level_rules.luau")) out.goal = true;
            }
        }
    }
    return out;
}

namespace {

constexpr std::array kSteps{
    TutorialStep{TutorialStepId::Hero, "Add a hero",
                 "In the Toolbox, under Characters, drag the Platformer Hero into the Scene view in the middle. "
                 "This is who you play.",
                 "In the Toolbox, under Characters, drag the Top-down Hero into the Scene view in the middle. "
                 "This is who you play.",
                 true},
    TutorialStep{TutorialStepId::Ground, "Give it ground",
                 "In the Toolbox, under Ground, drag Ground into the scene just below the hero, so it has "
                 "something to stand on.",
                 "In the Toolbox, under Ground, drag a Wall Ring into the scene around the hero, so it cannot walk "
                 "off the level. A Meadow under it makes it greener.",
                 true},
    TutorialStep{TutorialStepId::FirstPlay, "Try it",
                 "Press Play at the top of the window (or F5). Move with the arrow keys, jump with Space. Press "
                 "Stop (or F5 again) to go back to editing.",
                 "Press Play at the top of the window (or F5). Walk with the arrow keys or WASD. Press Stop (or F5 "
                 "again) to go back to editing.",
                 false},
    TutorialStep{TutorialStepId::Coins, "Add three coins",
                 "In the Toolbox, under Items, put at least three Coins where the hero can reach them. Click one "
                 "and look at Properties: its value is how many points it gives.",
                 "In the Toolbox, under Items, put at least three Coins (or Gems) around the level. Click one and "
                 "look at Properties: its value is how many points it gives.",
                 true},
    TutorialStep{TutorialStepId::Goal, "Add a way to win",
                 "In the Toolbox, under Goals, add a Goal Flag at the end of the level: touching it wins. (Or "
                 "Collect-All Rules: collecting every coin wins.)",
                 "In the Toolbox, under Goals, add Exit Stairs: walking onto them wins. (Or Collect-All Rules: "
                 "collecting every coin wins.)",
                 true},
    TutorialStep{TutorialStepId::Win, "Play and win",
                 "Press Play, collect your coins and reach the goal. \"LEVEL COMPLETE\" means it works. Too hard? "
                 "Stop, move things in the Scene view and try again.",
                 "Press Play, collect your coins and reach the exit. \"LEVEL COMPLETE\" means it works. Too hard? "
                 "Stop, move things in the Scene view and try again.",
                 false},
    TutorialStep{TutorialStepId::Save, "Save it",
                 "Press Ctrl+S (or File > Save). Your game is a folder; File > Open Recent brings it back next time.",
                 "Press Ctrl+S (or File > Save). Your game is a folder; File > Open Recent brings it back next time.",
                 false},
    TutorialStep{TutorialStepId::Done, "You made a game!",
                 "Ideas for what next: add Spikes and Slimes from the Toolbox; select a thing and change its numbers "
                 "in Properties; drop your own pictures or sounds into the Assets panel; open a script in Assets "
                 "and change it (Help > Scripting Guide). To let friends play: Play > Test Multiplayer, or Platform "
                 "> Publish.",
                 "Ideas for what next: add Spike Traps and Beetles from the Toolbox; a Key and a Lock Block; select "
                 "a thing and change its numbers in Properties; drop your own pictures or sounds into the Assets "
                 "panel; open a script in Assets and change it (Help > Scripting Guide). To let friends play: Play > "
                 "Test Multiplayer, or Platform > Publish.",
                 false},
};

bool satisfied(TutorialStepId id, const TutorialScene& scene) {
    switch (id) {
        case TutorialStepId::Hero: return scene.hero;
        case TutorialStepId::Ground: return scene.ground;
        case TutorialStepId::Coins: return scene.coins >= 3;
        case TutorialStepId::Goal: return scene.goal;
        default: return false; // done by doing something (or the end)
    }
}

} // namespace

std::span<const TutorialStep> tutorialSteps() { return kSteps; }

void Tutorial::start() {
    m_active = true;
    m_current = 0;
    ++m_changes;
}

void Tutorial::advance() {
    if (m_current + 1 < kSteps.size()) {
        ++m_current;
        ++m_changes;
    }
}

void Tutorial::update(const TutorialScene& scene) {
    if (!m_active) return;
    while (!finished() && satisfied(step().id, scene)) advance();
}

void Tutorial::notify(TutorialEvent event) {
    if (!m_active) return;
    const TutorialStepId id = step().id;
    if ((event == TutorialEvent::PlayStarted && id == TutorialStepId::FirstPlay) ||
        (event == TutorialEvent::LevelCompleted && id == TutorialStepId::Win) ||
        (event == TutorialEvent::Saved && id == TutorialStepId::Save)) {
        advance();
    }
}

void Tutorial::skip() {
    if (m_active) advance();
}

void Tutorial::back() {
    if (m_active && m_current > 0) {
        --m_current;
        ++m_changes;
    }
}

} // namespace px::editor

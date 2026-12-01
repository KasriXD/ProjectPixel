#pragma once

#include "px/assets/AssetRegistry.hpp"
#include "px/project/Project.hpp"
#include "px/scene/Scene.hpp"

#include <cstddef>
#include <span>
#include <string_view>

// The first-level tutorial in Studio (docs/start-here.md): a few steps, each
// done when the scene shows it (a hero, ground, coins, a way to win) or when
// the creator does it (plays, wins, saves). No UI here, so it is unit tested.
namespace px::editor {

// What the scene being edited has, for the tutorial.
struct TutorialScene {
    bool hero = false;   // an entity with a Player component
    bool ground = false; // something solid to stand on: a solid tilemap or a solid box that does not move
    int coins = 0;       // entities tagged "coin" (the Toolbox's coins and gems)
    bool goal = false;   // a way to win: a Goal Flag, Exit Stairs or Collect-All Rules
};

// Looks at a scene. Scripts are recognised by their file name (goal.luau,
// level_rules.luau), as the Toolbox adds them.
[[nodiscard]] TutorialScene describeForTutorial(const scene::Scene& scene, const assets::AssetRegistry& assets);

enum class TutorialEvent { PlayStarted, LevelCompleted, Saved };

enum class TutorialStepId { Hero, Ground, FirstPlay, Coins, Goal, Win, Save, Done };

struct TutorialStep {
    TutorialStepId id;
    std::string_view title;
    std::string_view platformer; // how, in a platformer
    std::string_view topDown;    // how, in a top-down game
    bool toolbox = false;        // the step uses the Toolbox (Studio brings it forward)

    [[nodiscard]] std::string_view how(project::GameType type) const {
        return type == project::GameType::TopDown ? topDown : platformer;
    }
};

[[nodiscard]] std::span<const TutorialStep> tutorialSteps();

class Tutorial {
public:
    void start();
    void stop() { m_active = false; }
    [[nodiscard]] bool active() const { return m_active; }

    // Every frame while a project is open: steps the scene already shows are
    // done (one after another, so adding coins first is fine).
    void update(const TutorialScene& scene);
    // Something the creator did: completes the current step if it asked for it.
    void notify(TutorialEvent event);
    // Moves on without doing the step, or back to the step before.
    void skip();
    void back();

    [[nodiscard]] std::size_t current() const { return m_current; }
    [[nodiscard]] const TutorialStep& step() const { return tutorialSteps()[m_current]; }
    [[nodiscard]] bool finished() const { return step().id == TutorialStepId::Done; }
    // Counts up each time the step changes (Studio then brings the right panel forward).
    [[nodiscard]] int changes() const { return m_changes; }

private:
    void advance();

    bool m_active = false;
    std::size_t m_current = 0;
    int m_changes = 0;
};

} // namespace px::editor

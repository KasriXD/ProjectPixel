#pragma once

#include "px/scene/Scene.hpp"

#include <unordered_map>
#include <utility>
#include <vector>

namespace px::runtime {

// Draws a game between its ticks (smooth movement, docs/smooth-movement.md).
// The game runs in fixed ticks (60 a second); a screen showing 90, 120 or
// 144 pictures a second would otherwise show the same places two pictures in
// a row and then a jump, which looks like stutter. Before each tick the
// places of everything are remembered; for a picture, everything is moved
// the part of the way from there to now that the time between ticks has
// passed, drawn, and put back. Only drawing changes: the game, its scripts
// and what is sent over the network never see a blended place.
class TickBlend {
public:
    // Before a tick: what the scene looks like now (local transforms and the
    // cameras: their places, zooms, turns and shakes).
    void remember(const scene::Scene& scene);
    // Moves everything `progress` (0..1) of the way from what was remembered
    // to now (blendTransforms: the short way round, no blending of jumps).
    // Things made since are shown where they are. Call undo() after drawing.
    void apply(scene::Scene& scene, float progress);
    // Puts everything back where the game has it.
    void undo(scene::Scene& scene);
    // Nothing remembered (a new scene, a restart): the next picture is drawn as it is.
    void forget();
    [[nodiscard]] bool applied() const { return m_applied; }

    // apply() now and undo() when it goes (around one drawing).
    class Scope {
    public:
        Scope(TickBlend& blend, scene::Scene& scene, float progress) : m_blend(&blend), m_scene(&scene) {
            blend.apply(scene, progress);
        }
        ~Scope() {
            if (m_blend != nullptr) m_blend->undo(*m_scene);
        }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        TickBlend* m_blend;
        scene::Scene* m_scene;
    };

    // A jump of more than this many world units in one tick is a teleport
    // (a respawn, a door to another room): shown at once, not slid.
    static constexpr float kJump = 64.0f;

private:
    struct Key {
        std::uint32_t index;
        std::uint32_t generation;
        bool operator==(const Key&) const = default;
    };
    struct KeyHash {
        std::size_t operator()(const Key& k) const noexcept {
            return std::hash<std::uint64_t>{}((static_cast<std::uint64_t>(k.generation) << 32) | k.index);
        }
    };
    const scene::Scene* m_scene = nullptr; // the scene remembered (another one is drawn as it is)
    std::unordered_map<Key, scene::Transform, KeyHash> m_transforms;
    // What of a camera is drawn between ticks.
    struct CameraPose {
        Vec2 position{};
        float zoom = 1.0f;
        float rotation = 0.0f;
        Vec2 shakeOffset{};
        float shakeTurn = 0.0f;
        bool operator==(const CameraPose&) const = default;
    };
    static CameraPose poseOf(const scene::Camera& camera);
    static void setPose(scene::Camera& camera, const CameraPose& pose);
    std::unordered_map<Key, CameraPose, KeyHash> m_cameras;
    // What apply() replaced, for undo().
    std::vector<std::pair<scene::Entity, scene::Transform>> m_nowTransforms;
    std::vector<std::pair<scene::Entity, CameraPose>> m_nowCameras;
    bool m_applied = false;
};

} // namespace px::runtime

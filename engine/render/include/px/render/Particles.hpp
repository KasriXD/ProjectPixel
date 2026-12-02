#pragma once

#include "px/render/Camera2D.hpp"
#include "px/render/Renderer2D.hpp"
#include "px/render/TextureCache.hpp"
#include "px/scene/Scene.hpp"

#include <cstdint>
#include <unordered_map>
#include <vector>

// The particles of ParticleEmitter components (docs/effects.md). They are only
// drawn, so each program showing a scene makes its own: update() once a frame
// with the frame's time, then renderScene draws them by layer
// (SceneRenderOptions::particles). Emitters are matched by entity id, so
// replicated scenes keep their particles when entities are re-created.
namespace px::render {

struct Particle {
    Vec2 position{};
    Vec2 velocity{};
    float age = 0.0f;
    float life = 1.0f;
};

class ParticleSystem {
public:
    // Moves particles, makes new ones and forgets emitters that are gone. `dt` is clamped.
    void update(const scene::Scene& scene, float dt);
    // Draws the particles of one emitter (renderScene calls this in layer order).
    void draw(const scene::Scene& scene, scene::Entity entity, const scene::ParticleEmitter& emitter,
              const Camera2D& camera, IRenderer2D& renderer, TextureCache& textures) const;
    // Forgets everything (a new scene).
    void clear() { m_emitters.clear(); }

    [[nodiscard]] std::size_t count() const;               // particles alive
    [[nodiscard]] std::size_t count(const Guid& emitter) const;

private:
    struct State {
        std::vector<Particle> particles;
        float carry = 0.0f;     // part of a particle owed by `rate`
        int emitted = 0;        // ParticleEmitter::emitted already turned into particles
        std::uint64_t random = 0;
        bool seen = false;
    };
    float next(State& s) const; // 0..1
    std::unordered_map<Guid, State> m_emitters;
};

} // namespace px::render

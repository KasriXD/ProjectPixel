#include "px/render/Particles.hpp"

#include <algorithm>
#include <cmath>

namespace px::render {

using namespace px::scene;

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr int kMaxBurst = 500; // new particles from bursts per frame

Color mix(Color a, Color b, float t) {
    const auto lerp = [t](std::uint8_t x, std::uint8_t y) {
        return static_cast<std::uint8_t>(std::lround(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t));
    };
    return {lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b), lerp(a.a, b.a)};
}

} // namespace

float ParticleSystem::next(State& s) const {
    // xorshift64*: quick, and the same particles on every run.
    s.random ^= s.random >> 12;
    s.random ^= s.random << 25;
    s.random ^= s.random >> 27;
    const std::uint64_t v = s.random * 2685821657736338717ULL;
    return static_cast<float>(v >> 40) / static_cast<float>(1ULL << 24);
}

void ParticleSystem::update(const Scene& scene, float dt) {
    dt = std::clamp(dt, 0.0f, 0.1f);
    for (auto& [id, state] : m_emitters) state.seen = false;
    for (const Entity e : scene.entities()) {
        const auto* emitter = scene.tryGet<ParticleEmitter>(e);
        const auto* info = scene.tryGet<EntityInfo>(e);
        if (emitter == nullptr || info == nullptr || scene.tryGet<Transform>(e) == nullptr) continue;
        auto [it, created] = m_emitters.try_emplace(info->id);
        State& s = it->second;
        s.seen = true;
        if (created) {
            s.random = (info->id.high() ^ (info->id.low() * 0x9e3779b97f4a7c15ULL)) | 1u;
            s.emitted = emitter->emitted; // bursts from before we saw it are over
        }
        // Age and move what is there.
        const float keep = emitter->drag > 0.0f ? 1.0f / (1.0f + emitter->drag * dt) : 1.0f;
        for (Particle& p : s.particles) {
            p.age += dt;
            p.velocity = (p.velocity + emitter->gravity * dt) * keep;
            p.position = p.position + p.velocity * dt;
        }
        std::erase_if(s.particles, [](const Particle& p) { return p.age >= p.life; });
        // New ones: the steady flow and bursts.
        int wanted = 0;
        if (emitter->emitting && emitter->rate > 0.0f) {
            s.carry += emitter->rate * dt;
            wanted = static_cast<int>(s.carry);
            s.carry -= static_cast<float>(wanted);
        }
        if (emitter->emitted != s.emitted) {
            const long long burst = static_cast<long long>(emitter->emitted) - s.emitted;
            if (burst > 0) wanted += static_cast<int>(std::min<long long>(burst, kMaxBurst));
            s.emitted = emitter->emitted;
        }
        const int cap = std::clamp(emitter->maxParticles, 1, kMaxParticlesPerEmitter);
        wanted = std::min(wanted, cap - static_cast<int>(s.particles.size()));
        const Vec2 origin = scene.worldPosition(e);
        for (int i = 0; i < wanted; ++i) {
            Particle p;
            p.position = origin + Vec2{(next(s) - 0.5f) * emitter->area.x, (next(s) - 0.5f) * emitter->area.y};
            const float angle = (emitter->direction + (next(s) - 0.5f) * emitter->spread) * kPi / 180.0f;
            const float speed = emitter->speed * (1.0f + (next(s) * 2.0f - 1.0f) * emitter->speedVariance);
            p.velocity = Vec2{std::cos(angle), std::sin(angle)} * std::max(0.0f, speed);
            p.life = std::max(0.01f, emitter->lifetime * (1.0f + (next(s) * 2.0f - 1.0f) * emitter->lifetimeVariance));
            // Spread over the frame, so a steady flow does not come in clumps.
            const float early = next(s) * dt;
            p.age = early;
            p.position = p.position + p.velocity * early;
            s.particles.push_back(p);
        }
    }
    std::erase_if(m_emitters, [](const auto& entry) { return !entry.second.seen; });
}

void ParticleSystem::draw(const Scene& scene, Entity entity, const ParticleEmitter& emitter, const Camera2D& camera,
                          IRenderer2D& renderer, TextureCache& textures) const {
    const auto* info = scene.tryGet<EntityInfo>(entity);
    if (info == nullptr) return;
    const auto it = m_emitters.find(info->id);
    if (it == m_emitters.end() || it->second.particles.empty()) return;
    const Rect view = camera.visibleWorldRect();
    const TextureHandle texture = emitter.texture.isNil() ? kNoTexture : textures.get(emitter.texture);
    const bool image = texture != kNoTexture && !textures.isMissing(texture);
    for (const Particle& p : it->second.particles) {
        const float t = std::clamp(p.age / p.life, 0.0f, 1.0f);
        const float size = emitter.startSize + (emitter.endSize - emitter.startSize) * t;
        if (size <= 0.0f) continue;
        const Rect world = Rect::fromCenter(p.position, {size, size});
        if (!world.intersects(view)) continue;
        const Color color = mix(emitter.startColor, emitter.endColor, t);
        if (color.a == 0) continue;
        Rect screen = camera.worldRectToScreen(world);
        if (image || camera.turned()) {
            // A turned camera turns each particle too (squares as a white picture).
            SpriteDraw draw;
            draw.texture = image ? texture : textures.white();
            if (image) draw.source = emitter.source;
            draw.dest = screen;
            draw.tint = color;
            if (emitter.additive) draw.blend = BlendMode::Add;
            if (camera.turned()) draw.rotation = -camera.rotation;
            renderer.drawSprite(draw);
        } else {
            // Squares a whole pixel big or more stay crisp.
            screen = {std::round(screen.x), std::round(screen.y), std::max(1.0f, std::round(screen.w)),
                      std::max(1.0f, std::round(screen.h))};
            if (emitter.additive) {
                renderer.fillRectAdditive(screen, color);
            } else {
                renderer.fillRect(screen, color);
            }
        }
    }
}

std::size_t ParticleSystem::count() const {
    std::size_t n = 0;
    for (const auto& [id, s] : m_emitters) n += s.particles.size();
    return n;
}

std::size_t ParticleSystem::count(const Guid& emitter) const {
    const auto it = m_emitters.find(emitter);
    return it == m_emitters.end() ? 0 : it->second.particles.size();
}

} // namespace px::render

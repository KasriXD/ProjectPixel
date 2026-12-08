#include "px/runtime/TickBlend.hpp"

namespace px::runtime {

using namespace px::scene;

TickBlend::CameraPose TickBlend::poseOf(const Camera& camera) {
    return {camera.position, camera.zoom, camera.rotation, camera.shakeOffset, camera.shakeTurn};
}

void TickBlend::setPose(Camera& camera, const CameraPose& pose) {
    camera.position = pose.position;
    camera.zoom = pose.zoom;
    camera.rotation = pose.rotation;
    camera.shakeOffset = pose.shakeOffset;
    camera.shakeTurn = pose.shakeTurn;
}

void TickBlend::remember(const Scene& scene) {
    m_transforms.clear();
    m_cameras.clear();
    m_scene = &scene;
    // each() has no const form; nothing is changed here.
    auto& reg = const_cast<Registry&>(scene.registry());
    reg.each<Transform>([&](Entity e, const Transform& t) { m_transforms.emplace(Key{e.index, e.generation}, t); });
    reg.each<Camera>([&](Entity e, const Camera& c) { m_cameras.emplace(Key{e.index, e.generation}, poseOf(c)); });
}

void TickBlend::apply(Scene& scene, float progress) {
    if (m_applied) undo(scene);
    m_applied = true;
    if (progress >= 1.0f || &scene != m_scene || (m_transforms.empty() && m_cameras.empty())) return;
    auto& reg = scene.registry();
    reg.each<Transform>([&](Entity e, Transform& t) {
        const auto it = m_transforms.find(Key{e.index, e.generation});
        if (it == m_transforms.end()) return; // made since the last tick: where it is
        const auto blended = blendTransforms(it->second, t, progress, kJump);
        if (!blended) return;
        const Transform& b = *blended;
        if (b.position == t.position && b.rotation == t.rotation && b.scale == t.scale) return;
        m_nowTransforms.emplace_back(e, t);
        t = b;
    });
    reg.each<Camera>([&](Entity e, Camera& c) {
        const auto it = m_cameras.find(Key{e.index, e.generation});
        if (it == m_cameras.end()) return;
        const CameraPose now = poseOf(c);
        const CameraPose& before = it->second;
        const Vec2 d = now.position - before.position;
        if (d.x * d.x + d.y * d.y > kJump * kJump || now == before) return; // a jump: shown at once
        m_nowCameras.emplace_back(e, now);
        CameraPose b;
        b.position = before.position + d * progress;
        b.zoom = before.zoom + (now.zoom - before.zoom) * progress;
        b.rotation = lerpAngle(before.rotation, now.rotation, progress);
        b.shakeOffset = before.shakeOffset + (now.shakeOffset - before.shakeOffset) * progress;
        b.shakeTurn = before.shakeTurn + (now.shakeTurn - before.shakeTurn) * progress;
        setPose(c, b);
    });
}

void TickBlend::undo(Scene& scene) {
    if (!m_applied) return;
    m_applied = false;
    auto& reg = scene.registry();
    for (const auto& [e, t] : m_nowTransforms) {
        if (auto* now = reg.tryGet<Transform>(e)) *now = t;
    }
    for (const auto& [e, pose] : m_nowCameras) {
        if (auto* c = reg.tryGet<Camera>(e)) setPose(*c, pose);
    }
    m_nowTransforms.clear();
    m_nowCameras.clear();
}

void TickBlend::forget() {
    m_scene = nullptr;
    m_transforms.clear();
    m_cameras.clear();
    m_nowTransforms.clear();
    m_nowCameras.clear();
    m_applied = false;
}

} // namespace px::runtime

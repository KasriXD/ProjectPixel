#include "px/runtime/Movement.hpp"

#include "px/avatar/Avatar.hpp"

#include <algorithm>
#include <cmath>

namespace px::runtime {

using namespace px::scene;

CharacterActions CharacterActions::from(const ActionSet& actions) {
    CharacterActions a;
    a.left = actions.find(actions::kMoveLeft);
    a.right = actions.find(actions::kMoveRight);
    a.up = actions.find(actions::kMoveUp);
    a.down = actions.find(actions::kMoveDown);
    a.jump = actions.find(actions::kJump);
    return a;
}

void stepPlatformerControl(PlatformerController& c, KinematicBody& body, Sprite* sprite, const InputFrame& input,
                           const CharacterActions& actions, float dt) {
    // A joystick or stick pushed part of the way walks; all the way runs.
    const float dir = input.hasMove()
                          ? input.move().x
                          : (input.isHeld(actions.right) ? 1.0f : 0.0f) - (input.isHeld(actions.left) ? 1.0f : 0.0f);

    // Horizontal movement.
    const float target = dir * c.maxSpeed;
    float accel = c.airAcceleration;
    if (body.onGround) accel = dir != 0.0f ? c.acceleration : c.deceleration;
    body.velocity.x = approach(body.velocity.x, target, accel * dt);

    // Coyote time and jump buffering make jumps forgiving.
    if (body.onGround) {
        c.coyoteTimer = c.coyoteTime;
        c.jumping = false;
    } else {
        c.coyoteTimer = std::max(0.0f, c.coyoteTimer - dt);
    }
    if (input.wasPressed(actions.jump)) {
        c.jumpBufferTimer = c.jumpBufferTime;
    } else {
        c.jumpBufferTimer = std::max(0.0f, c.jumpBufferTimer - dt);
    }
    if (c.jumpBufferTimer > 0.0f && (body.onGround || c.coyoteTimer > 0.0f)) {
        body.velocity.y = -c.jumpSpeed;
        c.jumping = true;
        c.jumpBufferTimer = 0.0f;
        c.coyoteTimer = 0.0f;
        body.onGround = false;
    }
    // Releasing jump early cuts the jump short.
    if (c.jumping && !input.isHeld(actions.jump) && body.velocity.y < 0.0f) {
        body.velocity.y *= c.jumpCutMultiplier;
        c.jumping = false;
    }

    body.velocity.y = std::min(body.velocity.y + c.gravity * dt, c.maxFallSpeed);

    if (dir != 0.0f && sprite != nullptr) sprite->flipX = dir < 0.0f;
}

void stepTopDownControl(TopDownController& c, KinematicBody& body, Sprite* sprite, const InputFrame& input,
                        const CharacterActions& actions, float dt) {
    Vec2 dir{(input.isHeld(actions.right) ? 1.0f : 0.0f) - (input.isHeld(actions.left) ? 1.0f : 0.0f),
             (input.isHeld(actions.down) ? 1.0f : 0.0f) - (input.isHeld(actions.up) ? 1.0f : 0.0f)};
    // Diagonals are as fast as straight lines (a constant, not a square
    // root, keeps the result identical everywhere).
    if (dir.x != 0.0f && dir.y != 0.0f) dir = dir * 0.70710678f;
    // A joystick or stick: its direction, and as fast as it is pushed.
    if (input.hasMove()) dir = input.move();
    const bool moving = dir.x != 0.0f || dir.y != 0.0f;
    const Vec2 target = dir * c.maxSpeed;
    const float maxDelta = (moving ? c.acceleration : c.deceleration) * dt;
    // Each axis approaches its target, so starting and stopping feel the
    // same in every direction.
    body.velocity.x = approach(body.velocity.x, target.x, maxDelta);
    body.velocity.y = approach(body.velocity.y, target.y, maxDelta);
    if (moving) {
        // Facing is a direction: a half-pushed stick faces as far as a full one.
        const float length = std::sqrt(dir.x * dir.x + dir.y * dir.y);
        c.facing = input.hasMove() && length > 0.0f ? dir * (1.0f / length) : dir;
        if (dir.x != 0.0f && sprite != nullptr) sprite->flipX = dir.x < 0.0f;
    }
}

std::vector<physics::Convex> characterShape(const ColliderSet& colliders, const Transform& world) {
    std::vector<ColliderPiece> pieces;
    appendColliders(colliders, world, pieces);
    const bool anySolid = std::ranges::any_of(pieces, [](const ColliderPiece& p) { return !p.isTrigger; });
    std::vector<physics::Convex> shape;
    shape.reserve(pieces.size());
    for (const ColliderPiece& p : pieces) {
        if (!p.isTrigger || !anySolid) shape.push_back(p.shape);
    }
    return shape;
}

Gait gaitOf(const KinematicBody& body, const TopDownController* controller) {
    if (controller != nullptr) return Gait::Steered;
    return body.floating ? Gait::Drifting : Gait::Walking;
}

physics::MoveResult moveBody(const physics::CollisionWorld& world, KinematicBody& body,
                             std::span<const physics::Convex> shape, Gait gait, float dt,
                             std::span<const physics::SolidOwner> ignore) {
    const Vec2 delta = body.velocity * dt;
    const bool floating = gait != Gait::Walking;
    physics::MoveOptions options;
    options.ignore = ignore;
    options.floating = floating;
    // A body on the ground stays on it while walking down slopes and small steps.
    if (!floating && body.onGround && body.velocity.y >= 0.0f) options.snapDown = std::abs(delta.x) + 1.0f;
    const physics::MoveResult r = world.moveShape(shape, delta, options);
    body.hitCeiling = r.hitTop;
    if (floating) {
        body.onGround = false;
        body.hitWall = r.hitCount > 0;
        // Steered along a slanted wall, it keeps the speed it wants: the controller would
        // take the part the wall adds for a mistake, and slow it down.
        const bool getsAlong = gait == Gait::Steered && dot(r.moved, delta) > 0.02f * dot(delta, delta);
        for (const physics::MoveHit& hit : r.allHits()) {
            const bool slanted = std::min(std::abs(hit.normal.x), std::abs(hit.normal.y)) > 0.01f;
            const float into = dot(body.velocity, hit.normal);
            if (into < 0.0f && !(getsAlong && slanted)) body.velocity -= hit.normal * into;
        }
        return r;
    }
    body.onGround = r.hitBottom;
    body.hitWall = r.hitLeft || r.hitRight;
    if (r.hitBottom && body.velocity.y > 0.0f) body.velocity.y = 0.0f;
    if (r.hitTop && body.velocity.y < 0.0f) body.velocity.y = 0.0f;
    if ((r.hitLeft && body.velocity.x < 0.0f) || (r.hitRight && body.velocity.x > 0.0f)) body.velocity.x = 0.0f;
    return r;
}

void resetMotion(KinematicBody* body, PlatformerController* platformer) {
    if (body != nullptr) {
        const bool floating = body->floating; // a setting, not motion
        *body = KinematicBody{};
        body->floating = floating;
    }
    if (platformer != nullptr) {
        platformer->coyoteTimer = 0.0f;
        platformer->jumpBufferTimer = 0.0f;
        platformer->jumping = false;
    }
}

Rect tilemapBounds(const Scene& scene) {
    Rect bounds{};
    bool have = false;
    for (const Entity e : scene.entities()) {
        const auto* map = scene.tryGet<Tilemap>(e);
        if (map == nullptr || scene.tryGet<Transform>(e) == nullptr) continue;
        const Rect b = map->worldBounds(scene.worldPosition(e));
        bounds = have ? unite(bounds, b) : b;
        have = true;
    }
    return bounds;
}

namespace {

physics::Shape shapeOf(project::TileCollision c) {
    switch (c) {
        case project::TileCollision::Solid: return physics::Shape::Solid;
        case project::TileCollision::None: return physics::Shape::Empty;
        case project::TileCollision::OneWay: return physics::Shape::OneWay;
        case project::TileCollision::SlopeUpRight: return physics::Shape::SlopeUpRight;
        case project::TileCollision::SlopeUpLeft: return physics::Shape::SlopeUpLeft;
    }
    return physics::Shape::Solid;
}

} // namespace

void addTilemapCollision(const Scene& scene, physics::CollisionWorld& world, const project::TilesetLibrary* tilesets) {
    // Tilemaps use their world position; rotation and scale do not apply to them.
    for (const Entity e : scene.entities()) {
        const auto* map = scene.tryGet<Tilemap>(e);
        if (map == nullptr || !map->solid || scene.tryGet<Transform>(e) == nullptr) continue;
        const project::Tileset* tileset = tilesets != nullptr ? tilesets->forTexture(map->tileset, map->tileSize) : nullptr;
        physics::SolidGrid grid;
        grid.origin = scene.worldPosition(e);
        grid.cellSize = map->tileSize;
        grid.width = map->width;
        grid.height = map->height;
        grid.solid.reserve(map->tiles.size());
        for (const int tile : map->tiles) {
            physics::Shape shape = tile >= 0 ? physics::Shape::Solid : physics::Shape::Empty;
            if (tile >= 0 && tileset != nullptr) shape = shapeOf(tileset->info(tile).collision);
            grid.solid.push_back(static_cast<std::uint8_t>(shape));
        }
        world.addGrid(std::move(grid));
    }
}

void animateAvatar(scene::Avatar& a, const KinematicBody* body, bool platformer, float dt) {
    constexpr float kMoving = 1.0f; // units per second
    int pose = 0;
    if (body != nullptr) {
        const Vec2 v = body->velocity;
        if (platformer) {
            if (!body->onGround) pose = v.y < 0.0f ? 2 : 3;
            else pose = std::abs(v.x) > kMoving ? 1 : 0;
            if (v.x > kMoving) a.facing = "right";
            else if (v.x < -kMoving) a.facing = "left";
        } else {
            const bool moving = std::abs(v.x) > kMoving || std::abs(v.y) > kMoving;
            pose = moving ? 1 : 0;
            if (moving) {
                // Diagonals keep the way it already faced when that is one of the two.
                const bool horizontal = a.facing == "left" || a.facing == "right";
                const float ax = std::abs(v.x);
                const float ay = std::abs(v.y);
                const bool sideways = ax > ay * 1.2f || (ax * 1.2f >= ay && horizontal);
                if (sideways) a.facing = v.x > 0.0f ? "right" : "left";
                else a.facing = v.y > 0.0f ? "down" : "up";
            }
        }
    }
    if (pose != a.pose) {
        a.pose = pose;
        a.time = 0.0f;
    }
    a.time += dt;
    const auto p = static_cast<avatar::Pose>(pose);
    const avatar::Direction d = a.facing == "left"   ? avatar::Direction::Left
                                : a.facing == "down" ? avatar::Direction::Down
                                : a.facing == "up"   ? avatar::Direction::Up
                                                     : avatar::Direction::Right;
    const int count = std::max(1, avatar::frameCount(p, d));
    a.frame = static_cast<int>(std::floor(a.time * avatar::framesPerSecond(p))) % count;
}

namespace {

// How far a shake moves the view now: wobbling quickly and unevenly, from
// the time left (so it is the same everywhere it is worked out).
Vec2 shakeWobble(float t) {
    return {0.6f * std::sin(t * 61.3f) + 0.4f * std::sin(t * 97.1f + 1.7f),
            0.6f * std::sin(t * 53.9f + 0.9f) + 0.4f * std::sin(t * 89.3f + 2.3f)};
}

// How far a turned view reaches from its middle along each world axis.
Vec2 turnedHalf(Vec2 half, float degrees) {
    if (degrees == 0.0f) return half;
    const float r = degrees * 3.14159265358979f / 180.0f;
    const float c = std::abs(std::cos(r));
    const float s = std::abs(std::sin(r));
    return {half.x * c + half.y * s, half.x * s + half.y * c};
}

} // namespace

void updateCameras(Scene& scene, const CameraStep& step) {
    auto& reg = scene.registry();
    const float dt = step.dt;
    reg.each<Camera>([&](Entity e, Camera& cam) {
        Vec2 target = cam.position;
        if (reg.tryGet<Transform>(e) != nullptr) target = scene.worldPosition(e);
        bool following = false;
        if (!cam.follow.isNil()) {
            const Entity followed = scene.findById(cam.follow);
            if (reg.tryGet<Transform>(followed) != nullptr) {
                target = scene.worldPosition(followed);
                following = true;
            }
        }
        // Looking ahead: towards where the followed entity goes, kept when it
        // stops, turning to the other side over about half a second.
        if (following && (cam.lookAhead.x > 0.0f || cam.lookAhead.y > 0.0f)) {
            if (!cam.placed) cam.lastTarget = target;
            Vec2 goal = cam.look;
            if (dt > 0.0f) {
                const Vec2 speed = (target - cam.lastTarget) / dt;
                const float still = 3.0f; // world units a second: not going that way
                if (cam.lookAhead.x > 0.0f && std::abs(speed.x) > still) {
                    goal.x = speed.x > 0.0f ? cam.lookAhead.x : -cam.lookAhead.x;
                }
                if (cam.lookAhead.y > 0.0f && std::abs(speed.y) > still) {
                    goal.y = speed.y > 0.0f ? cam.lookAhead.y : -cam.lookAhead.y;
                }
            }
            const float k = dt > 0.0f ? std::min(1.0f, dt / 0.5f) : 0.0f;
            cam.look = cam.look + (goal - cam.look) * k;
            cam.lastTarget = target;
            target = target + cam.look;
        } else {
            cam.look = {};
            cam.lastTarget = target;
        }
        target = target + cam.offset;
        Vec2 place = target;
        if (cam.placed) {
            // The dead zone: the view moves only when the target leaves the box.
            place = cam.position;
            const auto follow = [](float at, float goal, float half) {
                if (goal > at + half) return goal - half;
                if (goal < at - half) return goal + half;
                return at;
            };
            place.x = follow(place.x, target.x, cam.deadZone.x * 0.5f);
            place.y = follow(place.y, target.y, cam.deadZone.y * 0.5f);
            if (cam.smoothing > 0.0f) {
                const float k = dt > 0.0f ? 1.0f - std::exp(-dt / cam.smoothing) : 0.0f;
                place = cam.position + (place - cam.position) * k;
            }
        }
        const Rect limits = cam.bounds.w > 0.0f && cam.bounds.h > 0.0f ? cam.bounds : step.bounds;
        if (cam.clampToBounds && !limits.empty()) {
            const float zoom = std::max(cam.zoom * step.viewZoom, 1.0e-3f);
            const Vec2 view{step.viewSize.x * cam.area.w, step.viewSize.y * cam.area.h};
            const Vec2 half = turnedHalf(view * (0.5f / zoom), cam.rotation);
            const auto clampAxis = [](float v, float lo, float hi, float halfExtent) {
                if (hi - lo <= 2.0f * halfExtent) return (lo + hi) * 0.5f; // world smaller than view: centre
                return std::clamp(v, lo + halfExtent, hi - halfExtent);
            };
            place.x = clampAxis(place.x, limits.left(), limits.right(), half.x);
            place.y = clampAxis(place.y, limits.top(), limits.bottom(), half.y);
        }
        cam.position = place;
        cam.placed = true;
        // Shaking: fading out over the seconds it was given, the same
        // wherever it is worked out (from the game's time).
        const float left = cameraShakeLeft(cam, step.time);
        if (left > 0.0f) {
            const float fade = left / cam.shakeLength;
            const float strength = cam.shake * fade * fade;
            cam.shakeOffset = shakeWobble(left) * strength;
            cam.shakeTurn = 0.6f * std::sin(left * 43.7f + 0.5f) * std::min(strength * 0.15f, 3.0f);
        } else {
            cam.shakeOffset = {};
            cam.shakeTurn = 0.0f;
        }
    });
}

} // namespace px::runtime

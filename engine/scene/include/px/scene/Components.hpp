#pragma once

#include "px/assets/AssetId.hpp"
#include "px/core/Color.hpp"
#include "px/core/Guid.hpp"
#include "px/core/Math.hpp"
#include "px/scene/Registry.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Built-in component types. Components are plain data. Fields marked
// "runtime" are simulation state and are not written to scene files.
// The file representation of each component is documented in
// docs/project-format.md.
namespace px::scene {

// Every entity has exactly one EntityInfo (added by Scene::createEntity).
// The parent/child hierarchy is kept by Scene (Scene::parent, setParent).
struct EntityInfo {
    Guid id;          // stable identity, persisted; used for references and networking
    std::string name; // display name; not required to be unique
};

// Position, rotation and scale relative to the parent entity (or to the
// world for entities without a parent). Scene::worldTransform composes them.
struct Transform {
    Vec2 position{};       // world units (1 unit = 1 pixel at zoom 1), Y-down
    float rotation = 0.0f; // degrees, clockwise
    Vec2 scale{1.0f, 1.0f};
};

// Maps a point from the space described by `space` (e.g. a parent's world
// transform) to the space `space` itself is in: scale, rotate, translate.
[[nodiscard]] Vec2 transformPoint(const Transform& space, Vec2 local);
// The inverse of transformPoint. Axes with zero scale map to 0.
[[nodiscard]] Vec2 inverseTransformPoint(const Transform& space, Vec2 point);
// World transform of a child with transform `local` under a parent whose
// world transform is `parent`. Rotations add and scales multiply per axis
// (no shear: a rotated parent with non-uniform scale is approximated).
[[nodiscard]] Transform compose(const Transform& parent, const Transform& local);

struct Sprite {
    assets::AssetId texture;
    Rect source{};             // texel rectangle; empty = whole texture
    Vec2 size{16.0f, 16.0f};   // world size before Transform.scale
    Vec2 pivot{0.5f, 0.5f};    // normalized point of the sprite placed at Transform.position
    Color tint = colors::white;
    int layer = 0;             // draw order: lower layers are drawn first
    bool flipX = false;
    bool flipY = false;
    bool visible = true;
};

// Frame-based animation that drives Sprite::source.
// Interim: frames live inline; animation clips become assets in Milestone 5.
struct SpriteAnimation {
    std::vector<Rect> frames;
    float framesPerSecond = 8.0f;
    bool loop = true;
    bool playing = true;
    float time = 0.0f; // runtime
};

// Grid of tiles drawn from a tileset texture. Transform.position is the
// top-left corner of tile (0, 0). Tile values index the tileset left-to-right,
// top-to-bottom; -1 means empty. When `solid`, every non-empty tile collides.
struct Tilemap {
    assets::AssetId tileset;
    Vec2 tileSize{16.0f, 16.0f};
    int tilesetColumns = 1;
    int width = 0;
    int height = 0;
    std::vector<int> tiles; // row-major, width * height entries
    bool solid = true;
    int layer = 0;
    Color tint = colors::white;

    [[nodiscard]] int tileAt(int x, int y) const {
        if (x < 0 || y < 0 || x >= width || y >= height) return -1;
        return tiles[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
    }
    [[nodiscard]] Rect worldBounds(Vec2 origin) const {
        return {origin.x, origin.y, tileSize.x * static_cast<float>(width), tileSize.y * static_cast<float>(height)};
    }
};

// Axis-aligned box centred on Transform.position + offset.
// Solid colliders block kinematic bodies; triggers only report overlaps.
struct BoxCollider {
    Vec2 size{16.0f, 16.0f};
    Vec2 offset{};
    bool isTrigger = false;
    bool oneWay = false; // solid only from above: bodies jump up through it (platforms)

    [[nodiscard]] Rect worldRect(Vec2 position) const { return Rect::fromCenter(position + offset, size); }
};

// A body moved by gameplay code and stopped by solid geometry.
struct KinematicBody {
    Vec2 velocity{};         // runtime
    bool onGround = false;   // runtime
    bool hitCeiling = false; // runtime
    bool hitWall = false;    // runtime
    Entity ground;           // runtime: solid entity it stands on (null for tiles); used to carry riders
};

// Reusable side-view character movement. Requires Transform, BoxCollider and
// KinematicBody. Reads the "move_left", "move_right" and "jump" actions.
struct PlatformerController {
    float maxSpeed = 110.0f;        // units/s
    float acceleration = 1200.0f;   // units/s^2 on the ground
    float deceleration = 1600.0f;   // units/s^2 on the ground with no input
    float airAcceleration = 900.0f; // units/s^2 in the air
    float jumpSpeed = 300.0f;       // initial upward speed, units/s
    float gravity = 900.0f;         // units/s^2
    float maxFallSpeed = 420.0f;    // units/s
    float jumpCutMultiplier = 0.45f; // upward speed kept when jump is released early
    float coyoteTime = 0.08f;       // s after leaving a ledge during which jumping still works
    float jumpBufferTime = 0.10f;   // s a jump press is remembered before landing

    float coyoteTimer = 0.0f;       // runtime
    float jumpBufferTimer = 0.0f;   // runtime
    bool jumping = false;           // runtime
};

// Reusable top-down character movement: seen from above, no gravity, moving
// in all eight directions at the same speed. Requires Transform, BoxCollider
// and KinematicBody. Reads the "move_left", "move_right", "move_up" and
// "move_down" actions.
struct TopDownController {
    float maxSpeed = 80.0f;       // units/s
    float acceleration = 900.0f;  // units/s^2 while moving
    float deceleration = 1200.0f; // units/s^2 with no input
    Vec2 facing{0.0f, 1.0f};      // runtime: last direction moved in (length 1), for scripts
};

// Labels for finding and classifying entities from scripts ("coin", "enemy").
struct Tags {
    std::vector<std::string> values;

    [[nodiscard]] bool has(std::string_view tag) const {
        return std::find(values.begin(), values.end(), tag) != values.end();
    }
};

// A value a scene gives to a script property: number, boolean, string or 2D vector.
using ScriptValue = std::variant<double, bool, std::string, Vec2>;

struct ScriptProperty {
    std::string name;
    ScriptValue value;
};

// One Luau behaviour (a script asset) attached to an entity. `properties`
// override the defaults the script declares; the script defines the
// available names and their types. See docs/scripting.md.
struct AttachedScript {
    assets::AssetId script;
    std::vector<ScriptProperty> properties;

    [[nodiscard]] const ScriptProperty* findProperty(std::string_view name) const {
        for (const auto& p : properties) {
            if (p.name == name) return &p;
        }
        return nullptr;
    }
};

// The behaviours attached to an entity. Each runs as its own instance, in
// list order. (Scene format 2 allowed one, as the "Script" component.)
struct Scripts {
    std::vector<AttachedScript> items;
};

// Marks the locally or remotely controlled player character. In
// multiplayer, entities with a Player component in the scene are templates:
// each player who joins gets a copy, placed where the template was.
struct Player {
    Vec2 spawnPoint{};             // runtime: captured from Transform at session start
    int owner = 0;                 // runtime: id of the controlling player in multiplayer (0: the local player)
    std::string name;              // runtime: that player's display name
};

// Scene camera. Follows an entity (by stable id) if `follow` is set.
struct Camera {
    Guid follow;
    float zoom = 1.0f;
    bool clampToBounds = true;  // keep the view inside the union of tilemap bounds
    Vec2 position{};            // runtime: world point at the centre of the view
};

// Plays animation clips (assets, "*.anim.json") on the entity's Sprite.
// With a PlatformerController or TopDownController the idle/run/jump/fall
// clips follow the movement; a script can play any clip
// (entity:playAnimation), and `clip` plays when nothing else applies.
struct Animator {
    assets::AssetId clip;
    assets::AssetId idle;
    assets::AssetId run;
    assets::AssetId jump;
    assets::AssetId fall;
    float speed = 1.0f;          // playback speed (1 = the clips' own speed)
    bool playing = true;
    assets::AssetId current;     // runtime: the clip playing
    assets::AssetId scripted;    // runtime: chosen by a script (nil: automatic)
    float time = 0.0f;           // runtime: seconds into the current clip
};

// The root of an entity tree made from a prefab: placed in Studio or
// spawned by a script (World.spawn). Studio uses it to update instances when
// the prefab changes (docs/prefabs.md). The ids of the other entities of an
// instance are derived from the root's id (project::prefabEntityId).
struct PrefabInstance {
    assets::AssetId prefab;
};

// Plays a sound from the entity while `playing` is true: the loop of a
// waterfall, a machine's hum, the music of a place (docs/audio.md).
// Positional sounds are heard from where the entity is (louder on screen,
// panned to their side); others the same everywhere.
struct AudioSource {
    assets::AssetId sound;
    float volume = 1.0f;
    float pitch = 1.0f;     // playback speed: 2 is an octave up
    bool loop = true;
    bool playing = true;
    bool positional = true;
    float range = 0.0f;     // positional: silent this far away (0: what is on screen, fading beyond it)
};

// Text drawn with a bitmap font (docs/text.md). In the world it moves with
// the entity (a sign, a name above a head); on the screen (`screen`) it is
// part of the HUD and stays put. A screen text inside a player's character
// is shown only to that player.
struct Text {
    std::string text;              // UTF-8; "\n" starts a new line
    assets::AssetId font;          // nil: the built-in pixel font
    float scale = 1.0f;            // whole numbers keep pixel fonts crisp
    Color color = colors::white;
    // The point of the text placed at the position: "top-left", "top",
    // "top-right", "left", "center", "right", "bottom-left", "bottom",
    // "bottom-right". On the screen also the point of the screen measured from.
    std::string anchor = "top-left";
    std::string align = "left";    // lines within the text: "left", "center", "right"
    float wrapWidth = 0.0f;        // longer lines break at spaces (0: only at new lines)
    float lineSpacing = 0.0f;      // extra pixels between lines
    Color shadow = colors::transparent;     // a one-pixel drop shadow (transparent: none)
    Color background = colors::transparent; // a box behind the text (transparent: none)
    float padding = 2.0f;          // around the text inside the box
    int layer = 100;               // draw order (screen texts: among themselves, above the world)
    bool screen = false;
    bool visible = true;
};

inline constexpr std::size_t kMaxTextLength = 2000; // bytes

// Draws the entity as an avatar (docs/avatars.md): a 24x32 figure from the
// avatar catalog. In a player's character it wears that player's own avatar;
// elsewhere (and while editing) `look`. It walks, jumps and falls with the
// entity's KinematicBody and turns the way it moves (top-down games: also
// towards and away from the camera).
struct Avatar {
    std::string look;           // "s2;face_smile;..."; empty: the default look
    bool playerLook = true;     // in a player's character: their avatar instead of `look`
    Vec2 offset{};              // the middle of the figure, from the entity's position
    std::string facing = "right"; // "right", "left", "down" (towards the camera) or "up"
    int layer = 0;              // draw order, as Sprite.layer
    bool visible = true;
    int pose = 0;               // runtime: 0 standing, 1 walking, 2 jumping, 3 falling
    int frame = 0;              // runtime: the frame of the pose
    float time = 0.0f;          // runtime: seconds in the pose
};

} // namespace px::scene

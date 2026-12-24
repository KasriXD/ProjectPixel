#pragma once

#include "px/assets/AssetId.hpp"
#include "px/core/Color.hpp"
#include "px/core/Guid.hpp"
#include "px/core/Math.hpp"
#include "px/scene/Registry.hpp"

#include <algorithm>
#include <optional>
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
    bool operator==(const Transform&) const = default;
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
// The transform `t` (0..1) of the way from `from` to `to`, for drawing between
// two moments (between ticks, or between two snapshots in multiplayer;
// docs/smooth-movement.md): position and scale in a straight line, rotation
// the short way round. A scale that changes sign (a flip) switches halfway
// instead of shrinking through zero. nullopt when the position jumps by more
// than `jump` world units (a teleport or a respawn): not blended.
[[nodiscard]] std::optional<Transform> blendTransforms(const Transform& from, const Transform& to, float t, float jump);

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
    // A material (docs/shaders.md): a shader asset that changes how the
    // picture looks, its params ("name=value"), and how it is laid over what
    // is behind it ("normal", "add" or "multiply").
    assets::AssetId shader;
    std::vector<std::string> shaderParams;
    std::string blend = "normal";
    // Its shape for lights (docs/lighting.md#normal-maps): a picture of the
    // same layout whose colours say which way each pixel faces.
    assets::AssetId normalMap;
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
    assets::AssetId normalMap; // the tiles' shape for lights: a picture laid out as the tileset

    [[nodiscard]] int tileAt(int x, int y) const {
        if (x < 0 || y < 0 || x >= width || y >= height) return -1;
        return tiles[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
    }
    [[nodiscard]] Rect worldBounds(Vec2 origin) const {
        return {origin.x, origin.y, tileSize.x * static_cast<float>(width), tileSize.y * static_cast<float>(height)};
    }
};

// Colliders are what the physics, the triggers and the rays go by (docs/physics.md).
// Solid ones block what moves; triggers only report overlaps. They turn (and flip, when
// a scale is negative) with their entity, but keep the size they were given. An entity may
// have several of them: together they are one shape. `offset` is where they are, around
// the entity's position. scene/Colliders.hpp gives them as shapes.
struct BoxCollider {
    Vec2 size{16.0f, 16.0f};
    Vec2 offset{};
    bool isTrigger = false;
    bool oneWay = false;  // solid only from above: bodies jump up through it (platforms)
    bool upright = false; // does not turn with its entity

    // The box while its entity is not turned.
    [[nodiscard]] Rect worldRect(Vec2 position) const { return Rect::fromCenter(position + offset, size); }
};

struct CircleCollider {
    float radius = 8.0f;
    Vec2 offset{};
    bool isTrigger = false;
};

// A box of `size` whose shorter ends are round.
struct CapsuleCollider {
    Vec2 size{12.0f, 24.0f};
    Vec2 offset{};
    bool isTrigger = false;
    bool upright = false;
};

// Any outline that does not cross itself.
struct PolygonCollider {
    std::vector<Vec2> points{{0.0f, -8.0f}, {8.0f, 8.0f}, {-8.0f, 8.0f}};
    Vec2 offset{};
    bool isTrigger = false;
    bool oneWay = false; // solid only from above
    bool upright = false;
};

// A body moved by gameplay code and stopped by solid geometry.
struct KinematicBody {
    // Seen from above: no floors or ceilings, it slides along whatever it meets
    // (as TopDownController bodies always do).
    bool floating = false;
    Vec2 velocity{};         // runtime
    bool onGround = false;   // runtime
    bool hitCeiling = false; // runtime
    bool hitWall = false;    // runtime
    Entity ground;           // runtime: solid entity it stands on (null for tiles); used to carry riders
    Vec2 groundPoint{};      // runtime: where it stands on it
};

// Something that falls, slides, rolls, tumbles, bounces, stacks and can be
// pushed: crates, balls, rocks, planks. The engine moves it (docs/physics.md);
// characters stand on it and push it by walking into it. Its shape is its solid
// colliders and those of its children that have no body of their own. Needs a
// Transform (ignored on entities with a KinematicBody).
struct PhysicsBody {
    float gravity = 900.0f;        // units/s^2 downwards (0: top-down games, floating things)
    float bounce = 0.0f;           // 0: stops where it hits; 1: bounces back as fast
    float friction = 600.0f;       // units/s^2 of slowing while sliding on the ground (without gravity: always)
    float rollingFriction = 40.0f; // units/s^2 of slowing while rolling on the ground
    float drag = 0.0f;             // share of its speed lost per second in the air
    float mass = 1.0f;             // heavier things are harder to push and move less from impulses
    float maxSpeed = 800.0f;       // units/s on each axis
    bool pushable = true;          // characters push it by walking into it
    bool turns = true;             // rolls, tips over and spins (false: it keeps its turn)
    Vec2 velocity{};               // runtime: of its middle
    float spin = 0.0f;             // runtime: degrees per second, clockwise
    bool onGround = false;         // runtime
};

// Reusable side-view character movement. Requires Transform, KinematicBody and
// a collider. Reads the "move_left", "move_right" and "jump" actions.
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
// in all eight directions at the same speed. Requires Transform, KinematicBody
// and a collider. Reads the "move_left", "move_right", "move_up" and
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
    // The team (docs/teams.md): on a character, the team its player is on; on a
    // multiplayer template, the team whose players spawn from it ("" for anyone).
    std::string team;
    // runtime: in multiplayer, the player's app is in the background or their
    // connection was lost; their place is kept for a while (docs/multiplayer.md#staying-connected).
    bool away = false;
};

// Scene camera (docs/cameras.md). Follows an entity (by stable id) if
// `follow` is set. A scene can have several: every enabled one is drawn in
// its part of the screen, by `order`; the first enabled one is the main
// camera (sounds are heard from it, the game's buttons are under it).
struct Camera {
    Guid follow;
    float zoom = 1.0f;
    bool clampToBounds = true; // keep the view inside `bounds` (none: the union of tilemap bounds)
    // Cameras 2.0: each written to files only when changed (kFieldWrittenIfChanged).
    float rotation = 0.0f;             // degrees the camera is turned clockwise (the world turns the other way)
    Vec2 offset{};                     // added to the followed point (world units)
    Vec2 deadZone{};                   // the followed entity moves freely in a box this big around the centre
    float smoothing = 0.0f;            // seconds the view takes to catch up most of the way (0: at once)
    Vec2 lookAhead{};                  // how far the view looks ahead, in the way the followed entity moves
    Rect bounds{};                     // the view stays inside it (empty: inside the tilemaps)
    bool enabled = true;               // drawn
    int order = 0;                     // several cameras: higher ones are drawn on top
    Rect area{0.0f, 0.0f, 1.0f, 1.0f}; // where on the screen, as parts of it ([0, 0, 1, 1]: all of it)
    Color background{0, 0, 0, 0};      // filled behind this camera's view (see-through: nothing)
    Color border{0, 0, 0, 0};          // a frame drawn inside its area (see-through: none): minimaps, split screens
    float borderWidth = 1.0f;          // game pixels
    float shake = 0.0f;                // runtime: how far a shake moves it, world units (Camera.shake)
    float shakeLength = 0.0f;          // runtime: seconds the shake lasts (it fades out over them)
    float shakeStart = 0.0f;           // runtime: the game's time when it started (seconds)
    Vec2 position{};                   // runtime: world point at the centre of the view
    Vec2 look{};                       // runtime: the look-ahead now
    Vec2 lastTarget{};                 // runtime: where the followed entity was (for its direction)
    Vec2 shakeOffset{};                // runtime: this moment's shake
    float shakeTurn = 0.0f;            // runtime: this moment's shake, turning (degrees)
    bool placed = false;               // runtime: placed once (it follows from there)
};

// Shakes a camera `strength` world units for `seconds` from the game's time
// `now` (docs/cameras.md#shake), fading out; a shake weaker than the one
// going on is not noticed.
void shakeCamera(Camera& camera, float strength, float seconds, float now);
// Seconds of the camera's shake still to come at the game's time `now`.
[[nodiscard]] float cameraShakeLeft(const Camera& camera, float now);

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

// Marks one of a scene's services (docs/game-structure.md): the fixed
// top-level parts of the game tree (World, Shared, Server Scripts, ...).
// project::ensureServices adds them; scene/Services.hpp says what each holds.
struct Service {
    std::string kind; // "world", "atmosphere", "shared", "serverScripts", ...
};

// A module script in the game tree: code other scripts share. require("Name")
// runs its script once and gives every caller what it returned; Name is the
// name of the entity that has this component.
struct ModuleScript {
    assets::AssetId script;
};

// A team of players (docs/teams.md): an item in the Teams service, whose name
// is the team's name.
struct Team {
    Color color{230, 70, 70, 255};
    bool autoAssign = true; // players who join go to the auto-assign team with the fewest players
};

// A drawing layer (docs/layers.md): an item in the Layers service that gives
// a layer number (the `layer` of sprites, tilemaps, texts, ...) a name and
// settings. The entity's name is the layer's name. Parallax: the layer moves
// `parallax` times as far as the camera (0: it stays on the screen, like a
// sky; 0.5: half as far, far away; 1: with the world; above 1: in front),
// and looks exactly as placed when the camera's middle is at `anchor`.
struct Layer {
    int number = 0;             // the layer number these settings are for
    Vec2 parallax{1.0f, 1.0f};  // how far it moves with the camera, sideways and up or down
    Vec2 anchor{};              // where the camera's middle is when the layer looks as placed
    float zoomRate = 1.0f;      // how much a camera's zoom reaches it (0: not at all, 1: fully)
    Vec2 scroll{};              // world units a second it drifts by itself (clouds)
    Vec2 repeat{};              // repeats its pictures every this many world units (0: once)
    bool visible = true;        // drawn
    Color tint = colors::white; // multiplies the colours of everything on it
    bool sortByY = false;       // lower on the screen in front (top-down games); tilemaps by rows
    // Darkened by the Atmosphere's Lighting (docs/lighting.md#layers-the-darkness-does-not-cover):
    // off, the layer keeps its own colours in the dark (a sky, a lit window).
    bool lit = true;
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
    // Outline fonts (docs/text.md#outline-fonts): the letters' size in game
    // pixels (0: the font's own). Bitmap fonts are drawn at the size they
    // were made at (use scale).
    float size = 0.0f;
    float scale = 1.0f;            // whole numbers keep pixel fonts crisp
    Color color = colors::white;
    // The point of the text placed at the position: "top-left", "top",
    // "top-right", "left", "center", "right", "bottom-left", "bottom",
    // "bottom-right". On the screen also the point of the screen measured from.
    std::string anchor = "top-left";
    std::string align = "left";    // lines within the text: "left", "center", "right"
    // Which way its paragraphs read (docs/text.md#right-to-left-and-joined-letters):
    // "auto" (from the first letter that has a direction: Arabic and Hebrew
    // read right to left), "ltr" or "rtl".
    std::string direction = "auto";
    // Rich text (docs/text.md#rich-text): tags in square brackets colour
    // words, make them bold, slanted, underlined or struck through, and put
    // pictures in the text ("[color=gold][b]key[/b][/color] [icon=key]").
    bool richText = false;
    // Typing out (docs/text.md#typing-out): the letters appear one after
    // another, this many a second (0: all at once). Changing the text types
    // it again; rich text's [pause=N] and [speed=N] pace it.
    float typingSpeed = 0.0f;
    assets::AssetId typingSound; // played as letters appear, on each player's device (none: silent)
    // Runtime: the game's time typing started, in seconds (kTypingNotStarted:
    // at the end of this tick; kTypingSkipped: shown whole).
    float typingStart = -1.0f;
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
// Text::typingStart values that are not a time (as text::kTypingNotStarted and text::kTypingSkipped).
inline constexpr float kTypingNotStarted = -1.0f;
inline constexpr float kTypingSkipped = -2.0f;
inline constexpr float kMaxTypingSpeed = 1000.0f; // letters a second

// Sends out little particles: smoke, sparks, dust, rain, magic (docs/effects.md).
// Only drawn: they do not collide, and each player's screen makes its own (so
// they cost the network nothing). Scripts add bursts with entity:emit(count).
struct ParticleEmitter {
    assets::AssetId texture;          // nil: little squares
    Rect source{};                    // part of the texture; empty: all of it
    bool emitting = true;             // sends out `rate` particles per second
    float rate = 20.0f;
    float lifetime = 1.0f;            // seconds each particle lives
    float lifetimeVariance = 0.3f;    // up to this share shorter or longer
    float speed = 40.0f;              // units per second when it starts
    float speedVariance = 0.5f;
    float direction = -90.0f;         // degrees clockwise from right (-90: up)
    float spread = 60.0f;             // degrees around `direction` it may start in
    Vec2 gravity{};                   // units/s^2 (e.g. 0, 200: falling sparks)
    float drag = 0.0f;                // share of speed lost per second
    Vec2 area{};                      // starts anywhere in a box of this size around the entity
    float startSize = 4.0f;           // size when it starts, then...
    float endSize = 1.0f;             // ...when it ends
    Color startColor = colors::white;
    Color endColor{255, 255, 255, 0}; // fades out by default
    int maxParticles = 200;           // alive at once
    int layer = 5;                    // draw order, as Sprite.layer
    bool additive = false;            // colours add up and glow (fire, magic)
    int emitted = 0;                  // runtime: particles asked for by entity:emit, all together
};

inline constexpr int kMaxParticlesPerEmitter = 2000;

// --- Game UI (docs/game-ui.md) ---------------------------------------------------------
// Placed like a Text: on the screen (`screen`) the entity's position is measured
// from the `anchor` point of the screen and inside a player's character only that
// player sees it; in the world it sits at the entity with its anchor point.

// A box: a backdrop for a HUD, a window, a picture on the screen.
struct Panel {
    Vec2 size{80.0f, 24.0f};
    Color color{16, 16, 32, 200};
    Color borderColor = colors::transparent;
    float borderWidth = 1.0f;
    assets::AssetId texture;  // drawn stretched over the box (nil: the colour only)
    Rect source{};            // part of the texture; empty: all of it
    std::string anchor = "top-left";
    bool screen = true;
    int layer = 90;
    bool visible = true;
};

// A bar that fills up: health, energy, progress, a timer.
struct Bar {
    float value = 1.0f;
    float max = 1.0f;
    Vec2 size{24.0f, 3.0f};
    Color fillColor{88, 212, 104, 255};
    Color backColor{20, 20, 32, 200};
    Color borderColor = colors::transparent;
    std::string direction = "right"; // which way it fills: right, left, up or down
    Vec2 offset{};                    // from the entity's position (a bar above a head: 0, -14)
    std::string anchor = "center";
    bool screen = false;
    int layer = 95;
    bool visible = true;
};

// A button on the screen. Clicking or tapping it presses the input action
// `action` (as a key bound to it would), so scripts read it with Input and it
// works in multiplayer like any other input.
struct Button {
    std::string label = "OK";
    std::string action;              // an input action of the project
    Vec2 size{64.0f, 18.0f};
    Color color{56, 56, 112, 235};
    Color hoverColor{84, 84, 150, 245};
    Color pressedColor{36, 36, 80, 255};
    Color textColor = colors::white;
    Color borderColor{255, 255, 255, 110};
    float textScale = 1.0f;
    std::string anchor = "top-left";
    int layer = 110;
    bool visible = true;
    bool enabled = true;             // off: shown greyed out, not clickable
};

// Makes the scene dark (docs/effects.md#lighting): everything is drawn in the
// `ambient` colour except where Lights shine. The screen (HUD) stays lit. The
// first Lighting in the scene counts; scripts change it for day and night.
struct Lighting {
    Color ambient{40, 40, 72, 255}; // white: no darkness
    bool enabled = true;
    int detail = 1; // light pixels a game pixel (1 to 4): sharper light and shadows (docs/lighting.md#detail)
};

// A soft round light, seen where a Lighting component makes the scene dark
// (docs/lighting.md). Shadow casters block it.
struct Light {
    Color color{255, 236, 200, 255};
    float radius = 64.0f;   // world units
    float intensity = 1.0f; // how strong (more than 1 lights up the middle fully)
    Vec2 offset{};          // from the entity's position
    float flicker = 0.0f;   // 0: steady; up to 1: like a flame
    bool enabled = true;
    // "point": from a point, round; "sun": from far away, over everything, one way.
    std::string kind = "point";
    float cone = 360.0f;        // degrees it shines across: 360 all round, less a spotlight
    float angle = 0.0f;         // degrees: where a spotlight points, or the way the sun's light goes (0 right, 90 down)
    float coneSoftness = 0.25f; // how soft a spotlight's sides are: 0 sharp, 1 fading from its middle line
    float softness = 1.0f;      // 0: a hard round edge; 1: fades from the middle to the edge
    int steps = 0;              // 0: smooth; 1 to 16: in bands of light (pixel-art lights)
    float size = 4.0f;          // how big the light itself is (world units; the sun: degrees): softer shadows
    bool shadows = true;        // shadow casters block it
    float shadowLength = 0.0f;  // world units shadows reach (0: to the edge of the light)
    // How high it is, for normal maps (docs/lighting.md#normal-maps): a point
    // light's height above the ground in world units, the sun's in degrees.
    float height = 32.0f;
    float elevation = 45.0f;
};

// Stops light (docs/lighting.md#shadow-casters): Lights behind it, as seen
// from them, are blocked, so it casts a shadow.
struct ShadowCaster {
    // "box" (size, turned with the entity), "circle" (size.x across), "picture"
    // (the outline of the sprite's picture) or "tiles" (a tilemap's solid tiles).
    std::string shape = "box";
    Vec2 size{};             // 0: the sprite's size, else its colliders as they are
    Vec2 offset{};           // from the entity's position
    float opacity = 1.0f;    // how much light it stops: 1 all of it, 0.5 half
    float height = 1.0f;     // times a light's shadowLength (taller things cast longer shadows)
    bool selfShadow = false; // its own picture darkened too (else it is lit where the light reaches it)
    bool enabled = true;
    // The colour of the light it lets through (coloured glass): black lets none
    // through; with `opacity` under 1, some light keeps its own colour.
    Color color{0, 0, 0, 255};
};

// Screen effects (docs/screen-effects.md): items in the Screen Effects
// service, each with one of the components below, work on the whole picture
// of the game in the tree's order, each on what the one before made.
// Sizes are in game pixels. Off `coversScreen`, an effect works on the world
// only (the game's screen items are drawn after it, sharp); effects that
// cover the screen items come after all of those that do not.

// Bright parts of the picture glow: their light spreads softly around them.
struct Glow {
    float threshold = 0.6f;     // 0 to 1: how bright a colour must be to glow
    float strength = 1.0f;      // how much glow is added (0: none)
    float radius = 6.0f;        // how far it spreads, in game pixels
    Color tint = colors::white; // the glow's colour is multiplied by this
    bool coversScreen = false;  // also the game's screen items (texts, panels, bars, buttons)
    bool enabled = true;
};

// Colour grading: the picture's colours changed as a whole (a warm sunset, a
// cold night, a washed-out memory, black and white).
struct ColorGrade {
    float brightness = 0.0f;    // -1 to 1: darker or lighter
    float contrast = 1.0f;      // 0 to 3: 0 grey, 1 as it is, more: stronger
    float saturation = 1.0f;    // 0 to 3: 0 black and white, 1 as it is, more: stronger colours
    float hue = 0.0f;           // degrees every colour turns round the colour wheel
    float warmth = 0.0f;        // -1 (colder, bluer) to 1 (warmer, more orange)
    Color tint = colors::white; // multiplies every colour
    // A look-up picture (a colour table made in a paint program, N*N x N
    // pixels); none: no table. docs/screen-effects.md#look-up-pictures.
    assets::AssetId lookup;
    float amount = 1.0f; // 0 to 1: how much of the graded picture is used
    bool coversScreen = false;
    bool enabled = true;
};

// The whole picture softly blurred (out of focus, behind a menu, dizzy).
struct Blur {
    float radius = 2.0f; // game pixels
    bool coversScreen = false;
    bool enabled = true;
};

// The picture bent: waves (under water), ripples (a shock wave), shimmering
// heat, or a lens that bulges (negative amounts pinch).
struct Distortion {
    std::string kind = "wave"; // "wave", "ripple", "heat" or "lens"
    float amount = 2.0f;       // game pixels the picture moves (lens: how strongly it bulges)
    float size = 32.0f;        // game pixels from one wave or ripple to the next (heat: its bubbles; lens: its radius)
    float speed = 1.0f;        // waves a second (heat: how fast it shimmers)
    Vec2 centre{0.5f, 0.5f};   // ripple and lens: where, as parts of the screen (0.5, 0.5: the middle)
    bool coversScreen = false;
    bool enabled = true;
};

// An old screen: dark lines between rows, a curved glass, darker corners,
// colour fringes, a grille, noise, flicker and fewer colours.
struct RetroScreen {
    float scanlines = 0.35f; // 0 to 1: how dark the lines between rows are
    float lineSize = 1.0f;   // game pixels from one line to the next
    float curve = 0.15f;     // 0 to 1: how curved the glass is
    float vignette = 0.3f;   // 0 to 1: how much darker the corners are
    float fringe = 0.5f;     // game pixels red and blue are pushed apart at the edges
    float grille = 0.0f;     // 0 to 1: the red, green and blue stripes of an old monitor
    float noise = 0.04f;     // 0 to 1: the picture's grain
    float flicker = 0.0f;    // 0 to 1: the brightness wavers
    int colors = 0;          // shades of each of red, green and blue (2 to 64; 0: all)
    bool coversScreen = true;
    bool enabled = true;
};

// A creator's own shader (docs/shaders.md) run over the whole picture:
// sample(uv) reads the screen.
struct ScreenShader {
    assets::AssetId shader;
    std::vector<std::string> shaderParams; // "name=value", as a Sprite's
    bool coversScreen = false;
    bool enabled = true;
};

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

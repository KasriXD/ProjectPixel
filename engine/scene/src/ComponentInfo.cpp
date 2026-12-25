#include "px/scene/ComponentInfo.hpp"

#include "px/physics/Shapes.hpp"
#include "px/shading/Shader.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <unordered_map>
#include <utility>

namespace px::scene {

namespace {

// --- Descriptor builders -----------------------------------------------------------------------

template <class T>
struct MemberTraits;
template <class C, class M>
struct MemberTraits<M C::*> {
    using Class = C;
    using Member = M;
};

template <class M>
constexpr FieldKind kindOf() {
    if constexpr (std::is_same_v<M, float>) return FieldKind::Float;
    else if constexpr (std::is_same_v<M, int>) return FieldKind::Int;
    else if constexpr (std::is_same_v<M, bool>) return FieldKind::Bool;
    else if constexpr (std::is_same_v<M, std::string>) return FieldKind::String;
    else if constexpr (std::is_same_v<M, Vec2>) return FieldKind::Vec2;
    else if constexpr (std::is_same_v<M, Rect>) return FieldKind::Rect;
    else if constexpr (std::is_same_v<M, Color>) return FieldKind::Color;
    else if constexpr (std::is_same_v<M, assets::AssetId>) return FieldKind::Asset;
    else if constexpr (std::is_same_v<M, Guid>) return FieldKind::EntityRef;
    else if constexpr (std::is_same_v<M, std::vector<std::string>>) return FieldKind::StringList;
    else if constexpr (std::is_same_v<M, std::vector<Rect>>) return FieldKind::RectList;
    else if constexpr (std::is_same_v<M, std::vector<Vec2>>)
        return FieldKind::PointList;
    else static_assert(sizeof(M) == 0, "no FieldKind for this member type");
}

template <auto Member>
void* accessMember(void* component) {
    using C = typename MemberTraits<decltype(Member)>::Class;
    return &(static_cast<C*>(component)->*Member);
}

void* accessWhole(void* component) { return component; }

template <auto Member>
FieldInfo field(std::string_view name, std::string_view description) {
    using M = typename MemberTraits<decltype(Member)>::Member;
    FieldInfo f;
    f.name = name;
    f.description = description;
    f.kind = kindOf<M>();
    f.access = &accessMember<Member>;
    if constexpr (std::is_same_v<M, int>) f.step = 1.0f;
    return f;
}

// A field whose value is the whole component (structured kinds).
FieldInfo wholeField(std::string_view name, FieldKind kind, std::string_view description) {
    FieldInfo f;
    f.name = name;
    f.description = description;
    f.kind = kind;
    f.access = &accessWhole;
    return f;
}

template <class T>
ComponentInfo component(std::string_view name, std::string_view category, std::string_view description,
                        std::span<const FieldInfo> fields, std::span<const std::string_view> required = {},
                        std::uint32_t flags = kComponentNone) {
    ComponentInfo c;
    c.name = name;
    c.category = category;
    c.description = description;
    c.fields = fields;
    c.requiredComponents = required;
    c.flags = flags;
    c.has = [](const Scene& s, Entity e) { return s.tryGet<T>(e) != nullptr; };
    c.get = [](Scene& s, Entity e) -> void* { return s.tryGet<T>(e); };
    c.getConst = [](const Scene& s, Entity e) -> const void* { return s.tryGet<T>(e); };
    c.add = [](Scene& s, Entity e) { s.set<T>(e, T{}); };
    c.remove = [](Scene& s, Entity e) { s.registry().remove<T>(e); };
    c.defaults = []() -> const void* {
        static const T fresh{};
        return &fresh;
    };
    return c;
}

constexpr double kInf = kUnbounded;

constexpr std::string_view kUprightHelp = "Stays as it is however its entity turns (and keeps a physics body from "
                                          "turning).";
// Any of these gives an entity a shape.
constexpr std::string_view kAnyCollider = "BoxCollider|CircleCollider|CapsuleCollider|PolygonCollider";

// --- Tables -------------------------------------------------------------------------------------
// Field order is the order fields are written to files. Descriptions are
// shown as Studio tooltips and in docs/components.md.

struct Tables {
    std::vector<FieldInfo> transform{
        field<&Transform::position>("position", "Position relative to the parent, in world units (pixels at zoom 1). "
                                                "Y points down.")
            .withStep(1.0f),
        field<&Transform::rotation>("rotation", "Rotation in degrees, clockwise, relative to the parent.")
            .withStep(1.0f),
        field<&Transform::scale>("scale", "Scale relative to the parent. Negative values mirror.").withStep(0.05f),
    };
    std::vector<FieldInfo> sprite{
        field<&Sprite::texture>("texture", "The image to draw.")
            .ofAsset(assets::AssetType::Texture)
            .withFlags(kFieldRequired),
        field<&Sprite::source>("source", "Part of the image to draw, in texels [x, y, w, h]. Empty = the whole "
                                         "image."),
        field<&Sprite::size>("size", "Size in world units before scaling.").withRange(0.0, kInf, true).withStep(1.0f),
        field<&Sprite::pivot>("pivot", "Point of the sprite placed at the entity's position: [0, 0] = top-left, "
                                       "[0.5, 0.5] = centre.")
            .withStep(0.05f),
        field<&Sprite::tint>("tint", "Colour multiplied with the image; alpha makes it transparent."),
        field<&Sprite::layer>("layer", "Draw order: lower layers are drawn first (further back)."),
        field<&Sprite::flipX>("flipX", "Mirror horizontally."),
        field<&Sprite::flipY>("flipY", "Mirror vertically."),
        field<&Sprite::visible>("visible", "Whether the sprite is drawn."),
        field<&Sprite::shader>("shader", "A shader that changes how the picture looks: outlines, flashes, waves, "
                                         "colour swaps (docs/shaders.md). None = drawn as it is.")
            .ofAsset(assets::AssetType::Shader)
            .withFlags(kFieldOptional | kFieldWrittenIfChanged),
        field<&Sprite::shaderParams>("shaderParams", "The shader's params for this sprite, as name=value "
                                                     "(\"strength=0.5\", \"edge=#ffcc00\"); params not listed "
                                                     "keep the shader's starting values.")
            .withFlags(kFieldWrittenIfChanged)
            .withCount(0, kMaxShaderParams)
            .withLength(3, 200)
            .withItemCheck(&shading::checkSetting),
        field<&Sprite::blend>("blend", "How the picture is laid over what is behind it: \"normal\" covers it, "
                                       "\"add\" adds its colours (glows, fire), \"multiply\" darkens by them "
                                       "(shadows, tinted glass).")
            .withChoices(blendModes)
            .withFlags(kFieldWrittenIfChanged),
        field<&Sprite::normalMap>("normalMap", "A normal map: a picture laid out like the sprite's whose colours "
                                               "say which way each pixel faces, so lights follow its shape "
                                               "(docs/lighting.md#normal-maps). None = flat.")
            .ofAsset(assets::AssetType::Texture)
            .withFlags(kFieldOptional | kFieldWrittenIfChanged),
    };
    std::vector<FieldInfo> spriteAnimation{
        field<&SpriteAnimation::frames>("frames", "Frames as texel rectangles [x, y, w, h] of the sprite's image, "
                                                  "in playing order.")
            .withFlags(kFieldRequired)
            .withCount(1, kMaxAnimationFrames),
        field<&SpriteAnimation::framesPerSecond>("framesPerSecond", "Playback speed.")
            .withRange(0.0, 240.0, true)
            .withStep(0.5f),
        field<&SpriteAnimation::loop>("loop", "Start again after the last frame."),
        field<&SpriteAnimation::playing>("playing", "Whether the animation plays when the game starts."),
        field<&SpriteAnimation::time>("time", "Seconds played so far.").withFlags(kFieldRuntime),
    };
    std::vector<FieldInfo> tilemap{
        field<&Tilemap::tileset>("tileset", "Image with the tiles, in cells of tileSize, numbered left to right, top "
                                            "to bottom from 0.")
            .ofAsset(assets::AssetType::Texture)
            .withFlags(kFieldRequired),
        field<&Tilemap::tileSize>("tileSize", "Size of one tile in world units and in tileset texels.")
            .withRange(0.0, kInf, true)
            .withStep(1.0f),
        field<&Tilemap::tilesetColumns>("tilesetColumns", "Number of tile columns in the tileset image.")
            .withRange(1.0, kInf),
        field<&Tilemap::solid>("solid", "Every non-empty tile blocks moving bodies."),
        field<&Tilemap::layer>("layer", "Draw order: lower layers are drawn first (further back)."),
        field<&Tilemap::tint>("tint", "Colour multiplied with every tile."),
        field<&Tilemap::normalMap>("normalMap", "A normal map laid out like the tileset, so lights follow the tiles' "
                                                "shapes (docs/lighting.md#normal-maps). None = flat.")
            .ofAsset(assets::AssetType::Texture)
            .withFlags(kFieldOptional | kFieldWrittenIfChanged),
        wholeField("rows", FieldKind::TileGrid,
                   "The tiles, one string per row: tile numbers or '.' for empty, "
                   "separated by spaces. The top-left tile is at the entity's position.")
            .withFlags(kFieldRequired),
    };
    std::vector<FieldInfo> boxCollider{
        field<&BoxCollider::size>("size", "Width and height of the box.").withRange(0.0, kInf, true).withStep(1.0f),
        field<&BoxCollider::offset>("offset", "Centre of the box relative to the entity's position.").withStep(1.0f),
        field<&BoxCollider::isTrigger>("isTrigger", "Triggers do not block; they report overlaps to scripts "
                                                    "(TriggerEnter/TriggerExit).")
            .withLabel("Trigger"),
        field<&BoxCollider::oneWay>("oneWay", "A solid box that is only a floor: bodies jump up through it, walk "
                                              "through it sideways and land on top (platforms).")
            .withLabel("One-way"),
        field<&BoxCollider::upright>("upright", kUprightHelp).withFlags(kFieldWrittenIfChanged),
    };
    std::vector<FieldInfo> circleCollider{
        field<&CircleCollider::radius>("radius", "From its middle to its edge.")
            .withRange(0.0, kInf, true)
            .withStep(0.5f),
        field<&CircleCollider::offset>("offset", "Its middle relative to the entity's position.").withStep(1.0f),
        field<&CircleCollider::isTrigger>("isTrigger", "Triggers do not block; they report overlaps to scripts "
                                                       "(TriggerEnter/TriggerExit).")
            .withLabel("Trigger"),
    };
    std::vector<FieldInfo> capsuleCollider{
        field<&CapsuleCollider::size>("size", "Width and height. The two shorter ends are round, so taller than wide "
                                              "stands and wider than tall lies down.")
            .withRange(0.0, kInf, true)
            .withStep(1.0f),
        field<&CapsuleCollider::offset>("offset", "Its middle relative to the entity's position.").withStep(1.0f),
        field<&CapsuleCollider::isTrigger>("isTrigger", "Triggers do not block; they report overlaps to scripts "
                                                        "(TriggerEnter/TriggerExit).")
            .withLabel("Trigger"),
        field<&CapsuleCollider::upright>("upright", kUprightHelp).withFlags(kFieldWrittenIfChanged),
    };
    std::vector<FieldInfo> polygonCollider{
        field<&PolygonCollider::points>("points", "The corners, one after the other around the shape, relative to the "
                                                  "entity's position. The outline may bend inwards but not cross "
                                                  "itself.")
            .withRange(-100000.0, 100000.0)
            .withCount(3, physics::kMaxPolygonPoints)
            .withPointsCheck(&physics::polygonProblem)
            .withStep(1.0f),
        field<&PolygonCollider::offset>("offset", "Moves the whole shape.").withStep(1.0f),
        field<&PolygonCollider::isTrigger>("isTrigger", "Triggers do not block; they report overlaps to scripts "
                                                        "(TriggerEnter/TriggerExit).")
            .withLabel("Trigger"),
        field<&PolygonCollider::oneWay>("oneWay", "A solid shape that is only a floor: bodies jump up through it, "
                                                  "walk through it sideways and land on top (hills, bridges).")
            .withLabel("One-way"),
        field<&PolygonCollider::upright>("upright", kUprightHelp).withFlags(kFieldWrittenIfChanged),
    };
    std::vector<FieldInfo> kinematicBody{
        field<&KinematicBody::floating>("floating", "Seen from above: there are no floors or ceilings, and it slides "
                                                    "along whatever it meets. Bodies with a TopDownController always "
                                                    "do.")
            .withFlags(kFieldWrittenIfChanged),
        field<&KinematicBody::velocity>("velocity", "Units per second.").withFlags(kFieldRuntime),
        field<&KinematicBody::onGround>("onGround", "Standing on something.").withFlags(kFieldRuntime),
        field<&KinematicBody::hitCeiling>("hitCeiling", "Bumped into something above this tick.")
            .withFlags(kFieldRuntime),
        field<&KinematicBody::hitWall>("hitWall", "Bumped into something sideways this tick.").withFlags(kFieldRuntime),
    };
    std::vector<FieldInfo> physicsBody{
        field<&PhysicsBody::gravity>("gravity", "Pull downwards in units per second per second (0: top-down "
                                                "games, things that float).")
            .withRange(-10000.0, 10000.0)
            .withStep(10.0f),
        field<&PhysicsBody::bounce>("bounce", "How much it bounces back when it hits something: 0 stops, 1 "
                                              "bounces back as fast as it came.")
            .withRange(0.0, 1.0)
            .withStep(0.05f),
        field<&PhysicsBody::friction>("friction", "How quickly it stops sliding on the ground, in units per "
                                                  "second per second (without gravity: always). It is also what makes "
                                                  "it roll instead of slide.")
            .withRange(0.0, 100000.0)
            .withStep(10.0f),
        field<&PhysicsBody::rollingFriction>("rollingFriction", "How quickly it stops rolling on the ground, in units "
                                                                "per second per second (0: it rolls on for ever).")
            .withRange(0.0, 100000.0)
            .withStep(5.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&PhysicsBody::drag>("drag", "Share of its speed lost per second in the air (0: none).")
            .withRange(0.0, 100.0)
            .withStep(0.1f),
        field<&PhysicsBody::mass>("mass", "Heavier things are harder to push and move less from impulses.")
            .withRange(0.0, 100000.0, true)
            .withStep(0.1f),
        field<&PhysicsBody::maxSpeed>("maxSpeed", "Fastest speed on each axis, units per second.")
            .withRange(0.0, 100000.0)
            .withStep(10.0f),
        field<&PhysicsBody::pushable>("pushable", "Characters push it by walking into it."),
        field<&PhysicsBody::turns>("turns", "It rolls, tips over and spins. Off: however it is hit, it keeps the turn "
                                            "it has.")
            .withFlags(kFieldWrittenIfChanged),
        field<&PhysicsBody::velocity>("velocity", "Units per second, of its middle.").withFlags(kFieldRuntime),
        field<&PhysicsBody::spin>("spin", "How fast it turns, degrees per second, clockwise.").withFlags(kFieldRuntime),
        field<&PhysicsBody::onGround>("onGround", "Resting on something.").withFlags(kFieldRuntime),
    };
    std::vector<FieldInfo> platformer{
        field<&PlatformerController::maxSpeed>("maxSpeed", "Top running speed, units per second.")
            .withRange(0.0, kInf)
            .withStep(1.0f),
        field<&PlatformerController::acceleration>("acceleration", "Speed gained per second on the ground.")
            .withRange(0.0, kInf)
            .withStep(10.0f),
        field<&PlatformerController::deceleration>("deceleration", "Speed lost per second on the ground with no "
                                                                   "input.")
            .withRange(0.0, kInf)
            .withStep(10.0f),
        field<&PlatformerController::airAcceleration>("airAcceleration", "Speed gained per second in the air.")
            .withRange(0.0, kInf)
            .withStep(10.0f),
        field<&PlatformerController::jumpSpeed>("jumpSpeed", "Initial upward speed of a jump.")
            .withRange(0.0, kInf)
            .withStep(1.0f),
        field<&PlatformerController::gravity>("gravity", "Downward acceleration, units per second squared.")
            .withRange(0.0, kInf)
            .withStep(10.0f),
        field<&PlatformerController::maxFallSpeed>("maxFallSpeed", "Falling speed limit.")
            .withRange(0.0, kInf)
            .withStep(1.0f),
        field<&PlatformerController::jumpCutMultiplier>("jumpCutMultiplier", "Fraction of upward speed kept when the "
                                                                             "jump button is released early.")
            .withRange(0.0, 1.0)
            .withStep(0.01f),
        field<&PlatformerController::coyoteTime>("coyoteTime", "Seconds after walking off a ledge during which "
                                                               "jumping still works.")
            .withRange(0.0, kInf)
            .withStep(0.01f),
        field<&PlatformerController::jumpBufferTime>("jumpBufferTime", "Seconds a jump press is remembered before "
                                                                       "landing.")
            .withRange(0.0, kInf)
            .withStep(0.01f),
        field<&PlatformerController::coyoteTimer>("coyoteTimer", "Coyote time left.").withFlags(kFieldRuntime),
        field<&PlatformerController::jumpBufferTimer>("jumpBufferTimer", "Buffered jump time left.")
            .withFlags(kFieldRuntime),
        field<&PlatformerController::jumping>("jumping", "Rising from a jump.").withFlags(kFieldRuntime),
    };
    std::vector<FieldInfo> topDown{
        field<&TopDownController::maxSpeed>("maxSpeed", "Top walking speed, units per second (also diagonally).")
            .withRange(0.0, kInf)
            .withStep(1.0f),
        field<&TopDownController::acceleration>("acceleration", "Speed gained per second while a direction is "
                                                                "held.")
            .withRange(0.0, kInf)
            .withStep(10.0f),
        field<&TopDownController::deceleration>("deceleration", "Speed lost per second with no input.")
            .withRange(0.0, kInf)
            .withStep(10.0f),
        field<&TopDownController::facing>("facing", "Last direction moved in.").withFlags(kFieldRuntime),
    };
    std::vector<FieldInfo> player{
        field<&Player::spawnPoint>("spawnPoint", "Where the player respawns (its position when the game started).")
            .withFlags(kFieldRuntime),
        field<&Player::owner>("owner", "In multiplayer, the id of the player controlling this character (0 when "
                                       "playing alone).")
            .withFlags(kFieldRuntime),
        field<&Player::name>("name", "In multiplayer, the controlling player's name.").withFlags(kFieldRuntime),
        field<&Player::team>("team", "The team this character is on (a team in Teams; empty: none). In "
                                     "multiplayer, players on that team spawn from this character; empty: anyone "
                                     "does."),
        field<&Player::away>("away", "In multiplayer, the player's app is in the background or their connection "
                                     "was lost; the server keeps their place for a minute (PlayerAway, PlayerBack).")
            .withFlags(kFieldRuntime),
    };
    std::vector<FieldInfo> camera{
        field<&Camera::follow>("follow", "Entity to keep in the centre of the view (none: the camera's own "
                                         "position).")
            .withFlags(kFieldOptional),
        field<&Camera::zoom>("zoom", "Screen pixels per world unit.").withRange(0.0, 64.0, true).withStep(0.05f),
        field<&Camera::clampToBounds>("clampToBounds", "Keep the view inside `bounds`, or without bounds inside "
                                                       "the level (the union of all tilemaps)."),
        field<&Camera::rotation>("rotation", "Degrees the camera is turned clockwise: the world on the screen turns "
                                             "the other way. Pixel art stays sharp when turned with smooth movement.")
            .withRange(-3600.0, 3600.0)
            .withStep(1.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::offset>("offset", "Added to the followed point, in world units: [0, -40] shows more of what "
                                         "is above the player.")
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::deadZone>("deadZone", "Width and height of a box around the centre of the view in which the "
                                             "followed entity moves without the camera moving (world units).")
            .withRange(0.0, 100000.0)
            .withStep(1.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::smoothing>("smoothing", "Seconds the camera takes to catch up most of the way (0: at once). "
                                               "0.1 to 0.3 feels soft.")
            .withRange(0.0, 10.0)
            .withStep(0.01f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::lookAhead>("lookAhead", "How far the view looks ahead of the followed entity, sideways and "
                                               "up or down, in the way it moves (world units). It keeps looking "
                                               "that way when the entity stops.")
            .withRange(0.0, 100000.0)
            .withStep(1.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::bounds>("bounds", "With clampToBounds, the view stays inside this world rectangle (x, y, "
                                         "width, height). Empty: inside the tilemaps.")
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::enabled>("enabled", "Drawn. Turn cameras on and off to switch between them; the first "
                                           "enabled one is the main camera (sounds, the game's buttons).")
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::order>("order", "With several cameras: higher ones are drawn on top of lower ones.")
            .withRange(-1000.0, 1000.0)
            .withStep(1.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::area>("area", "Where on the screen the view is drawn, as parts of the screen (x, y, width, "
                                     "height): [0, 0, 1, 1] is all of it, [0.75, 0.05, 0.2, 0.2] a small map at the "
                                     "top right.")
            .withRange(0.0, 1.0)
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::background>("background", "Filled behind the view in its area (see-through: nothing, the "
                                                 "cameras below show).")
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::border>("border", "A frame around the view, inside its area (see-through: none). For "
                                         "minimaps and split screens.")
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::borderWidth>("borderWidth", "How thick the frame is, in game pixels.")
            .withRange(0.0, 64.0)
            .withFlags(kFieldWrittenIfChanged),
        field<&Camera::shake>("shake", "How far a shake moves the view, world units (scripts: Camera.shake).")
            .withFlags(kFieldRuntime),
        field<&Camera::shakeLength>("shakeLength", "Seconds the shake lasts; it fades out over them.")
            .withFlags(kFieldRuntime),
        field<&Camera::shakeStart>("shakeStart", "The game's time when the shake started (seconds).")
            .withFlags(kFieldRuntime),
        field<&Camera::position>("position", "World point at the centre of the view.").withFlags(kFieldRuntime),
        field<&Camera::look>("look", "How far it looks ahead now.").withFlags(kFieldRuntime),
        field<&Camera::lastTarget>("lastTarget", "Where the followed entity was (for the way it moves).")
            .withFlags(kFieldRuntime),
        field<&Camera::shakeOffset>("shakeOffset", "How far the shake moves the view now.").withFlags(kFieldRuntime),
        field<&Camera::shakeTurn>("shakeTurn", "How far the shake turns the view now (degrees).")
            .withFlags(kFieldRuntime),
        field<&Camera::placed>("placed", "Placed once; it follows from there.").withFlags(kFieldRuntime),
    };
    std::vector<FieldInfo> tags{
        field<&Tags::values>("values", "Labels scripts can search for (World.findWithTag) and test "
                                       "(entity:hasTag).")
            .withCount(0, kMaxTags)
            .withLength(1, kMaxTagLength),
    };
    std::vector<FieldInfo> animator{
        field<&Animator::clip>("clip", "Plays when no other clip applies (no controller, or its clip is not set).")
            .ofAsset(assets::AssetType::Animation)
            .withFlags(kFieldOptional),
        field<&Animator::idle>("idle", "With a controller: standing still.")
            .ofAsset(assets::AssetType::Animation)
            .withFlags(kFieldOptional),
        field<&Animator::run>("run", "With a controller: moving (on the ground).")
            .ofAsset(assets::AssetType::Animation)
            .withFlags(kFieldOptional),
        field<&Animator::jump>("jump", "With a PlatformerController: going up in the air.")
            .ofAsset(assets::AssetType::Animation)
            .withFlags(kFieldOptional),
        field<&Animator::fall>("fall", "With a PlatformerController: coming down in the air.")
            .ofAsset(assets::AssetType::Animation)
            .withFlags(kFieldOptional),
        field<&Animator::speed>("speed", "Playback speed: 1 plays the clips at their own speed, 2 twice as fast.")
            .withRange(0.0, 16.0)
            .withStep(0.05f),
        field<&Animator::playing>("playing", "Whether clips advance (false holds the current frame)."),
        field<&Animator::current>("current", "The clip playing now.")
            .ofAsset(assets::AssetType::Animation)
            .withFlags(kFieldRuntime),
        field<&Animator::scripted>("scripted", "The clip a script chose with entity:playAnimation (none: automatic).")
            .ofAsset(assets::AssetType::Animation)
            .withFlags(kFieldRuntime),
        field<&Animator::time>("time", "Seconds into the current clip.").withFlags(kFieldRuntime),
    };
    std::vector<std::string_view> serviceKinds{"world",  "atmosphere",    "layers",      "screenEffects", "loadsFirst",
                                               "shared", "serverScripts", "serverVault", "playerScreen",  "playerSetup",
                                               "audio",  "teams",         "chat"};
    std::vector<FieldInfo> service{
        field<&Service::kind>("kind", "Which service this is.").withChoices(serviceKinds).withFlags(kFieldRequired),
    };
    std::vector<FieldInfo> moduleScript{
        field<&ModuleScript::script>("script", "The Luau file whose code this module runs. Other scripts get what "
                                               "it returns with require(\"<this entity's name>\").")
            .ofAsset(assets::AssetType::Script)
            .withFlags(kFieldRequired),
    };
    std::vector<FieldInfo> layer{
        field<&Layer::number>("number", "Which layer these settings are for: the `layer` number of the sprites, "
                                        "tilemaps, texts and effects on it.")
            .withRange(-100000.0, 100000.0)
            .withStep(1.0f),
        field<&Layer::parallax>("parallax", "How far the layer moves with the camera, sideways and up or down: 1 "
                                            "with the world, 0.5 half as far (far away), 0 not at all (it stays "
                                            "on the screen, like a sky), 1.5 further (in front).")
            .withRange(-10.0, 10.0)
            .withStep(0.05f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Layer::anchor>("anchor", "Where the camera's middle is when the layer looks exactly as placed "
                                        "(world units).")
            .withFlags(kFieldWrittenIfChanged),
        field<&Layer::zoomRate>("zoomRate", "How much a camera's zoom reaches the layer: 1 fully, 0.5 half as much "
                                            "(a camera at 4x shows it at 2x), 0 not at all.")
            .withRange(0.0, 4.0)
            .withStep(0.05f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Layer::scroll>("scroll", "World units a second the layer drifts by itself, like clouds (with "
                                        "`repeat`, for ever).")
            .withRange(-100000.0, 100000.0)
            .withStep(1.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Layer::repeat>("repeat", "Repeats the layer's pictures every this many world units, sideways and "
                                        "up or down, across the whole view (0: once). Put them between the "
                                        "anchor and one repeat from it.")
            .withRange(0.0, 100000.0)
            .withStep(1.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Layer::visible>("visible", "Drawn. Scripts can hide a layer, like a roof when the player walks in.")
            .withFlags(kFieldWrittenIfChanged),
        field<&Layer::tint>("tint", "Multiplies the colours of everything on the layer: a blue-grey makes far "
                                    "layers look further away; see-through fades it.")
            .withFlags(kFieldWrittenIfChanged),
        field<&Layer::sortByY>("sortByY", "Things lower on the screen are drawn in front of things higher up "
                                          "(top-down games); tilemaps by rows of tiles.")
            .withFlags(kFieldWrittenIfChanged),
        field<&Layer::lit>("lit", "Darkened by the Atmosphere's darkness. Off: the layer keeps its own colours in "
                                  "the dark (a sky, lit windows).")
            .withFlags(kFieldWrittenIfChanged),
    };
    std::vector<FieldInfo> team{
        field<&Team::color>("color", "The team's colour: name tags and lists show it."),
        field<&Team::autoAssign>("autoAssign", "Players who join are put on the auto-assign team with the fewest "
                                               "players."),
    };
    std::vector<FieldInfo> prefabInstance{
        field<&PrefabInstance::prefab>("prefab", "The prefab this entity and its children were made from.")
            .ofAsset(assets::AssetType::Prefab)
            .withFlags(kFieldRequired),
    };
    std::vector<FieldInfo> audioSource{
        field<&AudioSource::sound>("sound", "The sound to play.")
            .ofAsset(assets::AssetType::Sound)
            .withFlags(kFieldOptional),
        field<&AudioSource::volume>("volume", "1 plays it as it is, 0.5 at half volume.")
            .withRange(0.0, 4.0)
            .withStep(0.05f),
        field<&AudioSource::pitch>("pitch", "Playback speed: 2 is an octave up and twice as fast.")
            .withRange(0.25, 4.0)
            .withStep(0.05f),
        field<&AudioSource::loop>("loop", "Starts again at the end (false: plays once each time it starts)."),
        field<&AudioSource::playing>("playing", "Plays while true; scripts switch it (entity.soundPlaying)."),
        field<&AudioSource::positional>("positional", "Heard from where the entity is: louder on screen, panned to "
                                                      "its side. False: the same everywhere."),
        field<&AudioSource::range>("range", "Positional: silent this far from the camera's centre, in world units "
                                            "(0: full volume on screen, fading over half a screen beyond it).")
            .withRange(0.0, kInf)
            .withStep(1.0f),
    };
    std::vector<std::string_view> anchors{"top-left", "top",    "top-right",   "left",  "center",
                                          "right",    "bottom-left", "bottom", "bottom-right"};
    std::vector<std::string_view> aligns{"left", "center", "right"};
    std::vector<std::string_view> blendModes{"normal", "add", "multiply"};
    std::vector<std::string_view> textDirections{"auto", "ltr", "rtl"};
    std::vector<FieldInfo> text{
        field<&Text::text>("text", "What it says (UTF-8; a new line starts a new line).")
            .withLength(0, kMaxTextLength)
            .withFlags(kFieldMultiline),
        field<&Text::font>("font", "A font asset: an outline font or a bitmap font (none: the built-in 8-pixel font).")
            .ofAsset(assets::AssetType::Font)
            .withFlags(kFieldOptional),
        field<&Text::size>("size", "Outline fonts: how tall the letters are, in game pixels (0: the font's own "
                                   "size). Drawn sharp at any size; bitmap fonts ignore it (use scale).")
            .withRange(0.0, static_cast<double>(512))
            .withStep(1.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Text::scale>("scale", "Size: 2 draws every pixel of the font as 2 by 2 (whole numbers stay crisp).")
            .withRange(0.0, 64.0, true)
            .withStep(0.25f),
        field<&Text::color>("color", "The colour of the letters."),
        field<&Text::anchor>("anchor", "The point of the text placed at the entity's position. Screen texts: also "
                                       "the corner or edge of the screen the position is measured from.")
            .withChoices(anchors),
        field<&Text::align>("align", "How the lines of a text of several lines line up.").withChoices(aligns),
        field<&Text::direction>("direction", "Which way it reads: auto (from its first letter that has a "
                                             "direction: Arabic and Hebrew right to left), ltr or rtl.")
            .withChoices(textDirections)
            .withFlags(kFieldWrittenIfChanged),
        field<&Text::richText>("richText", "Rich text: tags in square brackets change words: [b]bold[/b], "
                                           "[i]slanted[/i], [u]underlined[/u], [s]struck through[/s], "
                                           "[color=gold]colours[/color], and put pictures in: [icon=coin] "
                                           "(docs/text.md#rich-text). \"[[\" shows a \"[\".")
            .withFlags(kFieldWrittenIfChanged),
        field<&Text::typingSpeed>("typingSpeed", "Typing out: letters appear one after another, this many a second "
                                                 "(0: all at once). Changing the text types it again; in rich text "
                                                 "[pause=1] waits a second and [speed=2]...[/speed] types twice as "
                                                 "fast (docs/text.md#typing-out).")
            .withRange(0.0, static_cast<double>(kMaxTypingSpeed))
            .withStep(1.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Text::typingSound>("typingSound", "A sound played as letters appear while it types out (on each "
                                                 "player's device).")
            .ofAsset(assets::AssetType::Sound)
            .withFlags(kFieldOptional),
        field<&Text::typingStart>("typingStart", "The game's time typing out started, in seconds (-1: at the end "
                                                 "of this tick, -2: skipped, shown whole).")
            .withFlags(kFieldRuntime),
        field<&Text::wrapWidth>("wrapWidth", "Lines longer than this break between words, in font pixels (0: "
                                             "only where the text has new lines).")
            .withRange(0.0, kInf)
            .withStep(1.0f),
        field<&Text::lineSpacing>("lineSpacing", "Extra space between lines, in font pixels.")
            .withRange(-64.0, 256.0)
            .withStep(1.0f),
        field<&Text::shadow>("shadow", "A drop shadow one pixel down and right (transparent: none)."),
        field<&Text::background>("background", "A box behind the text (transparent: none)."),
        field<&Text::padding>("padding", "Space around the text inside the box, in font pixels.")
            .withRange(0.0, 256.0)
            .withStep(1.0f),
        field<&Text::layer>("layer", "Draw order: higher layers are drawn later (on top). Screen texts are above "
                                     "the world and ordered among themselves."),
        field<&Text::screen>("screen", "Part of the screen (a HUD) instead of the world: the position is in "
                                       "screen pixels from the anchor. Inside a player's character only that "
                                       "player sees it."),
        field<&Text::visible>("visible", "Whether it is drawn."),
    };
    std::vector<std::string_view> facings{"right", "left", "down", "up"};
    std::vector<FieldInfo> avatar{
        field<&Avatar::look>("look", "The avatar drawn, as text (\"s2;face_smile;hair_short_brown;...\", "
                                     "docs/avatars.md); empty: the default look.")
            .withLength(0, 400),
        field<&Avatar::playerLook>("playerLook", "In a player's character: wear that player's own avatar "
                                                 "(from their account) instead of `look`."),
        field<&Avatar::offset>("offset", "Where the middle of the 24 x 32 figure is, from the entity's position."),
        field<&Avatar::facing>("facing", "Which way it looks: right, left, down (towards the camera) or up. "
                                         "Moving turns it.")
            .withChoices(facings),
        field<&Avatar::layer>("layer", "Draw order: lower layers are drawn first."),
        field<&Avatar::visible>("visible", "Whether it is drawn."),
        field<&Avatar::pose>("pose", "0 standing, 1 walking, 2 jumping, 3 falling.").withFlags(kFieldRuntime),
        field<&Avatar::frame>("frame", "The frame of the pose being shown.").withFlags(kFieldRuntime),
        field<&Avatar::time>("time", "Seconds in the current pose.").withFlags(kFieldRuntime),
    };
    std::vector<FieldInfo> particles{
        field<&ParticleEmitter::texture>("texture", "An image for each particle (none: little squares).")
            .ofAsset(assets::AssetType::Texture)
            .withFlags(kFieldOptional),
        field<&ParticleEmitter::source>("source", "The part of the image to use (empty: all of it)."),
        field<&ParticleEmitter::emitting>("emitting", "Sends out `rate` particles every second. Off: only bursts "
                                                      "(entity:emit) make particles."),
        field<&ParticleEmitter::rate>("rate", "Particles per second while emitting.").withRange(0.0, 2000.0).withStep(1.0f),
        field<&ParticleEmitter::lifetime>("lifetime", "Seconds each particle lives.").withRange(0.01, 60.0).withStep(0.05f),
        field<&ParticleEmitter::lifetimeVariance>("lifetimeVariance", "Each lives up to this share shorter or longer.")
            .withRange(0.0, 1.0)
            .withStep(0.05f),
        field<&ParticleEmitter::speed>("speed", "Starting speed, units per second.").withRange(0.0, 10000.0).withStep(1.0f),
        field<&ParticleEmitter::speedVariance>("speedVariance", "Each starts up to this share slower or faster.")
            .withRange(0.0, 1.0)
            .withStep(0.05f),
        field<&ParticleEmitter::direction>("direction", "Where they fly, in degrees clockwise from right: -90 is up, "
                                                        "90 down.")
            .withRange(-360.0, 360.0)
            .withStep(1.0f),
        field<&ParticleEmitter::spread>("spread", "How many degrees around the direction they may start in (360: "
                                                  "every way).")
            .withRange(0.0, 360.0)
            .withStep(1.0f),
        field<&ParticleEmitter::gravity>("gravity", "Pull on them, units per second per second (0, 200: they fall)."),
        field<&ParticleEmitter::drag>("drag", "Share of their speed lost every second.").withRange(0.0, 100.0).withStep(0.1f),
        field<&ParticleEmitter::area>("area", "They start anywhere in a box of this size around the entity (0, 0: "
                                              "from its middle).")
            .withRange(0.0, 100000.0)
            .withStep(1.0f),
        field<&ParticleEmitter::startSize>("startSize", "Size when they start.").withRange(0.0, 1000.0).withStep(0.5f),
        field<&ParticleEmitter::endSize>("endSize", "Size when they end.").withRange(0.0, 1000.0).withStep(0.5f),
        field<&ParticleEmitter::startColor>("startColor", "Colour when they start (multiplies the image)."),
        field<&ParticleEmitter::endColor>("endColor", "Colour when they end; transparent fades them out."),
        field<&ParticleEmitter::maxParticles>("maxParticles", "Most alive at once.")
            .withRange(1.0, static_cast<double>(kMaxParticlesPerEmitter)),
        field<&ParticleEmitter::layer>("layer", "Draw order: lower layers are drawn first."),
        field<&ParticleEmitter::additive>("additive", "Colours add up and glow where particles overlap (fire, magic)."),
        field<&ParticleEmitter::emitted>("emitted", "Particles asked for by entity:emit so far.").withFlags(kFieldRuntime),
    };
    std::vector<std::string_view> directions{"right", "left", "up", "down"};
    std::vector<FieldInfo> panel{
        field<&Panel::size>("size", "Width and height.").withRange(0.0, 100000.0).withStep(1.0f),
        field<&Panel::color>("color", "The colour of the box (with a texture: multiplies it)."),
        field<&Panel::borderColor>("borderColor", "A line around it (transparent: none)."),
        field<&Panel::borderWidth>("borderWidth", "How thick the line is.").withRange(0.0, 64.0).withStep(1.0f),
        field<&Panel::texture>("texture", "A picture stretched over the box (none: just the colour).")
            .ofAsset(assets::AssetType::Texture)
            .withFlags(kFieldOptional),
        field<&Panel::source>("source", "The part of the picture to show (empty: all of it)."),
        field<&Panel::anchor>("anchor", "The point of the box placed at the position (on the screen: also the "
                                        "point of the screen the position is measured from).")
            .withChoices(anchors),
        field<&Panel::screen>("screen", "Part of the screen (the HUD) instead of the world. Inside a player's "
                                        "character only that player sees it."),
        field<&Panel::layer>("layer", "Draw order: higher layers are drawn on top."),
        field<&Panel::visible>("visible", "Whether it is drawn."),
    };
    std::vector<FieldInfo> bar{
        field<&Bar::value>("value", "How full it is, from 0 to max.").withStep(0.1f),
        field<&Bar::max>("max", "The value of a full bar.").withRange(0.0, 1.0e9, true).withStep(0.1f),
        field<&Bar::size>("size", "Width and height.").withRange(0.0, 100000.0).withStep(1.0f),
        field<&Bar::fillColor>("fillColor", "The full part."),
        field<&Bar::backColor>("backColor", "The empty part."),
        field<&Bar::borderColor>("borderColor", "A line around it (transparent: none)."),
        field<&Bar::direction>("direction", "Which way it fills up.").withChoices(directions),
        field<&Bar::offset>("offset", "Where it is from the entity's position (a bar above a head: 0, -14).")
            .withStep(1.0f),
        field<&Bar::anchor>("anchor", "The point of the bar placed at the position (on the screen: also the "
                                      "point of the screen the position is measured from).")
            .withChoices(anchors),
        field<&Bar::screen>("screen", "Part of the screen (the HUD) instead of the world (health over an enemy)."),
        field<&Bar::layer>("layer", "Draw order: higher layers are drawn on top."),
        field<&Bar::visible>("visible", "Whether it is drawn."),
    };
    std::vector<FieldInfo> button{
        field<&Button::label>("label", "The text on it.").withLength(0, 200),
        field<&Button::action>("action", "The input action it presses (for example \"jump\" or one of your own, "
                                         "like \"shop\"); scripts read it with Input.wasPressed.")
            .withLength(0, 64),
        field<&Button::size>("size", "Width and height in screen pixels.").withRange(1.0, 100000.0).withStep(1.0f),
        field<&Button::color>("color", "The colour of the button."),
        field<&Button::hoverColor>("hoverColor", "Its colour while the mouse is over it."),
        field<&Button::pressedColor>("pressedColor", "Its colour while it is held down."),
        field<&Button::textColor>("textColor", "The colour of the label."),
        field<&Button::borderColor>("borderColor", "A line around it (transparent: none)."),
        field<&Button::textScale>("textScale", "Size of the label: 2 doubles it.").withRange(0.25, 16.0).withStep(0.25f),
        field<&Button::anchor>("anchor", "The point of the button placed at the position, and the point of the "
                                         "screen the position is measured from.")
            .withChoices(anchors),
        field<&Button::layer>("layer", "Draw order among the screen's things: higher on top (and clicked first)."),
        field<&Button::visible>("visible", "Whether it is shown (hidden buttons cannot be clicked)."),
        field<&Button::enabled>("enabled", "Off: greyed out and not clickable."),
    };
    std::vector<FieldInfo> lighting{
        field<&Lighting::ambient>("ambient", "The light everywhere: the colour things are drawn in away from "
                                             "Lights (white: no darkness)."),
        field<&Lighting::enabled>("enabled", "Whether the scene is dark."),
        field<&Lighting::detail>("detail", "Light pixels a game pixel, 1 to 4: more makes light, shadows and "
                                           "normal maps sharper on big screens (at most the screen's pixels).")
            .withRange(1.0, 4.0)
            .withFlags(kFieldWrittenIfChanged),
    };
    std::vector<std::string_view> lightKinds{"point", "sun"};
    std::vector<FieldInfo> light{
        field<&Light::color>("color", "The colour of the light."),
        field<&Light::radius>("radius", "How far it reaches, in world units.").withRange(0.0, 100000.0).withStep(1.0f),
        field<&Light::intensity>("intensity", "How strong: 1 shows things in their own colours at the middle; more "
                                              "lights up a bigger middle fully.")
            .withRange(0.0, 8.0)
            .withStep(0.05f),
        field<&Light::offset>("offset", "Where the light is, from the entity's position.").withStep(1.0f),
        field<&Light::flicker>("flicker", "0: steady; up to 1: it flickers like a flame.")
            .withRange(0.0, 1.0)
            .withStep(0.05f),
        field<&Light::enabled>("enabled", "Whether it shines."),
        // Soft light and shadows (docs/lighting.md), saved only when changed.
        field<&Light::kind>("kind", "\"point\": round, from a point (a torch, a lamp); \"sun\": from far away "
                                    "over everything, all one way (sunlight or moonlight with long shadows).")
            .withChoices(lightKinds)
            .withFlags(kFieldWrittenIfChanged),
        field<&Light::cone>("cone", "Degrees it shines across: 360 all round, less makes a spotlight (a torch "
                                    "beam, a street lamp).")
            .withRange(1.0, 360.0)
            .withStep(5.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Light::angle>("angle", "Degrees: the way a spotlight points (0 right, 90 down), turning with the "
                                      "entity; for the sun, the way its light goes.")
            .withRange(-100000.0, 100000.0)
            .withStep(5.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Light::coneSoftness>("coneSoftness", "How soft a spotlight's sides are: 0 sharp, 1 fading all the "
                                                    "way from its middle line.")
            .withRange(0.0, 1.0)
            .withStep(0.05f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Light::softness>("softness", "How soft its round edge is: 1 fades from the middle to the edge, 0 a "
                                            "hard circle of light.")
            .withRange(0.0, 1.0)
            .withStep(0.05f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Light::steps>("steps", "0: smooth; 1 to 16: the light falls off in that many bands, like light in "
                                      "pixel art.")
            .withRange(0.0, 16.0)
            .withFlags(kFieldWrittenIfChanged),
        field<&Light::size>("size", "How big the light itself is (world units; for the sun, degrees): bigger "
                                    "lights cast softer shadows, 0 sharp ones.")
            .withRange(0.0, 100000.0)
            .withStep(1.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Light::shadows>("shadows", "Whether shadow casters block it.").withFlags(kFieldWrittenIfChanged),
        field<&Light::shadowLength>("shadowLength", "How far shadows reach behind things, in world units (times "
                                                    "their height); 0: to the edge of the light.")
            .withRange(0.0, 100000.0)
            .withStep(1.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Light::height>("height", "How high a point light is above the ground, in world units: lower "
                                        "lights skim across normal maps (docs/lighting.md#normal-maps).")
            .withRange(0.0, 100000.0)
            .withStep(1.0f)
            .withFlags(kFieldWrittenIfChanged),
        field<&Light::elevation>("elevation", "How high the sun is, in degrees: 90 straight down, low suns skim "
                                              "across normal maps.")
            .withRange(0.0, 90.0)
            .withStep(5.0f)
            .withFlags(kFieldWrittenIfChanged),
    };
    std::vector<std::string_view> shadowShapes{"box", "circle", "picture", "tiles"};
    std::vector<FieldInfo> shadowCaster{
        field<&ShadowCaster::shape>("shape", "Its shape: a \"box\" (turned with the entity), a \"circle\", the "
                                             "outline of the sprite's \"picture\" (see-through parts let light "
                                             "through), or a tilemap's solid \"tiles\".")
            .withChoices(shadowShapes),
        field<&ShadowCaster::size>("size", "The box's width and height, or the circle's width (0: the sprite's "
                                           "size, else its colliders as they are).")
            .withRange(0.0, 100000.0)
            .withStep(1.0f),
        field<&ShadowCaster::offset>("offset", "Where the shape is, from the entity's position.").withStep(1.0f),
        field<&ShadowCaster::opacity>("opacity", "How much light it stops: 1 all of it, 0.5 half (glass, leaves).")
            .withRange(0.0, 1.0)
            .withStep(0.05f),
        field<&ShadowCaster::height>("height", "Times a light's shadow length: taller things cast longer shadows "
                                               "(only for lights with a shadowLength).")
            .withRange(0.0, 1000.0)
            .withStep(0.1f),
        field<&ShadowCaster::selfShadow>("selfShadow", "Its own picture is darkened too, like a solid wall seen "
                                                       "from the side; off, it is lit where the light reaches it."),
        field<&ShadowCaster::enabled>("enabled", "Whether it casts shadows."),
        field<&ShadowCaster::color>("color", "The colour of the light it lets through, like coloured glass: black "
                                             "lets none through (a plain shadow).")
            .withFlags(kFieldWrittenIfChanged),
    };
    // Screen effects (docs/screen-effects.md).
    std::vector<std::string_view> distortionKinds{"wave", "ripple", "heat", "lens"};
    std::vector<FieldInfo> glow{
        field<&Glow::threshold>("threshold", "How bright a colour must be to glow: 0 everything, 0.6 bright "
                                             "things, 0.95 only the brightest.")
            .withRange(0.0, 0.99)
            .withStep(0.05f),
        field<&Glow::strength>("strength", "How much glow is added (0: none, 1: as bright as the thing "
                                           "glowing).")
            .withRange(0.0, 8.0)
            .withStep(0.05f),
        field<&Glow::radius>("radius", "How far the glow spreads, in game pixels.").withRange(0.0, 64.0).withStep(0.5f),
        field<&Glow::tint>("tint", "The glow's colour is multiplied by this (white: the colours of the things "
                                   "glowing)."),
        field<&Glow::coversScreen>("coversScreen", "Also the game's screen items (texts, panels, bars, "
                                                   "buttons). Off: the world only."),
        field<&Glow::enabled>("enabled", "Whether the effect is on."),
    };
    std::vector<FieldInfo> colorGrade{
        field<&ColorGrade::brightness>("brightness", "Darker (down to -1) or lighter (up to 1).")
            .withRange(-1.0, 1.0)
            .withStep(0.02f),
        field<&ColorGrade::contrast>("contrast", "0 makes everything grey, 1 leaves it, more makes darks darker "
                                                 "and lights lighter.")
            .withRange(0.0, 3.0)
            .withStep(0.02f),
        field<&ColorGrade::saturation>("saturation", "0 black and white, 1 as it is, more: stronger colours.")
            .withRange(0.0, 3.0)
            .withStep(0.02f),
        field<&ColorGrade::hue>("hue", "Degrees every colour turns round the colour wheel (120: red becomes "
                                       "green).")
            .withRange(-180.0, 180.0)
            .withStep(1.0f),
        field<&ColorGrade::warmth>("warmth", "Colder and bluer (down to -1) or warmer and more orange (up to 1).")
            .withRange(-1.0, 1.0)
            .withStep(0.02f),
        field<&ColorGrade::tint>("tint", "Multiplies every colour (white: none)."),
        field<&ColorGrade::lookup>("lookup", "A look-up picture: a colour table made in a paint program, N*N "
                                             "pixels wide and N high (16, 32 or 64); none: no table "
                                             "(docs/screen-effects.md#look-up-pictures).")
            .ofAsset(assets::AssetType::Texture)
            .withFlags(kFieldOptional),
        field<&ColorGrade::amount>("amount", "How much of the graded picture is used: 0 none, 1 all of it.")
            .withRange(0.0, 1.0)
            .withStep(0.05f),
        field<&ColorGrade::coversScreen>("coversScreen", "Also the game's screen items (texts, panels, bars, "
                                                         "buttons). Off: the world only."),
        field<&ColorGrade::enabled>("enabled", "Whether the effect is on."),
    };
    std::vector<FieldInfo> blur{
        field<&Blur::radius>("radius", "How blurred, in game pixels (0: sharp).").withRange(0.0, 64.0).withStep(0.5f),
        field<&Blur::coversScreen>("coversScreen", "Also the game's screen items (texts, panels, bars, "
                                                   "buttons). Off: the world only."),
        field<&Blur::enabled>("enabled", "Whether the effect is on."),
    };
    std::vector<FieldInfo> distortion{
        field<&Distortion::kind>("kind", "\"wave\": the picture sways sideways in waves (under water); "
                                         "\"ripple\": rings spread from the centre (a shock wave); \"heat\": "
                                         "it shimmers; \"lens\": it bulges at the centre (negative amounts "
                                         "pinch).")
            .withChoices(distortionKinds),
        field<&Distortion::amount>("amount", "How far the picture moves, in game pixels (lens: how strongly it "
                                             "bulges, -1 to 1).")
            .withRange(-64.0, 64.0)
            .withStep(0.1f),
        field<&Distortion::size>("size", "Game pixels from one wave or ripple to the next (heat: the size of its "
                                         "bubbles; lens: its radius).")
            .withRange(1.0, 10000.0)
            .withStep(1.0f),
        field<&Distortion::speed>("speed", "Waves a second (heat: how fast it shimmers; 0: still).")
            .withRange(-100.0, 100.0)
            .withStep(0.05f),
        field<&Distortion::centre>("centre", "Ripple and lens: where, as parts of the screen across and down "
                                             "(0.5, 0.5: the middle).")
            .withRange(-1.0, 2.0)
            .withStep(0.01f),
        field<&Distortion::coversScreen>("coversScreen", "Also the game's screen items (texts, panels, bars, "
                                                         "buttons). Off: the world only."),
        field<&Distortion::enabled>("enabled", "Whether the effect is on."),
    };
    std::vector<FieldInfo> retroScreen{
        field<&RetroScreen::scanlines>("scanlines", "How dark the lines between rows are (0: none).")
            .withRange(0.0, 1.0)
            .withStep(0.05f),
        field<&RetroScreen::lineSize>("lineSize", "Game pixels from one line to the next.")
            .withRange(0.25, 64.0)
            .withStep(0.25f),
        field<&RetroScreen::curve>("curve", "How curved the glass is (0: flat).").withRange(0.0, 1.0).withStep(0.05f),
        field<&RetroScreen::vignette>("vignette", "How much darker the corners are.")
            .withRange(0.0, 1.0)
            .withStep(0.05f),
        field<&RetroScreen::fringe>("fringe", "Game pixels red and blue are pushed apart at the edges of the "
                                              "screen.")
            .withRange(0.0, 16.0)
            .withStep(0.1f),
        field<&RetroScreen::grille>("grille", "The red, green and blue stripes of an old monitor (0: none).")
            .withRange(0.0, 1.0)
            .withStep(0.05f),
        field<&RetroScreen::noise>("noise", "The picture's grain, changing every frame.")
            .withRange(0.0, 1.0)
            .withStep(0.01f),
        field<&RetroScreen::flicker>("flicker", "How much the brightness wavers (gently).")
            .withRange(0.0, 1.0)
            .withStep(0.05f),
        field<&RetroScreen::colors>("colors", "Shades of each of red, green and blue (2 to 64; 0: all of them).")
            .withRange(0.0, 64.0),
        field<&RetroScreen::coversScreen>("coversScreen", "Also the game's screen items (texts, panels, bars, "
                                                          "buttons). Off: the world only."),
        field<&RetroScreen::enabled>("enabled", "Whether the effect is on."),
    };
    std::vector<FieldInfo> screenShader{
        field<&ScreenShader::shader>("shader", "A shader run over the whole picture: sample(uv) reads the screen "
                                               "(docs/shaders.md). None: nothing happens.")
            .ofAsset(assets::AssetType::Shader)
            .withFlags(kFieldOptional),
        field<&ScreenShader::shaderParams>("shaderParams", "The shader's params, as name=value; params not "
                                                           "listed keep the shader's starting values.")
            .withCount(0, kMaxShaderParams)
            .withLength(3, 200)
            .withItemCheck(&shading::checkSetting),
        field<&ScreenShader::coversScreen>("coversScreen", "Also the game's screen items (texts, panels, bars, "
                                                           "buttons). Off: the world only."),
        field<&ScreenShader::enabled>("enabled", "Whether the effect is on."),
    };
    std::vector<FieldInfo> scripts{
        wholeField("items", FieldKind::ScriptList, "Luau behaviours, each with its property values. They run in "
                                                   "this order.")
            .withCount(0, kMaxScriptsPerEntity),
    };

    // Only requirements whose absence makes a scene invalid are listed;
    // adding one rejects files that loaded before.
    std::vector<std::string_view> characterRequires{"Transform", "KinematicBody", kAnyCollider};
    std::vector<std::string_view> spriteRequires{"Sprite"};
    std::vector<std::string_view> bodyRequires{"Transform", kAnyCollider};

    std::vector<ComponentInfo> components;

    Tables() {
        components = {
            component<Transform>("Transform", "General", "Position, rotation and scale.", transform),
            component<Sprite>("Sprite", "Rendering", "Draws an image (or part of one) at the entity's position.",
                              sprite),
            component<SpriteAnimation>("SpriteAnimation", "Rendering",
                                       "Plays frames on the entity's Sprite by changing its source rectangle.",
                                       spriteAnimation),
            component<Animator>("Animator", "Rendering",
                                "Plays animation clips on the Sprite: idle, run, jump and fall follow a "
                                "controller's movement; scripts can play any clip.",
                                animator, spriteRequires),
            component<Tilemap>("Tilemap", "Rendering", "A grid of tiles from a tileset image; can be solid ground.",
                               tilemap),
            component<BoxCollider>("BoxCollider", "Physics",
                                   "A box that things collide with. Solid ones block what moves; triggers report "
                                   "overlaps. Like all colliders it turns with its entity (docs/physics.md).",
                                   boxCollider),
            component<CircleCollider>("CircleCollider", "Physics",
                                      "A circle that things collide with: balls, coins, "
                                      "wheels.",
                                      circleCollider),
            component<CapsuleCollider>("CapsuleCollider", "Physics",
                                       "A box with round ends that things collide with: characters that slip past "
                                       "corners, logs, pills.",
                                       capsuleCollider),
            component<PolygonCollider>("PolygonCollider", "Physics",
                                       "Any outline that things collide with: hills, ramps, rocks, ships.",
                                       polygonCollider),
            component<KinematicBody>("KinematicBody", "Physics",
                                     "Moves by its velocity and stops at solid tiles and colliders (needs a "
                                     "collider and a Transform to move).",
                                     kinematicBody),
            component<PhysicsBody>("PhysicsBody", "Physics",
                                   "Falls, slides, rolls, tumbles, bounces and stacks: crates, balls, rocks, planks. "
                                   "Characters stand on it and push it; scripts give it impulses. Its shape is its "
                                   "colliders and those of its children without a body of their own.",
                                   physicsBody, bodyRequires),
            component<PlatformerController>("PlatformerController", "Gameplay",
                                            "Side-view running and jumping driven by the move_left, move_right "
                                            "and jump input actions.",
                                            platformer, characterRequires),
            component<TopDownController>("TopDownController", "Gameplay",
                                         "Top-down walking in all directions, driven by the move_left, "
                                         "move_right, move_up and move_down input actions.",
                                         topDown, characterRequires),
            component<Player>("Player", "Gameplay",
                              "Marks the player character; it respawns at its start "
                              "position after falling below the kill plane. In multiplayer "
                              "every player who joins gets a copy of it.",
                              player),
            component<Camera>("Camera", "Rendering",
                              "A view of the game (docs/cameras.md). Every enabled camera is drawn in its area of "
                              "the screen; the first enabled one is the main camera.",
                              camera),
            component<Tags>("Tags", "Gameplay", "Labels for finding and classifying entities from scripts.", tags, {},
                            kComponentInlineField),
            component<Scripts>("Scripts", "Scripting", "Luau behaviours that run on this entity.", scripts, {},
                               kComponentInlineField),
            component<AudioSource>("AudioSource", "Audio",
                                   "Plays a sound from the entity while `playing` is true: a loop in the world "
                                   "(a waterfall, a machine) or the music of a place.",
                                   audioSource),
            component<Text>("Text", "Rendering",
                            "Text drawn with a font (an outline font at any size, or a bitmap font): in the world, or "
                            "on the screen as part of the HUD.",
                            text),
            component<Avatar>("Avatar", "Rendering",
                              "Draws the entity as an avatar: in a player's character, that player's own; it "
                              "walks, jumps and turns with the entity's movement.",
                              avatar),
            component<ParticleEmitter>("ParticleEmitter", "Effects",
                                       "Sends out little particles: smoke, sparks, dust, rain, magic. Only drawn "
                                       "(each screen makes its own); scripts add bursts with entity:emit.",
                                       particles),
            component<Panel>("Panel", "UI",
                             "A box on the screen or in the world: a backdrop for the HUD, a window, "
                             "a picture.",
                             panel),
            component<Bar>("Bar", "UI",
                           "A bar that fills up: health, energy, progress. Above a character or on "
                           "the screen.",
                           bar),
            component<Button>("Button", "UI",
                              "A button on the screen. Clicking or tapping it presses an input "
                              "action, which scripts read with Input.",
                              button),
            component<Lighting>("Lighting", "Effects",
                                "Makes the scene dark: things are drawn in the ambient colour except where Lights "
                                "shine. The screen (HUD) stays lit. The first one in the scene counts.",
                                lighting),
            component<Light>("Light", "Effects",
                             "A soft light, seen where a Lighting component makes the scene dark: torches, "
                             "lamps, spotlights, the sun. Shadow casters block it (docs/lighting.md).",
                             light),
            component<ShadowCaster>("ShadowCaster", "Effects",
                                    "Stops light, so it casts a shadow behind it as seen from each Light: walls, "
                                    "crates, trees, a tilemap's solid tiles (docs/lighting.md#shadow-casters).",
                                    shadowCaster),
            component<Glow>("Glow", "Effects",
                            "A screen effect, in the Screen Effects service: bright parts of the picture glow "
                            "(docs/screen-effects.md).",
                            glow),
            component<ColorGrade>("ColorGrade", "Effects",
                                  "A screen effect, in the Screen Effects service: the picture's colours changed "
                                  "as a whole (brightness, contrast, saturation, hue, warmth, a look-up picture).",
                                  colorGrade),
            component<Blur>("Blur", "Effects", "A screen effect, in the Screen Effects service: the picture blurred.",
                            blur),
            component<Distortion>("Distortion", "Effects",
                                  "A screen effect, in the Screen Effects service: the picture bent by waves, "
                                  "ripples, heat or a lens.",
                                  distortion),
            component<RetroScreen>("RetroScreen", "Effects",
                                   "A screen effect, in the Screen Effects service: an old screen (lines between "
                                   "rows, curved glass, dark corners, colour fringes, grain, fewer colours).",
                                   retroScreen),
            component<ScreenShader>("ScreenShader", "Effects",
                                    "A screen effect, in the Screen Effects service: a shader of your own run over "
                                    "the whole picture (docs/shaders.md).",
                                    screenShader),
            component<PrefabInstance>("PrefabInstance", "General",
                                      "Marks a copy of a prefab. Studio updates it when the prefab changes; "
                                      "removing it unlinks the copy.",
                                      prefabInstance),
            component<Service>(
                "Service", "General",
                "Marks one of the scene's services: World, Atmosphere, Layers, Screen Effects, Loads First, "
                "Shared, Server "
                "Scripts, Server Vault, Player Screen, Player Setup, Audio, Teams and Chat "
                "(docs/game-structure.md). Studio keeps them; they cannot be added, moved or removed.",
                service),
            component<ModuleScript>("ModuleScript", "Scripting",
                                    "Code that scripts share: require(\"Name\") runs the module's script once and "
                                    "gives every script what it returned. Name is this entity's name.",
                                    moduleScript),
            component<Layer>("Layer", "Rendering",
                             "A drawing layer, in the Layers service: a name and settings for a layer number "
                             "(parallax, repeating, drifting, hiding, tint, sorting by height; docs/layers.md). "
                             "The entity's name is the layer's name.",
                             layer),
            component<Team>("Team", "Gameplay",
                            "A team of players, in the Teams service; the entity's name is the team's name "
                            "(docs/teams.md).",
                            team),
        };
    }
};

const Tables& tables() {
    static const Tables t;
    return t;
}

std::string joinNames(const std::vector<std::string>& names, std::string_view last) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i > 0) out += i + 1 == names.size() ? std::format(" {} ", last) : std::string(", ");
        out += names[i];
    }
    return out;
}

// The components that will do for a requirement ("A|B|C"), the first one first.
std::vector<const ComponentInfo*> alternatives(std::string_view requirement) {
    std::vector<const ComponentInfo*> out;
    while (!requirement.empty()) {
        const std::size_t bar = std::min(requirement.find('|'), requirement.size());
        if (const ComponentInfo* c = findComponentType(requirement.substr(0, bar))) out.push_back(c);
        requirement.remove_prefix(std::min(bar + 1, requirement.size()));
    }
    return out;
}

bool isMet(const Scene& scene, Entity entity, std::string_view requirement) {
    const auto will = alternatives(requirement);
    return will.empty() ||
           std::any_of(will.begin(), will.end(), [&](const ComponentInfo* c) { return c->has(scene, entity); });
}

// "Transform, KinematicBody and a collider (BoxCollider, CircleCollider, ... or PolygonCollider)".
std::string describeRequirements(std::span<const std::string_view> requirements) {
    std::vector<std::string> parts;
    for (const std::string_view requirement : requirements) {
        std::vector<std::string> names;
        for (const ComponentInfo* c : alternatives(requirement))
            names.emplace_back(c->name);
        std::string text = joinNames(names, "or");
        parts.push_back(requirement == kAnyCollider ? std::format("a collider ({})", text) : std::move(text));
    }
    return joinNames(parts, "and");
}

void checkNumber(std::vector<ComponentProblem>& out, const ComponentInfo& c, const FieldInfo& f, double value) {
    if (!f.range.contains(value)) out.push_back({std::string(c.name), std::string(f.name), f.range.describe()});
}

void checkAsset(std::vector<ComponentProblem>& out, const ComponentInfo& c, std::string_view fieldName,
                const assets::AssetId& id, assets::AssetType type, bool required, const assets::AssetRegistry* assets) {
    if (id.isNil()) {
        if (required) {
            out.push_back({std::string(c.name), std::string(fieldName),
                           std::format("a {} asset id is required", assets::assetTypeName(type))});
        }
        return;
    }
    if (assets == nullptr) return;
    const auto* entry = assets->find(id);
    if (entry == nullptr) {
        out.push_back({std::string(c.name), std::string(fieldName),
                       std::format("refers to asset {}, which is not in the project", id.toString())});
    } else if (entry->type != type) {
        out.push_back({std::string(c.name), std::string(fieldName),
                       std::format("asset '{}' is a {}, not a {}", entry->name, assets::assetTypeName(entry->type),
                                   assets::assetTypeName(type))});
    }
}

} // namespace

std::string describeChoices(const FieldInfo& f) {
    std::string out = "must be one of";
    for (std::size_t i = 0; i < f.choices.size(); ++i) out += std::format("{} \"{}\"", i == 0 ? ":" : ",", f.choices[i]);
    return out;
}

std::string_view fieldKindName(FieldKind kind) noexcept {
    switch (kind) {
        case FieldKind::Float: return "number";
        case FieldKind::Int: return "integer";
        case FieldKind::Bool: return "boolean";
        case FieldKind::String: return "text";
        case FieldKind::Vec2: return "vector";
        case FieldKind::Rect: return "rectangle";
        case FieldKind::Color: return "colour";
        case FieldKind::Asset: return "asset";
        case FieldKind::EntityRef: return "entity";
        case FieldKind::StringList: return "list of text";
        case FieldKind::RectList: return "list of rectangles";
        case FieldKind::PointList: return "list of points";
        case FieldKind::TileGrid: return "tile grid";
        case FieldKind::ScriptList: return "list of scripts";
    }
    return "?";
}

std::string pointsProblem(const FieldInfo& f, std::span<const Vec2> points) {
    if (points.size() < f.minCount) return std::format("needs at least {} points", f.minCount);
    if (points.size() > f.maxCount) return std::format("has too many points; the limit is {}", f.maxCount);
    for (const Vec2 p : points) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return "has a point that is nowhere";
        if (!f.range.contains(p.x) || !f.range.contains(p.y)) return f.range.describe();
    }
    return f.checkPoints != nullptr ? f.checkPoints(points) : std::string();
}

std::string NumberRange::describe() const {
    const bool hasMin = min != -kUnbounded;
    const bool hasMax = max != kUnbounded;
    if (hasMin && min == 0.0 && !hasMax) return minExclusive ? "must be positive" : "may not be negative";
    if (hasMin && hasMax) {
        return minExclusive ? std::format("must be greater than {} and at most {}", min, max)
                            : std::format("must be between {} and {}", min, max);
    }
    if (hasMin) return minExclusive ? std::format("must be greater than {}", min) : std::format("must be at least {}", min);
    if (hasMax) return std::format("must be at most {}", max);
    return {};
}

float NumberRange::least(float step) const {
    if (min == -kUnbounded) return std::numeric_limits<float>::lowest();
    const auto lo = static_cast<float>(min);
    return minExclusive ? lo + std::max(step * 0.01f, 0.001f) : lo;
}

float NumberRange::most() const {
    return max == kUnbounded ? std::numeric_limits<float>::max() : static_cast<float>(max);
}

int NumberRange::leastInt() const {
    if (min == -kUnbounded) return std::numeric_limits<int>::min();
    return static_cast<int>(min) + (minExclusive ? 1 : 0);
}

int NumberRange::mostInt() const { return max == kUnbounded ? std::numeric_limits<int>::max() : static_cast<int>(max); }

std::string FieldInfo::displayLabel() const {
    if (!label.empty()) return std::string(label);
    std::string out;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const char c = name[i];
        if (i == 0) {
            out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            continue;
        }
        if (std::isupper(static_cast<unsigned char>(c)) && !std::isupper(static_cast<unsigned char>(name[i - 1]))) {
            out += ' ';
        }
        out += c;
    }
    return out;
}

const FieldInfo* ComponentInfo::findField(std::string_view fieldName) const {
    for (const FieldInfo& f : fields) {
        if (f.name == fieldName) return &f;
    }
    return nullptr;
}

std::span<const ComponentInfo> componentTypes() { return tables().components; }

const ComponentInfo* findComponentType(std::string_view name) {
    for (const ComponentInfo& c : componentTypes()) {
        if (c.name == name) return &c;
    }
    return nullptr;
}

std::vector<std::string> componentTypeNames() {
    std::vector<std::string> names;
    for (const ComponentInfo& c : componentTypes()) names.emplace_back(c.name);
    return names;
}

std::vector<ComponentProblem> validateEntity(const Scene& scene, Entity entity, const assets::AssetRegistry* assets) {
    std::vector<ComponentProblem> out;
    if (!scene.isAlive(entity)) return out;
    for (const ComponentInfo& c : componentTypes()) {
        const void* data = c.getConst(scene, entity);
        if (data == nullptr) continue;

        if (!std::all_of(c.requiredComponents.begin(), c.requiredComponents.end(),
                         [&](std::string_view requirement) { return isMet(scene, entity, requirement); })) {
            out.push_back({std::string(c.name), "",
                           std::format("requires {} on the same entity", describeRequirements(c.requiredComponents))});
        }
        if (c.name == "Camera") {
            // Its area is a part of the screen: something to draw in, inside the screen.
            const Rect a = static_cast<const Camera*>(data)->area;
            if (a.w <= 0.0f || a.h <= 0.0f || a.x + a.w > 1.0001f || a.y + a.h > 1.0001f) {
                out.push_back({"Camera", "area",
                               "must fit on the screen: width and height above 0, x + width and "
                               "y + height at most 1"});
            }
        }

        for (const FieldInfo& f : c.fields) {
            if (f.isRuntime()) continue;
            switch (f.kind) {
                case FieldKind::Float: checkNumber(out, c, f, f.ref<float>(data)); break;
                case FieldKind::Int: checkNumber(out, c, f, f.ref<int>(data)); break;
                case FieldKind::Vec2: {
                    const Vec2 v = f.ref<Vec2>(data);
                    if (f.range.bounded() && (!f.range.contains(v.x) || !f.range.contains(v.y))) {
                        out.push_back({std::string(c.name), std::string(f.name), f.range.describe()});
                    }
                    break;
                }
                case FieldKind::Rect: {
                    const Rect r = f.ref<Rect>(data);
                    if (r.w < 0.0f || r.h < 0.0f) {
                        out.push_back(
                            {std::string(c.name), std::string(f.name), "width and height must not be negative"});
                    } else if (f.range.bounded() && (!f.range.contains(r.x) || !f.range.contains(r.y) ||
                                                     !f.range.contains(r.w) || !f.range.contains(r.h))) {
                        out.push_back({std::string(c.name), std::string(f.name), f.range.describe()});
                    }
                    break;
                }
                case FieldKind::Asset:
                    checkAsset(out, c, f.name, f.ref<assets::AssetId>(data), f.assetType, f.isRequired(), assets);
                    break;
                case FieldKind::EntityRef: {
                    const Guid id = f.ref<Guid>(data);
                    if (!id.isNil() && scene.findById(id).isNull()) {
                        out.push_back({std::string(c.name), std::string(f.name),
                                       std::format("no entity with id {} exists in this scene", id.toString())});
                    }
                    break;
                }
                case FieldKind::StringList: {
                    const auto& list = f.ref<std::vector<std::string>>(data);
                    if (list.size() > f.maxCount) {
                        out.push_back({std::string(c.name), std::string(f.name),
                                       std::format("too many entries; the limit is {}", f.maxCount)});
                    }
                    for (const auto& s : list) {
                        if (s.size() < f.minLength || s.size() > f.maxLength) {
                            out.push_back({std::string(c.name), std::string(f.name),
                                           std::format("entries must be {} to {} characters", f.minLength,
                                                       f.maxLength)});
                            break;
                        }
                        if (f.checkItem != nullptr) {
                            if (std::string why = f.checkItem(s); !why.empty()) {
                                out.push_back({std::string(c.name), std::string(f.name), std::move(why)});
                                break;
                            }
                        }
                    }
                    break;
                }
                case FieldKind::RectList: {
                    const auto& list = f.ref<std::vector<Rect>>(data);
                    if (list.size() < f.minCount) {
                        out.push_back({std::string(c.name), std::string(f.name), "needs at least one entry"});
                    } else if (list.size() > f.maxCount) {
                        out.push_back({std::string(c.name), std::string(f.name),
                                       std::format("too many entries; the limit is {}", f.maxCount)});
                    }
                    break;
                }
                case FieldKind::PointList: {
                    if (std::string why = pointsProblem(f, f.ref<std::vector<Vec2>>(data)); !why.empty()) {
                        out.push_back({std::string(c.name), std::string(f.name), std::move(why)});
                    }
                    break;
                }
                case FieldKind::TileGrid: {
                    const auto& map = *static_cast<const Tilemap*>(data);
                    if (map.width < 1 || map.height < 1) {
                        out.push_back({std::string(c.name), std::string(f.name), "needs at least one row and column"});
                    } else if (map.width > kMaxTilemapDimension || map.height > kMaxTilemapDimension) {
                        out.push_back({std::string(c.name), std::string(f.name),
                                       std::format("may be at most {} tiles wide and high", kMaxTilemapDimension)});
                    } else if (map.tiles.size() !=
                               static_cast<std::size_t>(map.width) * static_cast<std::size_t>(map.height)) {
                        out.push_back({std::string(c.name), std::string(f.name), "has the wrong number of tiles"});
                    }
                    break;
                }
                case FieldKind::ScriptList: {
                    const auto& list = static_cast<const Scripts*>(data)->items;
                    if (list.size() > f.maxCount) {
                        out.push_back({std::string(c.name), std::string(f.name),
                                       std::format("too many scripts; the limit is {}", f.maxCount)});
                    }
                    for (const AttachedScript& s : list) {
                        const auto* entry = assets != nullptr ? assets->find(s.script) : nullptr;
                        const auto type = entry != nullptr && entry->type == assets::AssetType::Graph
                                              ? assets::AssetType::Graph
                                              : assets::AssetType::Script;
                        checkAsset(out, c, f.name, s.script, type, true, assets);
                        if (s.properties.size() > kMaxScriptProperties) {
                            out.push_back({std::string(c.name), std::string(f.name),
                                           std::format("too many properties; the limit is {}", kMaxScriptProperties)});
                        }
                    }
                    break;
                }
                case FieldKind::String: {
                    const auto& text = f.ref<std::string>(data);
                    if (!f.allows(text)) {
                        out.push_back({std::string(c.name), std::string(f.name), describeChoices(f)});
                    } else if (text.size() > f.maxLength) {
                        out.push_back({std::string(c.name), std::string(f.name),
                                       std::format("is longer than {} characters", f.maxLength)});
                    }
                    break;
                }
                case FieldKind::Bool:
                case FieldKind::Color: break;
            }
        }
    }
    return out;
}

std::vector<const ComponentInfo*> missingRequirements(const Scene& scene, Entity entity, const ComponentInfo& component) {
    std::vector<const ComponentInfo*> needed;
    std::vector<const ComponentInfo*> pending{&component};
    while (!pending.empty()) {
        const ComponentInfo* c = pending.back();
        pending.pop_back();
        for (const std::string_view req : c->requiredComponents) {
            if (isMet(scene, entity, req)) continue;
            const ComponentInfo* r = alternatives(req).front();
            if (std::find(needed.begin(), needed.end(), r) != needed.end()) continue;
            needed.push_back(r);
            pending.push_back(r);
        }
    }
    // Table order, for predictable results.
    std::vector<const ComponentInfo*> ordered;
    for (const ComponentInfo& c : componentTypes()) {
        if (std::find(needed.begin(), needed.end(), &c) != needed.end()) ordered.push_back(&c);
    }
    return ordered;
}

std::vector<const ComponentInfo*> dependents(const Scene& scene, Entity entity, const ComponentInfo& component) {
    std::vector<const ComponentInfo*> out;
    for (const ComponentInfo& c : componentTypes()) {
        if (!c.has(scene, entity)) continue;
        // It needs this one if nothing else on the entity will do.
        const auto needs = [&](std::string_view requirement) {
            const auto will = alternatives(requirement);
            return std::find(will.begin(), will.end(), &component) != will.end() &&
                   std::none_of(will.begin(), will.end(), [&](const ComponentInfo* other) {
                       return other != &component && other->has(scene, entity);
                   });
        };
        if (std::any_of(c.requiredComponents.begin(), c.requiredComponents.end(), needs)) out.push_back(&c);
    }
    return out;
}

void remapEntityReferences(Scene& scene, std::span<const Entity> entities,
                           const std::vector<std::pair<Guid, Guid>>& remap) {
    if (remap.empty()) return;
    std::unordered_map<Guid, Guid> map;
    map.reserve(remap.size());
    for (const auto& [from, to] : remap) map.emplace(from, to); // the first mapping of an id wins
    for (const Entity e : entities) {
        forEachComponent(scene, e, [&](const ComponentInfo& c, void* data) {
            for (const FieldInfo& f : c.fields) {
                if (f.kind != FieldKind::EntityRef) continue;
                Guid& id = f.ref<Guid>(data);
                if (const auto it = map.find(id); it != map.end()) id = it->second;
            }
        });
    }
}

std::size_t clearEntityReferences(Scene& scene, Guid id) {
    std::size_t cleared = 0;
    for (const Entity e : scene.entities()) {
        forEachComponent(scene, e, [&](const ComponentInfo& c, void* data) {
            for (const FieldInfo& f : c.fields) {
                if (f.kind != FieldKind::EntityRef) continue;
                Guid& ref = f.ref<Guid>(data);
                if (ref == id) {
                    ref = Guid{};
                    ++cleared;
                }
            }
        });
    }
    return cleared;
}

std::vector<assets::AssetId> assetReferences(const Scene& scene, Entity entity) {
    std::vector<assets::AssetId> out;
    const auto add = [&out](const assets::AssetId& id) {
        if (!id.isNil() && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    };
    forEachComponent(scene, entity, [&](const ComponentInfo& c, const void* data) {
        for (const FieldInfo& f : c.fields) {
            if (f.kind == FieldKind::Asset) add(f.ref<assets::AssetId>(data));
            if (f.kind == FieldKind::ScriptList) {
                for (const AttachedScript& s : static_cast<const Scripts*>(data)->items) add(s.script);
            }
        }
    });
    return out;
}

std::string formatFieldValue(const FieldInfo& f, const void* data) {
    const auto num = [](double v) { return std::format("{}", v); };
    switch (f.kind) {
        case FieldKind::Float: return num(f.ref<float>(data));
        case FieldKind::Int: return std::to_string(f.ref<int>(data));
        case FieldKind::Bool: return f.ref<bool>(data) ? "true" : "false";
        case FieldKind::String: return "\"" + f.ref<std::string>(data) + "\"";
        case FieldKind::Vec2: {
            const Vec2 v = f.ref<Vec2>(data);
            return std::format("[{}, {}]", num(v.x), num(v.y));
        }
        case FieldKind::Rect: {
            const Rect r = f.ref<Rect>(data);
            return std::format("[{}, {}, {}, {}]", num(r.x), num(r.y), num(r.w), num(r.h));
        }
        case FieldKind::Color: return f.ref<Color>(data).toHex();
        case FieldKind::Asset: {
            const auto& id = f.ref<assets::AssetId>(data);
            return id.isNil() ? std::string("none") : id.toString();
        }
        case FieldKind::EntityRef: {
            const Guid& id = f.ref<Guid>(data);
            return id.isNil() ? std::string("none") : id.toString();
        }
        case FieldKind::StringList: return std::format("{} entries", f.ref<std::vector<std::string>>(data).size());
        case FieldKind::RectList: return std::format("{} entries", f.ref<std::vector<Rect>>(data).size());
        case FieldKind::PointList: {
            const auto& points = f.ref<std::vector<Vec2>>(data);
            if (points.size() > 4) return std::format("{} points", points.size());
            std::string out;
            for (const Vec2 p : points)
                out += std::format("{}[{}, {}]", out.empty() ? "" : ", ", num(p.x), num(p.y));
            return "[" + out + "]";
        }
        case FieldKind::TileGrid: {
            const auto& map = *static_cast<const Tilemap*>(data);
            return std::format("{} x {} tiles", map.width, map.height);
        }
        case FieldKind::ScriptList: return std::format("{} scripts", static_cast<const Scripts*>(data)->items.size());
    }
    return {};
}

std::string generateComponentReferenceMarkdown() {
    std::string out =
        "# Component reference\n\n"
        "Generated from the component descriptors in `engine/scene/src/ComponentInfo.cpp` with\n"
        "`px-headless --print-component-reference`; do not edit by hand. The scene file\n"
        "format, Studio's inspector and this page all come from the same table.\n\n"
        "In scene files each component is an object of fields under the entity's\n"
        "`components` (see [project-format.md](project-format.md)); fields that are left\n"
        "out take their default. Runtime fields are simulation state: they are not\n"
        "saved, and Studio shows them read-only while the game is playing.\n";
    Scene scratch;
    const Entity e = scratch.createEntity("defaults");
    for (const ComponentInfo& c : componentTypes()) {
        c.add(scratch, e);
        const void* data = c.getConst(scratch, e);
        out += std::format("\n## {}\n\n*{}.* {}\n", c.name, c.category, c.description);
        if (!c.requiredComponents.empty()) {
            out += std::format("\nRequires {} on the same entity.\n", describeRequirements(c.requiredComponents));
        }
        if ((c.flags & kComponentInlineField) != 0) {
            const FieldInfo& f = c.fields.front();
            out += std::format("\nWritten as a {} directly: `\"{}\": [...]`. {}\n", fieldKindName(f.kind), c.name,
                               f.description);
            continue;
        }
        bool header = false;
        for (const FieldInfo& f : c.fields) {
            if (f.isRuntime()) continue;
            if (!header) {
                out += "\n| Field | Type | Default | Allowed values | Description |\n|---|---|---|---|---|\n";
                header = true;
            }
            std::string allowed = f.range.bounded() ? f.range.describe() : std::string();
            if (f.kind == FieldKind::Asset) allowed = std::format("a {} asset", assets::assetTypeName(f.assetType));
            if (!f.choices.empty()) {
                allowed.clear();
                for (const std::string_view choice : f.choices) {
                    allowed += std::format("{}`{}`", allowed.empty() ? "" : ", ", choice);
                }
            }
            if (f.maxCount != std::numeric_limits<std::size_t>::max() && f.kind != FieldKind::ScriptList) {
                allowed = std::format("{} to {} {}", f.minCount, f.maxCount,
                                      f.kind == FieldKind::PointList ? "points" : "entries");
            }
            const std::string def = f.isRequired() ? std::string("required") : formatFieldValue(f, data);
            out += std::format("| `{}` | {} | {} | {} | {} |\n", f.name, fieldKindName(f.kind), def, allowed,
                               f.description);
        }
        if (!header) out += "\nNo saved fields: `{}`.\n";
        std::string runtime;
        for (const FieldInfo& f : c.fields) {
            if (!f.isRuntime()) continue;
            runtime += std::format("{}`{}` ({})", runtime.empty() ? "" : ", ", f.name, f.description);
        }
        if (!runtime.empty()) out += std::format("\nRuntime: {}\n", runtime);
    }
    return out;
}

} // namespace px::scene

#include "px/editor/SceneDocument.hpp"

#include "px/editor/EditorProject.hpp"
#include "px/project/Prefab.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/scene/Services.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <unordered_set>

namespace px::editor {

using namespace px::scene;

namespace {

constexpr std::size_t kMaxUndoSteps = 500;

std::string defaultName(EntityPreset preset) {
    switch (preset) {
        case EntityPreset::Empty: return "Entity";
        case EntityPreset::Group: return "Group";
        case EntityPreset::Sprite: return "Sprite";
        case EntityPreset::Tilemap: return "Tilemap";
        case EntityPreset::SolidBlock: return "Block";
        case EntityPreset::Trigger: return "Trigger";
        case EntityPreset::Player: return "Player";
        case EntityPreset::TopDownPlayer: return "Player";
        case EntityPreset::Camera: return "Camera";
        case EntityPreset::Text: return "Text";
        case EntityPreset::SoundSource: return "Sound";
        case EntityPreset::Panel: return "Panel";
        case EntityPreset::Bar: return "Bar";
        case EntityPreset::Button: return "Button";
        case EntityPreset::Team: return "Team";
        case EntityPreset::Layer: return "Layer";
        case EntityPreset::Glow: return "Glow";
        case EntityPreset::ColorGrade: return "Colour Grade";
        case EntityPreset::Blur: return "Blur";
        case EntityPreset::Distortion: return "Distortion";
        case EntityPreset::RetroScreen: return "Old Screen";
        case EntityPreset::ScreenShader: return "Screen Shader";
    }
    return "Entity";
}

// Names and colours for new teams, in order.
struct TeamPreset {
    std::string_view name;
    Color color;
};
constexpr TeamPreset kTeamPresets[] = {
    {"Red", {230, 70, 70, 255}},     {"Blue", {70, 130, 235, 255}},  {"Green", {80, 200, 100, 255}},
    {"Yellow", {240, 200, 60, 255}}, {"Orange", {245, 145, 50, 255}}, {"Purple", {170, 100, 230, 255}},
};

// Cameras that follow nothing yet follow `player`.
void followNewPlayer(Scene& scene, Entity player) {
    const Guid id = scene.get<EntityInfo>(player).id;
    for (const Entity other : scene.entities()) {
        if (auto* cam = scene.tryGet<Camera>(other); cam != nullptr && cam->follow.isNil()) cam->follow = id;
    }
}

// Selected entities whose ancestors are not selected (moving or deleting
// a parent already covers its children). Services are never among them: they
// cannot be deleted, copied, duplicated or grouped.
std::vector<Entity> topLevel(const Scene& scene, const std::vector<Entity>& selection) {
    std::vector<Entity> chosen;
    for (const Entity e : selection) {
        if (!scene::isService(scene, e)) chosen.push_back(e);
    }
    std::vector<Entity> out;
    for (const Entity e : chosen) {
        const bool nested = std::any_of(chosen.begin(), chosen.end(),
                                        [&](Entity other) { return other != e && scene.isAncestor(other, e); });
        if (!nested) out.push_back(e);
    }
    return out;
}

// The World service's entities are at the top level: as a parent, it means none.
Entity worldAsTop(const Scene& scene, Entity parent) {
    return !parent.isNull() && scene::serviceKindOf(scene, parent) == scene::ServiceKind::World ? kNullEntity : parent;
}

// The service an entity would be in under `parent`.
scene::ServiceKind serviceUnder(const Scene& scene, Entity parent) {
    return parent.isNull() ? scene::ServiceKind::World : scene::serviceOf(scene, parent);
}

// Why a service would not take a thing with these components ("" when it would): a level with such a thing would not
// load again.
std::string refusedWith(scene::ServiceKind where, const std::string& name,
                        std::span<const ComponentInfo* const> components) {
    Scene trial;
    const Entity e = trial.createEntity(name);
    for (const ComponentInfo* c : components)
        c->add(trial, e);
    std::string why;
    return scene::canHold(trial, where, e, &why) ? std::string() : why;
}

std::string capitalized(std::string text) {
    if (!text.empty()) text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    return text;
}

} // namespace

std::string_view presetName(EntityPreset preset) {
    switch (preset) {
        case EntityPreset::Empty: return "Empty Entity";
        case EntityPreset::Group: return "Group";
        case EntityPreset::Sprite: return "Sprite";
        case EntityPreset::Tilemap: return "Tilemap";
        case EntityPreset::SolidBlock: return "Solid Block";
        case EntityPreset::Trigger: return "Trigger Area";
        case EntityPreset::Player: return "Player";
        case EntityPreset::TopDownPlayer: return "Top-down Player";
        case EntityPreset::Camera: return "Camera";
        case EntityPreset::Text: return "Text";
        case EntityPreset::SoundSource: return "Sound Source";
        case EntityPreset::Panel: return "Panel";
        case EntityPreset::Bar: return "Bar";
        case EntityPreset::Button: return "Button";
        case EntityPreset::Team: return "Team";
        case EntityPreset::Layer: return "Layer";
        case EntityPreset::Glow: return "Glow";
        case EntityPreset::ColorGrade: return "Colour Grade";
        case EntityPreset::Blur: return "Blur";
        case EntityPreset::Distortion: return "Distortion";
        case EntityPreset::RetroScreen: return "Old Screen";
        case EntityPreset::ScreenShader: return "Screen Shader";
    }
    return "Entity";
}

bool isEffectPreset(EntityPreset preset) {
    switch (preset) {
    case EntityPreset::Glow:
    case EntityPreset::ColorGrade:
    case EntityPreset::Blur:
    case EntityPreset::Distortion:
    case EntityPreset::RetroScreen:
    case EntityPreset::ScreenShader: return true;
    default: return false;
    }
}

void SceneDocument::followIfCameraIdle(Entity player) {
    if (m_scene.tryGet<Player>(player) != nullptr) followNewPlayer(m_scene, player);
}

std::size_t estimateSceneBytes(const Scene& scene) {
    std::size_t bytes = 1024 + scene.entityCount() * 384;
    for (const Entity e : scene.entities()) {
        if (const auto* map = scene.tryGet<Tilemap>(e)) bytes += map->tiles.size() * sizeof(int);
        if (const auto* anim = scene.tryGet<SpriteAnimation>(e)) bytes += anim->frames.size() * sizeof(Rect);
        if (const auto* scripts = scene.tryGet<Scripts>(e)) {
            for (const auto& s : scripts->items) bytes += 64 + s.properties.size() * 96;
        }
        if (const auto* tags = scene.tryGet<Tags>(e)) bytes += tags->values.size() * 48;
    }
    return bytes;
}

SceneDocument::SceneDocument(assets::AssetId sceneId, Scene scene) : m_sceneId(sceneId), m_scene(std::move(scene)) {}

// --- Transactions ------------------------------------------------------------------------------

SceneDocument::Snapshot SceneDocument::capture(std::string label) const {
    Snapshot s;
    s.scene = m_scene;
    s.selection = m_selection;
    s.primary = m_primary;
    s.version = m_version;
    s.label = std::move(label);
    s.bytes = estimateSceneBytes(m_scene);
    return s;
}

void SceneDocument::restore(Snapshot& snapshot) {
    m_scene = std::move(snapshot.scene);
    m_selection = std::move(snapshot.selection);
    m_primary = snapshot.primary;
    m_version = snapshot.version;
}

void SceneDocument::beginEdit(std::string_view label) {
    if (m_editDepth++ > 0) return;
    m_pending = std::make_unique<Snapshot>(capture(std::string(label)));
    m_changesAtBegin = m_changes;
}

void SceneDocument::endEdit() {
    if (m_editDepth == 0) return;
    if (--m_editDepth > 0) return;
    if (m_pending && m_changes != m_changesAtBegin) {
        for (const Snapshot& s : m_redo) m_undoBytes -= s.bytes;
        m_redo.clear();
        m_undoBytes += m_pending->bytes;
        m_undo.push_back(std::move(*m_pending));
        m_version = m_nextVersion++;
        trimUndo();
    }
    m_pending.reset();
}

void SceneDocument::cancelEdit() {
    if (m_editDepth == 0) return;
    m_editDepth = 0;
    if (m_pending) restore(*m_pending);
    m_pending.reset();
}

void SceneDocument::trimUndo() {
    while (!m_undo.empty() && (m_undoBytes > m_undoLimit || m_undo.size() > kMaxUndoSteps)) {
        m_undoBytes -= m_undo.front().bytes;
        m_undo.erase(m_undo.begin());
    }
}

std::string SceneDocument::undoLabel() const { return m_undo.empty() ? std::string() : m_undo.back().label; }
std::string SceneDocument::redoLabel() const { return m_redo.empty() ? std::string() : m_redo.back().label; }

void SceneDocument::undo() {
    if (m_undo.empty() || inEdit()) return;
    Snapshot previous = std::move(m_undo.back());
    m_undo.pop_back();
    Snapshot current = capture(previous.label);
    m_undoBytes -= previous.bytes;
    m_undoBytes += current.bytes;
    restore(previous);
    m_redo.push_back(std::move(current));
}

void SceneDocument::redo() {
    if (m_redo.empty() || inEdit()) return;
    Snapshot next = std::move(m_redo.back());
    m_redo.pop_back();
    Snapshot current = capture(next.label);
    m_undoBytes -= next.bytes;
    m_undoBytes += current.bytes;
    restore(next);
    m_undo.push_back(std::move(current));
}

// --- Saving ---------------------------------------------------------------------------------------

Status SceneDocument::save(EditorProject& project) {
    if (auto saved = project.saveScene(m_sceneId, m_scene); !saved) return saved;
    m_savedVersion = m_version;
    return {};
}

std::vector<std::pair<Entity, ComponentProblem>> SceneDocument::problems(const assets::AssetRegistry* assets) const {
    std::vector<std::pair<Entity, ComponentProblem>> out;
    for (const Entity e : m_scene.entities()) {
        for (auto& p : validateEntity(m_scene, e, assets)) out.emplace_back(e, std::move(p));
    }
    // The game tree's rules (scene::placeProblems), when the scene has services.
    if (!scene::findService(m_scene, scene::ServiceKind::World).isNull()) {
        for (auto& p : scene::placeProblems(m_scene)) out.emplace_back(p.entity, ComponentProblem{"", "", p.message});
    }
    return out;
}

// --- Selection --------------------------------------------------------------------------------------

std::vector<Entity> SceneDocument::selection() const {
    std::vector<Entity> out;
    for (const Guid& id : m_selection) {
        const Entity e = m_scene.findById(id);
        if (!e.isNull()) out.push_back(e);
    }
    std::sort(out.begin(), out.end(),
              [&](Entity a, Entity b) { return m_scene.orderIndex(a) < m_scene.orderIndex(b); });
    return out;
}

Entity SceneDocument::primarySelection() const {
    const Entity e = m_scene.findById(m_primary);
    if (!e.isNull() && isSelected(e)) return e;
    const auto all = selection();
    return all.empty() ? kNullEntity : all.back();
}

bool SceneDocument::isSelected(Entity entity) const {
    const auto* info = m_scene.tryGet<EntityInfo>(entity);
    return info != nullptr && std::find(m_selection.begin(), m_selection.end(), info->id) != m_selection.end();
}

void SceneDocument::select(Entity entity, SelectMode mode) {
    const auto* info = m_scene.tryGet<EntityInfo>(entity);
    if (info == nullptr) {
        if (mode == SelectMode::Replace) clearSelection();
        return;
    }
    const Guid id = info->id;
    const auto it = std::find(m_selection.begin(), m_selection.end(), id);
    switch (mode) {
        case SelectMode::Replace:
            m_selection = {id};
            m_primary = id;
            break;
        case SelectMode::Add:
            if (it == m_selection.end()) m_selection.push_back(id);
            m_primary = id;
            break;
        case SelectMode::Toggle:
            if (it == m_selection.end()) {
                m_selection.push_back(id);
                m_primary = id;
            } else {
                m_selection.erase(it);
                m_primary = m_selection.empty() ? Guid{} : m_selection.back();
            }
            break;
    }
}

void SceneDocument::setSelection(const std::vector<Entity>& entities) {
    m_selection.clear();
    for (const Entity e : entities) {
        if (const auto* info = m_scene.tryGet<EntityInfo>(e)) m_selection.push_back(info->id);
    }
    m_primary = m_selection.empty() ? Guid{} : m_selection.back();
}

void SceneDocument::clearSelection() {
    m_selection.clear();
    m_primary = Guid{};
}

// --- Operations -----------------------------------------------------------------------------------------

std::string SceneDocument::uniqueName(std::string_view wanted) const {
    const auto used = [&](const std::string& name) { return !m_scene.findByName(name).isNull(); };
    std::string base(wanted.empty() ? std::string_view("Entity") : wanted);
    if (!used(base)) return base;
    long long number = 2;
    const std::size_t space = base.find_last_of(' ');
    if (space != std::string::npos && space + 1 < base.size() &&
        std::all_of(base.begin() + static_cast<std::ptrdiff_t>(space) + 1, base.end(),
                    [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }) &&
        base.size() - space - 1 < 10) {
        number = std::stoll(base.substr(space + 1)) + 1;
        base = base.substr(0, space);
    }
    for (;; ++number) {
        std::string candidate = std::format("{} {}", base, number);
        if (!used(candidate)) return candidate;
    }
}

Entity SceneDocument::createEntity(EntityPreset preset, std::string name, Entity parent, Vec2 position,
                                   assets::AssetId texture) {
    AutoEdit edit(*this, std::format("Create {}", presetName(preset)));
    Color teamColor = kTeamPresets[0].color;
    if (preset == EntityPreset::Team) {
        // Teams live in Teams; a new one takes the first colour no team has.
        parent = scene::findService(m_scene, scene::ServiceKind::Teams);
        if (parent.isNull()) return kNullEntity;
        if (name.empty()) {
            name = "Team";
            for (const TeamPreset& t : kTeamPresets) {
                if (m_scene.findByName(std::string(t.name)).isNull()) {
                    name = std::string(t.name);
                    teamColor = t.color;
                    break;
                }
            }
        }
    }
    int layerNumber = 0;
    if (preset == EntityPreset::Layer) {
        // Layers live in Layers; a new one takes the first number above the named ones (0 for the first).
        parent = scene::findService(m_scene, scene::ServiceKind::Layers);
        if (parent.isNull()) return kNullEntity;
        bool any = false;
        for (const Entity child : m_scene.children(parent)) {
            if (const auto* l = m_scene.tryGet<Layer>(child)) {
                layerNumber = any ? std::max(layerNumber, l->number + 10) : l->number + 10;
                any = true;
            }
        }
    }
    if (isEffectPreset(preset)) {
        // Effects live in Screen Effects (in its order: a new one is worked out last).
        parent = scene::findService(m_scene, scene::ServiceKind::ScreenEffects);
        if (parent.isNull()) return kNullEntity;
    }
    parent = worldAsTop(m_scene, parent);
    const Entity e = m_scene.createEntity(uniqueName(name.empty() ? defaultName(preset) : name), parent);
    if (e.isNull()) return e;
    // Screen items in Player Screen or Loads First go near the top-left corner of the screen.
    const scene::ServiceKind where = serviceUnder(m_scene, parent);
    const bool onScreen = where == scene::ServiceKind::PlayerScreen || where == scene::ServiceKind::LoadsFirst;
    if (preset != EntityPreset::Group && preset != EntityPreset::Team && preset != EntityPreset::Layer &&
        !isEffectPreset(preset)) {
        Transform t;
        t.position = onScreen ? Vec2{8.0f, 8.0f} : position;
        m_scene.set(e, t);
        // `position` is in world space.
        if (!parent.isNull() && !onScreen) m_scene.setWorldPosition(e, position);
    }
    switch (preset) {
        case EntityPreset::Empty:
        case EntityPreset::Group: break;
        case EntityPreset::Sprite: {
            Sprite sprite;
            sprite.texture = texture;
            m_scene.set(e, sprite);
            break;
        }
        case EntityPreset::Tilemap: {
            Tilemap map;
            map.tileset = texture;
            map.width = 20;
            map.height = 10;
            map.tiles.assign(static_cast<std::size_t>(map.width * map.height), -1);
            m_scene.set(e, std::move(map));
            break;
        }
        case EntityPreset::SolidBlock: {
            if (!texture.isNil()) {
                Sprite sprite;
                sprite.texture = texture;
                m_scene.set(e, sprite);
            }
            m_scene.set(e, BoxCollider{});
            break;
        }
        case EntityPreset::Trigger: {
            BoxCollider c;
            c.size = {32, 32};
            c.isTrigger = true;
            m_scene.set(e, c);
            break;
        }
        case EntityPreset::Player:
        case EntityPreset::TopDownPlayer: {
            if (!texture.isNil()) {
                Sprite sprite;
                sprite.texture = texture;
                sprite.layer = 10;
                m_scene.set(e, sprite);
            }
            BoxCollider c;
            if (preset == EntityPreset::Player) {
                c.size = {10, 14};
                c.offset = {0, 1};
            } else {
                c.size = {10, 8}; // the feet: the head may overlap walls above, as seen from above
                c.offset = {0, 4};
            }
            c.upright = true; // a picture that a script tilts does not get stuck on the ground
            m_scene.set(e, c);
            m_scene.set(e, KinematicBody{});
            if (preset == EntityPreset::Player) {
                m_scene.set(e, PlatformerController{});
            } else {
                m_scene.set(e, TopDownController{});
            }
            m_scene.set(e, Player{});
            followNewPlayer(m_scene, e);
            break;
        }
        case EntityPreset::Camera: {
            Camera cam;
            for (const Entity other : m_scene.entities()) {
                if (m_scene.tryGet<Player>(other) != nullptr) {
                    cam.follow = m_scene.get<EntityInfo>(other).id;
                    break;
                }
            }
            m_scene.set(e, cam);
            break;
        }
        case EntityPreset::Text: {
            Text text;
            text.text = "Text";
            text.font = texture;
            text.screen = onScreen;
            m_scene.set(e, text);
            break;
        }
        case EntityPreset::SoundSource: {
            AudioSource source;
            source.sound = texture;
            m_scene.set(e, source);
            break;
        }
        case EntityPreset::Panel: m_scene.set(e, Panel{}); break;
        case EntityPreset::Bar: {
            Bar bar;
            bar.screen = onScreen;
            if (onScreen) {
                bar.anchor = "top-left";
                bar.size = {80.0f, 8.0f};
            }
            m_scene.set(e, bar);
            break;
        }
        case EntityPreset::Button: m_scene.set(e, Button{}); break;
        case EntityPreset::Team: {
            Team team;
            team.color = teamColor;
            m_scene.set(e, team);
            break;
        }
        case EntityPreset::Layer: {
            Layer layer;
            layer.number = layerNumber;
            m_scene.set(e, layer);
            break;
        }
        case EntityPreset::Glow: m_scene.set(e, Glow{}); break;
        case EntityPreset::ColorGrade: m_scene.set(e, ColorGrade{}); break;
        case EntityPreset::Blur: m_scene.set(e, Blur{}); break;
        case EntityPreset::Distortion: m_scene.set(e, Distortion{}); break;
        case EntityPreset::RetroScreen: m_scene.set(e, RetroScreen{}); break;
        case EntityPreset::ScreenShader: {
            ScreenShader shader;
            shader.shader = texture;
            m_scene.set(e, shader);
            break;
        }
    }
    // A service that cannot hold it (a sprite asked for in Server Scripts): it goes into the World.
    if (!parent.isNull() && !scene::canHold(m_scene, serviceUnder(m_scene, parent), e)) {
        (void)m_scene.setParent(e, kNullEntity, kNullEntity, true);
    }
    markChanged();
    select(e);
    return e;
}

Entity SceneDocument::createScriptItem(assets::AssetId script, std::string name, Entity parent, bool module) {
    parent = worldAsTop(m_scene, parent);
    const auto where = serviceUnder(m_scene, parent);
    if (where == scene::ServiceKind::Atmosphere || where == scene::ServiceKind::Audio ||
        where == scene::ServiceKind::Teams || where == scene::ServiceKind::Layers ||
        where == scene::ServiceKind::ScreenEffects || where == scene::ServiceKind::Chat) {
        return kNullEntity;
    }
    AutoEdit edit(*this, module ? "Create Module Script" : "Create Script");
    const Entity e = m_scene.createEntity(uniqueName(name.empty() ? std::string(module ? "Module" : "Script") : name),
                                          parent);
    if (module) {
        m_scene.set(e, ModuleScript{script});
    } else {
        m_scene.set(e, Scripts{{AttachedScript{script, {}}}});
    }
    markChanged();
    select(e);
    return e;
}

void SceneDocument::rename(Entity entity, std::string name) {
    if (scene::isService(m_scene, entity)) return; // services keep their names
    auto* info = m_scene.tryGet<EntityInfo>(entity);
    if (info == nullptr || info->name == name) return;
    AutoEdit edit(*this, "Rename");
    info->name = std::move(name);
    markChanged();
}

bool SceneDocument::moveInDrawOrder(Entity entity, OrderMove move) {
    if (!m_scene.isAlive(entity) || scene::isService(m_scene, entity)) return false;
    const Entity parent = m_scene.parent(entity);
    const std::vector<Entity> siblings = m_scene.children(parent);
    const auto at = std::find(siblings.begin(), siblings.end(), entity);
    if (at == siblings.end()) return false;
    const auto index = static_cast<std::size_t>(at - siblings.begin());
    // At the top level the services come after the World's entities: entities stay before them.
    std::size_t end = siblings.size();
    if (parent.isNull()) {
        end = static_cast<std::size_t>(
            std::find_if(siblings.begin(), siblings.end(), [&](Entity e) { return scene::isService(m_scene, e); }) -
            siblings.begin());
    }
    Entity before = kNullEntity; // the sibling it goes in front of
    switch (move) {
    case OrderMove::Forward:
        if (index + 1 >= end) return false;
        before = index + 2 < siblings.size() ? siblings[index + 2] : kNullEntity;
        break;
    case OrderMove::Backward:
        if (index == 0) return false;
        before = siblings[index - 1];
        break;
    case OrderMove::ToFront:
        if (index + 1 >= end) return false;
        before = end < siblings.size() ? siblings[end] : kNullEntity;
        break;
    case OrderMove::ToBack:
        if (index == 0) return false;
        before = siblings.front();
        break;
    }
    AutoEdit edit(*this, move == OrderMove::Forward    ? "Bring Forward"
                         : move == OrderMove::Backward ? "Send Backward"
                         : move == OrderMove::ToFront  ? "Bring to Front"
                                                       : "Send to Back");
    if (!m_scene.setParent(entity, parent, before, true).ok()) return false;
    markChanged();
    return true;
}

int SceneDocument::setSelectionLayer(int number) {
    int changed = 0;
    AutoEdit edit(*this, "Move to Layer");
    for (const Entity e : selection()) {
        bool any = false;
        const auto put = [&](int& layer) {
            if (layer != number) {
                layer = number;
                any = true;
            }
        };
        if (auto* s = m_scene.tryGet<Sprite>(e)) put(s->layer);
        if (auto* a = m_scene.tryGet<Avatar>(e)) put(a->layer);
        if (auto* m = m_scene.tryGet<Tilemap>(e)) put(m->layer);
        if (auto* p = m_scene.tryGet<ParticleEmitter>(e)) put(p->layer);
        if (auto* x = m_scene.tryGet<Text>(e)) put(x->layer);
        if (auto* p = m_scene.tryGet<Panel>(e)) put(p->layer);
        if (auto* b = m_scene.tryGet<Bar>(e)) put(b->layer);
        if (auto* b = m_scene.tryGet<Button>(e)) put(b->layer);
        if (any) ++changed;
    }
    if (changed > 0) markChanged();
    return changed;
}

Entity SceneDocument::nameLayer(int number, std::string name) {
    const Entity service = scene::findService(m_scene, scene::ServiceKind::Layers);
    if (service.isNull()) return kNullEntity;
    for (const Entity child : m_scene.children(service)) {
        if (const auto* l = m_scene.tryGet<Layer>(child); l != nullptr && l->number == number) {
            select(child);
            return child;
        }
    }
    AutoEdit edit(*this, "Name Layer");
    const Entity e = createEntity(EntityPreset::Layer, std::move(name));
    if (e.isNull()) return e;
    m_scene.get<Layer>(e).number = number;
    markChanged();
    select(e);
    return e;
}

void SceneDocument::deleteSelection() {
    const auto roots = topLevel(m_scene, selection());
    if (roots.empty()) return;
    AutoEdit edit(*this, roots.size() == 1 ? "Delete Entity" : "Delete Entities");
    std::vector<Guid> removed;
    for (const Entity root : roots) {
        for (const Entity e : m_scene.subtree(root)) removed.push_back(m_scene.get<EntityInfo>(e).id);
        m_scene.destroyEntity(root);
    }
    for (const Guid& id : removed) (void)clearEntityReferences(m_scene, id);
    clearSelection();
    markChanged();
}

std::vector<Entity> SceneDocument::duplicateSelection() {
    const auto roots = topLevel(m_scene, selection());
    std::vector<Entity> copies;
    if (roots.empty()) return copies;
    AutoEdit edit(*this, roots.size() == 1 ? "Duplicate Entity" : "Duplicate Entities");
    std::vector<std::pair<Guid, Guid>> remap;
    std::vector<Entity> copiedEntities;
    for (const Entity root : roots) {
        const Entity parent = m_scene.parent(root);
        // Insert right after the original's subtree.
        const std::size_t after = m_scene.orderIndex(root) + m_scene.subtree(root).size();
        Entity before = kNullEntity;
        if (after < m_scene.entityCount() && m_scene.parent(m_scene.entities()[after]) == parent) {
            before = m_scene.entities()[after];
        }
        // Prefab instances are re-keyed so the copy is an instance too.
        const Entity copy = project::copyEntities(m_scene, m_scene, root, parent, before);
        if (copy.isNull()) continue;
        m_scene.get<EntityInfo>(copy).name = uniqueName(m_scene.get<EntityInfo>(root).name);
        const auto originals = m_scene.subtree(root);
        const auto copied = m_scene.subtree(copy);
        for (std::size_t i = 0; i < originals.size() && i < copied.size(); ++i) {
            remap.emplace_back(m_scene.get<EntityInfo>(originals[i]).id, m_scene.get<EntityInfo>(copied[i]).id);
        }
        copiedEntities.insert(copiedEntities.end(), copied.begin(), copied.end());
        copies.push_back(copy);
    }
    // References between duplicated entities point at the copies (a copied
    // camera follows the copied player), like copy and paste.
    remapEntityReferences(m_scene, copiedEntities, remap);
    setSelection(copies);
    markChanged();
    return copies;
}

Result<Entity> SceneDocument::groupSelection(std::string name) {
    const auto roots = topLevel(m_scene, selection());
    if (roots.empty()) return makeError(ErrorCode::NotFound, "Nothing is selected");
    const Entity first = roots.front();
    const Entity parent = m_scene.parent(first);
    const auto where = serviceUnder(m_scene, parent);
    if (name.empty()) name = "Group";
    if (const std::string why = refusedWith(where, name, {}); !why.empty()) {
        return makeError(ErrorCode::InvalidArgument, "No group can be made there: {}", why);
    }
    AutoEdit edit(*this, "Group");
    const Entity group = m_scene.createEntity(uniqueName(name), parent);
    if (group.isNull()) return makeError(ErrorCode::LimitExceeded, "The level is full");
    (void)m_scene.setParent(group, parent, first);
    // Only what the group's service can hold goes into it (it is where the first one is).
    for (const Entity root : roots) {
        if (scene::canHold(m_scene, where, root)) (void)m_scene.setParent(root, group, kNullEntity, true);
    }
    select(group);
    markChanged();
    return group;
}

Status SceneDocument::ungroup(Entity group) {
    if (!m_scene.isAlive(group)) return makeError(ErrorCode::NotFound, "The entity does not exist");
    if (scene::isService(m_scene, group)) return makeError(ErrorCode::InvalidArgument, "Services stay as they are");
    bool hasComponents = false;
    scene::forEachComponent(m_scene, group, [&](const ComponentInfo&, const void*) { hasComponents = true; });
    if (hasComponents) {
        return makeError(ErrorCode::InvalidArgument, "Only a group (an entity without components) can be ungrouped");
    }
    AutoEdit edit(*this, "Ungroup");
    const Entity parent = m_scene.parent(group);
    const auto children = m_scene.children(group);
    for (const Entity child : children) (void)m_scene.setParent(child, parent, group, true);
    m_scene.destroyEntity(group);
    setSelection(children);
    markChanged();
    return {};
}

std::string SceneDocument::copySelection() const {
    const auto roots = topLevel(m_scene, selection());
    return roots.empty() ? std::string() : project::serializeEntities(m_scene, roots);
}

Result<std::vector<Entity>> SceneDocument::paste(std::string_view text, const assets::AssetRegistry* assets,
                                                 Entity parent) {
    AutoEdit edit(*this, "Paste");
    parent = worldAsTop(m_scene, parent);
    auto pasted = project::pasteEntities(m_scene, text, assets, parent);
    if (!pasted) return pasted.error();
    // Into a service, only what it can hold.
    for (const Entity e : pasted.value()) {
        std::string why;
        if (!scene::canHold(m_scene, serviceUnder(m_scene, parent), e, &why)) {
            for (const Entity p : pasted.value()) m_scene.destroyEntity(p);
            return makeError(ErrorCode::InvalidArgument, "Cannot paste there: {}", why);
        }
    }
    for (const Entity e : pasted.value()) {
        auto& info = m_scene.get<EntityInfo>(e);
        // Only rename when the name is taken by another entity.
        std::string name = std::move(info.name);
        info.name.clear();
        info.name = m_scene.findByName(name).isNull() ? name : uniqueName(name);
    }
    setSelection(pasted.value());
    if (!pasted->empty()) markChanged();
    return pasted;
}

Status SceneDocument::setParent(Entity entity, Entity parent, Entity before) {
    if (scene::isService(m_scene, entity)) return makeError(ErrorCode::InvalidArgument, "Services stay where they are");
    if (!parent.isNull() && scene::serviceKindOf(m_scene, parent) == scene::ServiceKind::World) {
        parent = kNullEntity; // into the World: the top level
        before = kNullEntity;
    }
    if (std::string why; !scene::canHold(m_scene, serviceUnder(m_scene, parent), entity, &why)) {
        return makeError(ErrorCode::InvalidArgument, "{}", capitalized(why));
    }
    AutoEdit edit(*this, "Change Parent");
    auto status = m_scene.setParent(entity, parent, before, true);
    if (status) markChanged();
    return status;
}

Status SceneDocument::addComponent(Entity entity, const ComponentInfo& component) {
    if (!m_scene.isAlive(entity)) return makeError(ErrorCode::NotFound, "The entity does not exist");
    if (component.has(m_scene, entity)) {
        return makeError(ErrorCode::InvalidArgument, "The entity already has a {}", component.name);
    }
    if (auto allowed = canAddComponent(entity, component); !allowed) return allowed;
    AutoEdit edit(*this, std::format("Add {}", component.name));
    for (const ComponentInfo* required : missingRequirements(m_scene, entity, component)) required->add(m_scene, entity);
    component.add(m_scene, entity);
    markChanged();
    return {};
}

Status SceneDocument::canAddComponent(Entity entity, const ComponentInfo& component) const {
    if (component.name == "Service") return makeError(ErrorCode::InvalidArgument, "Services cannot be added");
    if (const auto kind = scene::serviceKindOf(m_scene, entity)) {
        if (*kind == scene::ServiceKind::Atmosphere && component.name == "Lighting") return {};
        return makeError(ErrorCode::InvalidArgument, "The {} service has no components{}", scene::serviceInfo(*kind).label,
                         *kind == scene::ServiceKind::Atmosphere ? " but the darkness (Lighting)" : "");
    }
    if (m_scene.tryGet<ModuleScript>(entity) != nullptr) {
        return makeError(ErrorCode::InvalidArgument, "A module script has nothing else (make another entity)");
    }
    bool hasComponents = false;
    scene::forEachComponent(m_scene, entity, [&](const ComponentInfo&, const void*) { hasComponents = true; });
    if (component.name == "ModuleScript" && hasComponents) {
        return makeError(ErrorCode::InvalidArgument, "A module script is an entity of its own, without other components");
    }
    const scene::ServiceKind where = scene::serviceOf(m_scene, entity);
    const auto in = [&](std::initializer_list<std::string_view> names) {
        return std::find(names.begin(), names.end(), component.name) != names.end();
    };
    if (where == scene::ServiceKind::ServerScripts && !in({"Scripts", "ModuleScript"})) {
        return makeError(ErrorCode::InvalidArgument,
                         "Server Scripts holds scripts, module scripts and folders (put objects in Server Vault)");
    }
    if (where == scene::ServiceKind::PlayerSetup && !in({"Scripts", "ModuleScript"})) {
        return makeError(ErrorCode::InvalidArgument, "Player Setup holds client scripts, module scripts and folders");
    }
    if ((where == scene::ServiceKind::PlayerScreen || where == scene::ServiceKind::LoadsFirst) &&
        !in({"Transform", "Text", "Panel", "Bar", "Button", "Tags", "Scripts", "ModuleScript"})) {
        return makeError(ErrorCode::InvalidArgument, "{} holds screen items (texts, panels, bars, buttons) and scripts",
                         scene::serviceInfo(where).label);
    }
    if (where == scene::ServiceKind::Teams) {
        return makeError(ErrorCode::InvalidArgument, "A team has only its Team component");
    }
    if (component.name == "Team") {
        return makeError(ErrorCode::InvalidArgument, "Teams are made in the Teams service (right-click it: Create > Team)");
    }
    // Whatever else the game tree does not take there (a sprite on a layer, a glow in the World).
    std::vector<const ComponentInfo*> after = missingRequirements(m_scene, entity, component);
    scene::forEachComponent(m_scene, entity, [&](const ComponentInfo& c, const void*) { after.push_back(&c); });
    after.push_back(&component);
    if (std::string why = refusedWith(where, m_scene.get<EntityInfo>(entity).name, after); !why.empty()) {
        return makeError(ErrorCode::InvalidArgument, "{}", why);
    }
    return {};
}

Status SceneDocument::removeComponent(Entity entity, const ComponentInfo& component) {
    if (!component.has(m_scene, entity)) return {};
    if (component.name == "Service") return makeError(ErrorCode::InvalidArgument, "Services cannot be removed");
    const auto users = dependents(m_scene, entity, component);
    if (!users.empty()) {
        return makeError(ErrorCode::InvalidArgument, "{} is needed by {}; remove that first", component.name,
                         users.front()->name);
    }
    std::vector<const ComponentInfo*> after;
    scene::forEachComponent(m_scene, entity, [&](const ComponentInfo& c, const void*) {
        if (&c != &component) after.push_back(&c);
    });
    const auto where = scene::serviceOf(m_scene, entity);
    if (std::string why = refusedWith(where, m_scene.get<EntityInfo>(entity).name, after); !why.empty()) {
        return makeError(ErrorCode::InvalidArgument, "{} stays (delete the whole thing instead): {}", component.name,
                         why);
    }
    AutoEdit edit(*this, std::format("Remove {}", component.name));
    component.remove(m_scene, entity);
    markChanged();
    return {};
}

Status SceneDocument::attachScript(Entity entity, assets::AssetId script) {
    if (!m_scene.isAlive(entity)) return makeError(ErrorCode::NotFound, "The entity does not exist");
    if (m_scene.tryGet<Scripts>(entity) == nullptr) {
        if (auto allowed = canAddComponent(entity, *scene::findComponentType("Scripts")); !allowed) return allowed;
    }
    auto* existing = m_scene.tryGet<Scripts>(entity);
    if (existing != nullptr && existing->items.size() >= kMaxScriptsPerEntity) {
        return makeError(ErrorCode::LimitExceeded, "An entity can have at most {} scripts", kMaxScriptsPerEntity);
    }
    AutoEdit edit(*this, "Add Script");
    if (existing == nullptr) existing = &m_scene.set(entity, Scripts{});
    existing->items.push_back(AttachedScript{script, {}});
    markChanged();
    return {};
}

void SceneDocument::detachScript(Entity entity, std::size_t index) {
    auto* scripts = m_scene.tryGet<Scripts>(entity);
    if (scripts == nullptr || index >= scripts->items.size()) return;
    AutoEdit edit(*this, "Remove Script");
    scripts->items.erase(scripts->items.begin() + static_cast<std::ptrdiff_t>(index));
    markChanged();
}

void SceneDocument::setScriptProperty(Entity entity, std::size_t index, std::string name, ScriptValue value) {
    auto* scripts = m_scene.tryGet<Scripts>(entity);
    if (scripts == nullptr || index >= scripts->items.size()) return;
    auto& props = scripts->items[index].properties;
    const auto it = std::find_if(props.begin(), props.end(), [&](const ScriptProperty& p) { return p.name == name; });
    if (it != props.end() && it->value == value) return;
    AutoEdit edit(*this, "Set Script Property");
    if (it != props.end()) {
        it->value = std::move(value);
    } else {
        props.push_back({std::move(name), std::move(value)});
    }
    markChanged();
}

void SceneDocument::resetScriptProperty(Entity entity, std::size_t index, std::string_view name) {
    auto* scripts = m_scene.tryGet<Scripts>(entity);
    if (scripts == nullptr || index >= scripts->items.size()) return;
    auto& props = scripts->items[index].properties;
    const auto it = std::find_if(props.begin(), props.end(), [&](const ScriptProperty& p) { return p.name == name; });
    if (it == props.end()) return;
    AutoEdit edit(*this, "Reset Script Property");
    props.erase(it);
    markChanged();
}

void SceneDocument::translateSelection(Vec2 worldDelta) {
    if (worldDelta.x == 0.0f && worldDelta.y == 0.0f) return;
    const auto roots = topLevel(m_scene, selection());
    AutoEdit edit(*this, "Move");
    for (const Entity e : roots) {
        if (m_scene.tryGet<Transform>(e) == nullptr) continue;
        m_scene.setWorldPosition(e, m_scene.worldPosition(e) + worldDelta);
        markChanged();
    }
}

void SceneDocument::resizeTilemap(Entity entity, int width, int height) {
    auto* map = m_scene.tryGet<Tilemap>(entity);
    if (map == nullptr) return;
    width = std::clamp(width, 1, kMaxTilemapDimension);
    height = std::clamp(height, 1, kMaxTilemapDimension);
    if (width == map->width && height == map->height) return;
    AutoEdit edit(*this, "Resize Tilemap");
    std::vector<int> tiles(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), -1);
    for (int y = 0; y < std::min(height, map->height); ++y) {
        for (int x = 0; x < std::min(width, map->width); ++x) {
            tiles[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] =
                map->tileAt(x, y);
        }
    }
    map->width = width;
    map->height = height;
    map->tiles = std::move(tiles);
    markChanged();
}

int SceneDocument::fillTiles(Entity entity, int x0, int y0, int x1, int y1, int tile) {
    auto* map = m_scene.tryGet<Tilemap>(entity);
    if (map == nullptr || map->width <= 0 || map->height <= 0) return 0;
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    x0 = std::max(x0, 0);
    y0 = std::max(y0, 0);
    x1 = std::min(x1, map->width - 1);
    y1 = std::min(y1, map->height - 1);
    int changed = 0;
    AutoEdit edit(*this, tile < 0 ? "Erase Tiles" : "Fill Tiles");
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            int& slot = map->tiles[static_cast<std::size_t>(y) * static_cast<std::size_t>(map->width) + static_cast<std::size_t>(x)];
            if (slot == tile) continue;
            slot = tile;
            ++changed;
        }
    }
    if (changed > 0) markChanged();
    return changed;
}

int SceneDocument::floodFillTiles(Entity entity, int x, int y, int tile) {
    auto* map = m_scene.tryGet<Tilemap>(entity);
    if (map == nullptr || x < 0 || y < 0 || x >= map->width || y >= map->height) return 0;
    const int target = map->tileAt(x, y);
    if (target == tile) return 0;
    AutoEdit edit(*this, "Fill Tiles");
    const auto at = [&](int cx, int cy) -> int& {
        return map->tiles[static_cast<std::size_t>(cy) * static_cast<std::size_t>(map->width) + static_cast<std::size_t>(cx)];
    };
    // Four-way fill of the connected cells that hold the same tile, with an explicit stack.
    // Cells are changed when pushed, so each is on the stack at most once.
    std::vector<std::pair<int, int>> stack{{x, y}};
    at(x, y) = tile;
    int changed = 1;
    while (!stack.empty()) {
        const auto [cx, cy] = stack.back();
        stack.pop_back();
        for (const auto& [nx, ny] : {std::pair{cx + 1, cy}, std::pair{cx - 1, cy}, std::pair{cx, cy + 1}, std::pair{cx, cy - 1}}) {
            if (nx < 0 || ny < 0 || nx >= map->width || ny >= map->height || at(nx, ny) != target) continue;
            at(nx, ny) = tile;
            ++changed;
            stack.emplace_back(nx, ny);
        }
    }
    if (changed > 0) markChanged();
    return changed;
}

bool SceneDocument::setTile(Entity entity, int x, int y, int tile) {
    auto* map = m_scene.tryGet<Tilemap>(entity);
    if (map == nullptr || x < 0 || y < 0 || x >= map->width || y >= map->height) return false;
    int& slot = map->tiles[static_cast<std::size_t>(y) * static_cast<std::size_t>(map->width) + static_cast<std::size_t>(x)];
    if (slot == tile) return false;
    AutoEdit edit(*this, tile < 0 ? "Erase Tiles" : "Paint Tiles");
    slot = tile;
    markChanged();
    return true;
}

} // namespace px::editor

#pragma once

#include "px/core/Color.hpp"
#include "px/core/Math.hpp"
#include "px/core/Result.hpp"
#include "px/project/Project.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Scene.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Studio's templates ("<id>.template.json", format "px.template"): ready
// games to start from, made of the starter library's objects. A template
// either copies a whole project folder (the examples) or describes a level:
// tile maps drawn as rows of characters, whose legend also places objects,
// plus objects at given points. Studio builds the level into a new project
// (editor::createFromTemplate). Format reference: docs/templates.md.
namespace px::project {

inline constexpr int kTemplateFormatVersion = 1;
inline constexpr std::string_view kTemplateFileSuffix = ".template.json";
inline constexpr int kMaxTemplateMapSize = 512; // rows and columns of one map

// One library object to put in the level, with changes to it.
struct TemplatePiece {
    std::string object;     // a Toolbox object's name ("Coin")
    std::string name;       // renames the entity ("" keeps the object's name)
    std::string components; // JSON object of components and fields to change or add ("" for none)
    std::vector<scene::ScriptProperty> properties; // script properties to change
};

struct TemplateMap {
    std::string object;              // a Toolbox tile map object ("Ground", "Meadow", "Wall Ring")
    std::string name;                // its entity's name ("" keeps it)
    Vec2 at{};                       // world position of its top-left corner
    std::vector<std::string> rows;   // one character per tile
    std::map<char, int> tiles;       // character -> tile index (others are empty)
    std::map<char, TemplatePiece> pieces; // character -> object placed at the middle of that tile
    std::map<char, int> under;       // character -> the tile under a piece (default: empty)
    std::string components;          // changes to the tile map entity
};

struct TemplatePlacement {
    TemplatePiece piece;
    std::vector<Vec2> at; // world positions (one object each)
};

struct TemplateManifest {
    std::string name;
    std::string description;
    std::string projectName;            // the suggested name of the new project
    GameType gameType = GameType::Platformer;
    int order = 100;                    // place in the gallery
    std::vector<std::string> features;  // a few words on the card ("Checkpoints", "Springs")
    std::string copy;                   // a project folder to copy, relative to the template file
    std::optional<Color> background;    // the scene's background colour
    std::vector<TemplateMap> maps;
    std::vector<TemplatePlacement> objects;
};

[[nodiscard]] Result<TemplateManifest> parseTemplate(std::string_view json, std::string_view sourceName);

// Changes an entity with a JSON object of components ({"Sprite": {"layer": 3}}):
// fields given are read into the components (added with their defaults when the
// entity has none); then `properties` are set on its scripts (on every script
// that has the property, else on the first). Checked like a scene file.
[[nodiscard]] Status changeEntity(scene::Scene& scene, scene::Entity entity, std::string_view componentsJson,
                                  const std::vector<scene::ScriptProperty>& properties = {});

} // namespace px::project

-- Iso: the island's map and the isometric sums the other scripts share
-- (a module script: `local Iso = require("Iso")`).
--
-- The map is a grid of cells; each is a diamond of 128 x 64 on the screen.
-- Map x runs towards the bottom right of the screen, map y towards the
-- bottom left, and a height step lifts a cell 32 pixels. Things are drawn
-- in order of how far down the map they are (x + y): this is what makes
-- the player walk behind a tree, or in front of it.
--
-- Written by tools/generate_test_games.py: the map below is the level.

local Iso = {}

-- ~ water, g grass, f flowers, s sand, p path, b bridge, H plateau (2 steps
-- up), u stairs (1 step up, climbing towards smaller map y), T tree,
-- R rock, c crystal, C crystal on the plateau, S start, O portal.
Iso.rows = {
    "~~~~~~~~~~~~~~~~~~",
    "~~ssggTgf~~~~~~~~~",
    "~sggcgggg~~~~~~~~~",
    "~sTggggpgT~~~~~~~~",
    "~cgHHHgpggs~~~~~~~",
    "~gTHCHgpgcs~~ssg~~",
    "~gfHHHgpggs~~gggg~",
    "~gSggupppppbbpOgg~",
    "~ggRgggpggs~~sgcg~",
    "~sgggTgpgTs~~sgg~~",
    "~~sgcggpgs~~~~~~~~",
    "~~~ssggggs~~~~~~~~",
    "~~~~~ssss~~~~~~~~~",
    "~~~~~~~~~~~~~~~~~~",
}
Iso.origin = Vec2(960, 128)
Iso.mapWidth = #Iso.rows[1]
Iso.mapHeight = #Iso.rows
Iso.cellSize = Vec2(128, 64)
Iso.step = 32

local HEIGHT = { H = 2, C = 2, u = 1 }
local BLOCKED = { ["~"] = true, T = true, R = true }

-- Where each player is on the map (their Iso Walker scripts), by entity id.
Iso.walkers = {}

function Iso.kind(i, j)
    if i < 0 or j < 0 or i >= Iso.mapWidth or j >= Iso.mapHeight then
        return "~"
    end
    return string.sub(Iso.rows[j + 1], i + 1, i + 1)
end

function Iso.height(i, j)
    return HEIGHT[Iso.kind(i, j)] or 0
end

function Iso.heightAt(mx, my)
    return Iso.height(math.floor(mx), math.floor(my))
end

function Iso.walkable(i, j)
    return not BLOCKED[Iso.kind(i, j)]
end

-- The point on the screen of the map point (mx, my) at height z.
function Iso.toScreen(mx, my, z)
    return Iso.origin + Vec2((mx - my) * Iso.cellSize.x / 2, (mx + my) * Iso.cellSize.y / 2 - (z or 0) * Iso.step)
end

-- The Sprite layer of something standing at (mx, my): further down the map
-- is drawn later. On a raised cell it is drawn after that cell's block.
function Iso.layer(mx, my)
    local layer = math.floor((mx + my) * 100) + 50
    local i, j = math.floor(mx), math.floor(my)
    if Iso.height(i, j) > 0 then
        layer = math.max(layer, (i + j + 1) * 100 + 60)
    end
    return layer
end

return Iso

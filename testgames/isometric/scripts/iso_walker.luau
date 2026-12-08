-- Iso Walker: moves a player around the isometric map. The stick (or the
-- arrow keys) pushes on the screen; the walker turns that into a direction
-- on the map, stops at water, trees and rocks, climbs one height step at a
-- time (stairs onto the plateau) and hops with jump. It places the character
-- on the screen and sets its Sprite layer so it is drawn behind or in front
-- of trees and blocks.
--
-- The character's first child is its shadow, which stays on the ground.

local Iso = require("Iso")

local Walker = {
    properties = {
        speed = 3, -- map cells per second
        start = Vec2(2.5, 7.5), -- where it starts on the map
        radius = 0.22, -- how wide it is, in cells
        hop = 7, -- how fast a hop starts, in height steps per second
        hopSound = "Hop",
    },
}

local CORNERS = { Vec2(-1, -1), Vec2(1, -1), Vec2(-1, 1), Vec2(1, 1) }
local HOP_FALL = 28 -- height steps per second per second
local FRAME = 64

function Walker:Start()
    self.at = self.start
    self.z = Iso.heightAt(self.at.x, self.at.y)
    self.hopZ, self.hopV = 0, 0
    self.back, self.left = false, false
    self.walked, self.frame = 0, -1
    self.layer = nil
    self.shadow = self.entity:getChildren()[1]
    Iso.walkers[self.entity.id] = self
    self:place(false)
end

function Walker:Destroy()
    Iso.walkers[self.entity.id] = nil
end

-- Can it stand at (mx, my) when coming from height h? All four corners must be
-- on land and at most one step up or down.
function Walker:canStand(mx, my, h)
    for _, c in CORNERS do
        local i, j = math.floor(mx + c.x * self.radius), math.floor(my + c.y * self.radius)
        if not Iso.walkable(i, j) or math.abs(Iso.height(i, j) - h) > 1 then
            return false
        end
    end
    return true
end

function Walker:Tick(dt)
    local push = Input.moveVector(self.entity)
    -- Screen right is map (+x, -y), screen down is map (+x, +y).
    local dir = Vec2(push.x + push.y, push.y - push.x) * 0.70710678
    local h = Iso.heightAt(self.at.x, self.at.y)
    local move = dir * (self.speed * dt)
    local before = self.at
    if self:canStand(self.at.x + move.x, self.at.y, h) then
        self.at = Vec2(self.at.x + move.x, self.at.y)
    end
    if self:canStand(self.at.x, self.at.y + move.y, h) then
        self.at = Vec2(self.at.x, self.at.y + move.y)
    end
    local ground = Iso.heightAt(self.at.x, self.at.y)
    self.z += (ground - self.z) * math.min(1, dt * 14)
    if Input.wasPressed("jump", self.entity) and self.hopZ == 0 then
        self.hopV = self.hop
        if self.hopSound ~= "" then
            Sound.playAt(self.hopSound, self.entity.position, 0.6)
        end
    end
    if self.hopV ~= 0 then
        self.hopZ += self.hopV * dt
        self.hopV -= HOP_FALL * dt
        if self.hopZ <= 0 then
            self.hopZ, self.hopV = 0, 0
        end
    end
    local moved = self.at - before
    local screenX, screenY = moved.x - moved.y, moved.x + moved.y
    if screenY > 0.0001 then
        self.back = false
    elseif screenY < -0.0001 then
        self.back = true
    end
    if screenX > 0.0001 then
        self.left = false
    elseif screenX < -0.0001 then
        self.left = true
    end
    local walking = vector.magnitude(moved) > 0
    self.walked = walking and self.walked + vector.magnitude(moved) or 0
    self:place(walking)
end

function Walker:place(walking)
    self.entity.position = Iso.toScreen(self.at.x, self.at.y, self.z + self.hopZ)
    local frame = (self.back and 3 or 0) + (walking and 1 + math.floor(self.walked * 4) % 2 or 0)
    if frame ~= self.frame then
        self.frame = frame
        self.entity:set("Sprite", "source", { x = frame * FRAME, y = 0, w = FRAME, h = 96 })
    end
    self.entity.flipX = self.left
    local layer = Iso.layer(self.at.x, self.at.y)
    if layer ~= self.layer then
        self.layer = layer
        self.entity:set("Sprite", "layer", layer)
        if self.shadow then
            self.shadow:set("Sprite", "layer", layer - 1)
        end
    end
    if self.shadow then
        self.shadow.localPosition = Vec2(0, self.hopZ * Iso.step)
    end
end

return Walker

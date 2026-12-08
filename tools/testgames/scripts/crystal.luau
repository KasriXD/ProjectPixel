-- Crystal: bobs up and down; a player who walks onto its cell (at its height)
-- collects it.

local Iso = require("Iso")

local Crystal = {
    properties = {
        cell = Vec2(4, 2), -- its cell on the map
        reach = 0.5, -- how close a player must come, in cells
        value = 100,
        sound = "Chime",
    },
}

function Crystal:Start()
    self.at = self.cell + Vec2(0.5, 0.5)
    self.h = Iso.height(self.cell.x, self.cell.y)
    local glow = self.entity:getChildren()[1]
    if glow then
        Tween.to(glow, { localPosition = glow.localPosition + Vec2(0, -10) }, 0.9,
            { easing = "inOutSine", loops = -1, yoyo = true })
    end
end

function Crystal:Tick(dt)
    for _, walker in Iso.walkers do
        if vector.magnitude(walker.at - self.at) < self.reach and math.abs(walker.z - self.h) < 0.5 then
            Sound.playAt(self.sound, self.entity.position, 0.9)
            Game.addScore(self.value)
            Input.vibrate(0.3, 0.06, walker.entity)
            Events.emit("crystal", self.entity.position)
            self.entity:destroy()
            return
        end
    end
end

return Crystal

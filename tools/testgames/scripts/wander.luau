-- Wander: moves the entity round a loop (an oval) at a steady pace, so a
-- camera following it looks ahead one way, then the other
-- (docs/cameras.md#following).

local Wander = {
    properties = {
        width = 220, -- how far it goes left and right of where it starts
        height = 70, -- how far up and down
        seconds = 9, -- seconds for one loop
    },
}

function Wander:Start()
    self.start = self.entity.position
    self.time = 0
end

function Wander:Tick(dt)
    self.time += dt
    local a = self.time / self.seconds * 2 * math.pi
    self.entity.position = self.start + Vec2(math.sin(a) * self.width, math.sin(a * 2) * self.height)
end

return Wander

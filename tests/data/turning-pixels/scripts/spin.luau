-- Spin: turns the entity round and round (a saw blade, a drone's blades).
-- Smooth rotation is what this tests: the picture turns a little every tick.

local Spin = {
    properties = {
        speed = 180, -- degrees per second, clockwise (negative: the other way)
    },
}

function Spin:Tick(dt)
    self.entity.localRotation = (self.entity.localRotation + self.speed * dt) % 360
end

return Spin

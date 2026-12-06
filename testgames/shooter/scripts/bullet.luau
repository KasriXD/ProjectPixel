-- Bullet: flies the way it faces (its rotation), stops at walls and hits
-- drones (tag "enemy"). A spawned bullet is turned by whoever fired it.

local Bullet = {
    properties = {
        speed = 900, -- units per second
        lifetime = 1.2, -- seconds before it disappears on its own
    },
}

function Bullet:Start()
    local angle = math.rad(self.entity.rotation)
    self.direction = Vec2(math.cos(angle), math.sin(angle))
    self.age = 0
end

function Bullet:Tick(dt)
    self.age += dt
    if self.age > self.lifetime then
        self.entity:destroy()
        return
    end
    local from = self.entity.position
    local to = from + self.direction * self.speed * dt
    if Physics.raycast(from, to, { solidsOnly = true }) then
        World.spawn("Spark", from)
        self.entity:destroy()
        return
    end
    self.entity.position = to
    for _, other in Physics.overlap(to, Vec2(24, 24)) do
        if other:hasTag("enemy") then
            Events.emit("drone_hit", other)
            World.spawn("Spark", to)
            self.entity:destroy()
            return
        end
    end
end

return Bullet

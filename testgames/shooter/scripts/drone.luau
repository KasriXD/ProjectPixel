-- Drone: flies straight at the nearest player, turning to face where it
-- goes. Bullets hit it ("drone_hit"); touching a tank hurts the tank
-- ("tank_hit") and the drone blows up.

local Drone = {
    properties = {
        speed = 150, -- units per second
        turnSpeed = 300, -- degrees per second
        health = 2, -- bullets it takes
        points = 10,
    },
}

local function difference(from, to)
    return (to - from + 540) % 360 - 180
end

function Drone:Start()
    self.hp = self.health
    self.flash = 0
    self.listener = Events.on("drone_hit", function(drone)
        if drone == self.entity then
            self:hit()
        end
    end)
end

function Drone:Destroy()
    Events.off(self.listener)
end

function Drone:explode()
    World.spawn("Boom", self.entity.position)
    Events.emit("drone_down", self.points)
    self.entity:destroy()
end

function Drone:hit()
    if self.hp <= 0 then
        return
    end
    self.hp -= 1
    -- A white flash through the drone's shader (docs/shaders.md#from-a-script).
    self.flash = 0.08
    self.entity:setShaderParam("amount", 0.8)
    if self.hp <= 0 then
        Game.addScore(self.points)
        self:explode()
    end
end

function Drone:Tick(dt)
    if self.hp <= 0 then
        return
    end
    if self.flash > 0 then
        self.flash -= dt
        if self.flash <= 0 then
            self.entity:setShaderParam("amount", 0)
        end
    end
    local target, best = nil, math.huge
    for _, player in Players.getAll() do
        local d = vector.magnitude(player.position - self.entity.position)
        if d < best then
            target, best = player, d
        end
    end
    if not target then
        return
    end
    if best < 46 then
        self.hp = 0
        Events.emit("tank_hit", target)
        self:explode()
        return
    end
    local to = target.position - self.entity.position
    local want = math.deg(math.atan2(to.y, to.x))
    local d = difference(self.entity.rotation, want)
    local step = self.turnSpeed * dt
    self.entity.rotation = (self.entity.rotation + math.clamp(d, -step, step)) % 360
    -- It flies the way it faces, so it swings round in curves.
    local angle = math.rad(self.entity.rotation)
    self.entity.position += Vec2(math.cos(angle), math.sin(angle)) * self.speed * dt
end

return Drone

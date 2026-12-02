-- Chaser: goes after the nearest player, finding its way around walls
-- (Physics.findPath). For top-down games and flying enemies: it does not
-- fall or jump. Add Hazard to the same entity to make touching it hurt.
--
-- Attach to an entity with a BoxCollider and a KinematicBody (and no
-- controller).

local Chaser = {
    properties = {
        speed = 45, -- units per second
        range = 160, -- starts chasing a player this close (0: anywhere)
        giveUp = 260, -- stops when they get this far away
        repath = 0.4, -- seconds between finding a new way
        tag = "", -- chase entities with this tag instead of players
    },
}

function Chaser:Start()
    self.timer = 0
    self.path = nil
    self.step = 1
    self.chasing = false
    self.size = self.entity:get("BoxCollider", "size")
end

-- The nearest thing to chase, and how far it is.
function Chaser:nearest()
    local me = self.entity.position
    local list = self.tag ~= "" and World.findWithTag(self.tag) or Players.getAll()
    local best, bestDistance = nil, math.huge
    for _, other in list do
        local d = vector.magnitude(other.position - me)
        if d < bestDistance then
            best, bestDistance = other, d
        end
    end
    return best, bestDistance
end

function Chaser:Tick(dt)
    self.timer -= dt
    if self.timer <= 0 then
        self.timer = self.repath
        local target, distance = self:nearest()
        local inRange = target ~= nil and (self.range == 0 or distance <= self.range)
        self.chasing = target ~= nil and (inRange or (self.chasing and distance <= self.giveUp))
        self.path = nil
        if self.chasing then
            self.path = Physics.findPath(self.entity.position, target.position, { size = self.size })
            self.step = 1
        end
    end
    local path = self.path
    if path == nil or self.step > #path then
        self.entity.velocity = Vec2(0, 0)
        return
    end
    local towards = path[self.step] - self.entity.position
    local distance = vector.magnitude(towards)
    if distance < 2 then
        self.step += 1
        return
    end
    self.entity.velocity = towards / distance * self.speed
end

return Chaser

-- Tank: the player's tank in the top-down shooter test game.
--
-- The tank itself does not turn (its TopDownController moves it); its two
-- children do. "Body" turns smoothly towards where the player pushes, and
-- "Turret" aims at the nearest drone by itself, because players cannot aim
-- with the mouse or a second thumb yet (ROADMAP.md, Milestone 34). The
-- "fire" action shoots bullets from the end of the barrel. A Text child on
-- the screen shows this player's health (only they see it).

local Tank = {
    properties = {
        turnSpeed = 540, -- degrees per second the body turns
        aimSpeed = 720, -- degrees per second the turret turns
        range = 520, -- the turret aims at drones this close
        fireEvery = 0.16, -- seconds between bullets while "fire" is held
        health = 5,
    },
}

-- The shortest way round from one angle to another, in degrees (-180..180).
local function difference(from, to)
    return (to - from + 540) % 360 - 180
end

local function approach(from, to, step)
    local d = difference(from, to)
    if math.abs(d) <= step then
        return to
    end
    return from + math.sign(d) * step
end

function Tank:Start()
    self.body = nil
    self.turret = nil
    self.healthText = nil
    for _, child in self.entity:getChildren() do
        if child.name == "Body" then
            self.body = child
        elseif child.name == "Turret" then
            self.turret = child
        elseif child.name == "Health" then
            self.healthText = child
        end
    end
    self.hp = self.health
    self.cooldown = 0
    self:showHealth()
    Events.on("tank_hit", function(tank)
        if tank == self.entity then
            self:hurt()
        end
    end)
end

function Tank:showHealth()
    if self.healthText then
        self.healthText.text = "HEALTH " .. string.rep("|", self.hp)
    end
end

function Tank:hurt()
    self.hp -= 1
    Input.vibrate(0.6, 0.15, self.entity)
    if self.hp <= 0 then
        self.hp = self.health
        self.entity:respawn()
    end
    self:showHealth()
end

function Tank:nearestDrone()
    local best, bestDistance = nil, self.range
    for _, drone in World.findWithTag("enemy") do
        local d = vector.magnitude(drone.position - self.entity.position)
        if d < bestDistance then
            best, bestDistance = drone, d
        end
    end
    return best
end

function Tank:Tick(dt)
    local move = Input.moveVector(self.entity)
    if self.body and vector.magnitude(move) > 0.2 then
        local want = math.deg(math.atan2(move.y, move.x))
        self.body.localRotation = approach(self.body.localRotation, want, self.turnSpeed * dt) % 360
    end

    if self.turret then
        local target = self:nearestDrone()
        local want = self.body and self.body.localRotation or 0
        if target then
            local to = target.position - self.entity.position
            want = math.deg(math.atan2(to.y, to.x))
        end
        self.turret.localRotation = approach(self.turret.localRotation, want, self.aimSpeed * dt) % 360
    end

    self.cooldown -= dt
    if self.turret and Input.isDown("fire", self.entity) and self.cooldown <= 0 then
        self.cooldown = self.fireEvery
        local angle = math.rad(self.turret.localRotation)
        local tip = self.entity.position + Vec2(math.cos(angle), math.sin(angle)) * 40
        local bullet = World.spawn("Bullet", tip)
        bullet.rotation = self.turret.localRotation
        Sound.playAt("Shot", tip, 0.35)
    end
end

return Tank

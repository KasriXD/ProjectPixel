-- Blaster switch: when a player steps on it, the piston kicks the target
-- (a PhysicsBody) with an impulse. A heavy block moves less: its velocity
-- changes by impulse / mass, then friction slows it down.
--
-- The switch's first child is the pressed switch, shown while a player is on it.

local Blaster = {
    properties = {
        target = "Steel Block",
        piston = "Piston",
        impulse = Vec2(2000, 0),
        cooldown = 1,
        sound = "Door",
    },
}

function Blaster:Start()
    self.wait = 0
    self.standing = 0
    self.pressed = self.entity:getChildren()[1]
end

function Blaster:Tick(dt)
    self.wait = math.max(0, self.wait - dt)
end

function Blaster:TriggerEnter(other)
    if not other:hasComponent("Player") then
        return
    end
    self.standing += 1
    if self.pressed then
        self.pressed.visible = true
    end
    if self.wait > 0 then
        return
    end
    self.wait = self.cooldown
    local target = World.find(self.target)
    if target then
        target:applyImpulse(self.impulse)
    end
    local piston = World.find(self.piston)
    if piston then
        local home = piston.position
        Tween.to(piston, { position = home + Vec2(26, 0) }, 0.08, {
            easing = "outQuad",
            done = function(p)
                Tween.to(p, { position = home }, 0.4)
            end,
        })
    end
    Sound.playAt(self.sound, self.entity.position, 1, 0.7)
    Input.vibrate(0.7, 0.2, other)
end

function Blaster:TriggerExit(other)
    if other:hasComponent("Player") then
        self.standing = math.max(0, self.standing - 1)
        if self.pressed and self.standing == 0 then
            self.pressed.visible = false
        end
    end
end

return Blaster

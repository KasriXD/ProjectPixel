-- Dispenser button: each time a player steps on it, a crate drops from the
-- chute (at most `most` crates at once). Stack them to climb.
--
-- The button's first child is the pressed button, shown while a player is on it.

local Dispenser = {
    properties = {
        prefab = "Crate",
        chute = "Chute", -- the entity the crates drop from
        most = 3,
        cooldown = 0.5, -- seconds before the next crate
        sound = "Key",
    },
}

function Dispenser:Start()
    self.made = {}
    self.wait = 0
    self.standing = 0
    self.pressed = self.entity:getChildren()[1]
end

function Dispenser:Tick(dt)
    self.wait = math.max(0, self.wait - dt)
end

function Dispenser:TriggerEnter(other)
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
    local alive = {}
    for _, crate in self.made do
        if crate:isValid() then
            table.insert(alive, crate)
        end
    end
    self.made = alive
    if #alive >= self.most then
        return
    end
    local chute = World.find(self.chute)
    if chute == nil then
        return
    end
    table.insert(self.made, World.spawn(self.prefab, chute.position + Vec2(0, 56)))
    self.wait = self.cooldown
    Sound.playAt(self.sound, self.entity.position, 0.8)
    Input.vibrate(0.3, 0.08, other)
end

function Dispenser:TriggerExit(other)
    if other:hasComponent("Player") then
        self.standing = math.max(0, self.standing - 1)
        if self.pressed and self.standing == 0 then
            self.pressed.visible = false
        end
    end
end

return Dispenser

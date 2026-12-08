-- Pressure plate: on while something heavy rests on it: a PhysicsBody such
-- as a crate, a steel block or a ball (not a player: walking off would close
-- the gate again). Lights up and tells the gates on the same channel.
--
-- The plate's first child is its lit light, shown while it is on.

local Plate = {
    properties = {
        channel = "A", -- gates with this channel open while the plate is on
        area = Vec2(36, 14), -- the box just above the plate that is weighed
        sound = "Click",
        holdOff = 0.3, -- seconds empty before it goes off (a bouncing ball does not flicker it)
    },
}

function Plate:Start()
    self.on = false
    self.empty = 0
    self.lit = self.entity:getChildren()[1]
end

function Plate:Tick(dt)
    local on = false
    for _, thing in Physics.overlap(self.entity.position + Vec2(0, -10), self.area) do
        if thing:hasComponent("PhysicsBody") then
            on = true
            break
        end
    end
    if on then
        self.empty = 0
    elseif self.on then
        self.empty += dt
        if self.empty < self.holdOff then
            return
        end
    end
    if on == self.on then
        return
    end
    self.on = on
    if self.lit then
        self.lit.visible = on
    end
    if self.sound ~= "" then
        Sound.playAt(self.sound, self.entity.position, 0.7, on and 1.25 or 0.8)
    end
    Events.emit(on and "plate_on" or "plate_off", self.channel)
end

return Plate

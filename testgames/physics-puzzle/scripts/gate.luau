-- Gate: a solid bar that slides up while a pressure plate on its channel is
-- on, and back down when it goes off.

local Gate = {
    properties = {
        channel = "A",
        lift = 192, -- how far it slides up
        seconds = 0.7,
        sound = "Door",
    },
}

function Gate:Start()
    self.closedAt = self.entity.position
    self.isOpen = false
    self.listeners = {
        Events.on("plate_on", function(channel)
            if channel == self.channel then
                self:setOpen(true)
            end
        end),
        Events.on("plate_off", function(channel)
            if channel == self.channel then
                self:setOpen(false)
            end
        end),
    }
end

function Gate:setOpen(open)
    if open == self.isOpen then
        return
    end
    self.isOpen = open
    local goal = open and self.closedAt + Vec2(0, -self.lift) or self.closedAt
    Tween.to(self.entity, { position = goal }, self.seconds, { easing = "inOutQuad" })
    if self.sound ~= "" then
        Sound.playAt(self.sound, self.entity.position, 0.8)
    end
    Events.emit(open and "gate_open" or "gate_closed", self.channel)
end

function Gate:Destroy()
    for _, id in self.listeners do
        Events.off(id)
    end
end

return Gate

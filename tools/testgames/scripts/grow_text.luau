-- Grow Text: the text's size steps from `from` to `to` game pixels and back,
-- one pixel every `seconds`. An outline font is drawn at each size it is
-- asked for (docs/text.md#outline-fonts).

local GrowText = {
    properties = {
        from = 8,
        to = 20,
        seconds = 0.25,
    },
}

function GrowText:Start()
    self.time = 0
    self.size = self.from
    self.step = 1
end

function GrowText:Tick(dt)
    self.time += dt
    if self.time >= self.seconds then
        self.time -= self.seconds
        if self.size >= self.to then
            self.step = -1
        elseif self.size <= self.from then
            self.step = 1
        end
        self.size += self.step
        self.entity:set("Text", "size", self.size)
    end
end

return GrowText

-- Quarter Turn: turns the entity a quarter turn (90 degrees) every few
-- seconds. A pixel-art picture turned by whole quarter turns has no screen
-- pixel on the edge between two picture pixels, so every renderer and
-- graphics chip draws it the same (smooth turning: Spin).

local QuarterTurn = {
    properties = {
        seconds = 1, -- between turns
    },
}

function QuarterTurn:Start()
    self.time = 0
end

function QuarterTurn:Tick(dt)
    self.time += dt
    if self.time >= self.seconds then
        self.time -= self.seconds
        self.entity.localRotation = (self.entity.localRotation + 90) % 360
    end
end

return QuarterTurn

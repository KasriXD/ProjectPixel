-- Slide: moves the entity sideways at a steady speed that is not a whole
-- number of pixels a tick, back to the start once it has gone far enough.
-- With smooth movement it is drawn between pixels (docs/smooth-movement.md).

local Slide = {
    properties = {
        speed = 13, -- units per second (13 / 60 of a pixel a tick)
        distance = 48, -- how far it goes before it starts again
    },
}

function Slide:Start()
    self.start = self.entity.position
    self.gone = 0
end

function Slide:Tick(dt)
    self.gone = (self.gone + self.speed * dt) % self.distance
    self.entity.position = self.start + Vec2(self.gone, 0)
end

return Slide

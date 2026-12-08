-- Turn Camera: swings this entity's camera to one side and back (its
-- rotation), and shakes it now and then (docs/cameras.md).

local TurnCamera = {
    properties = {
        swing = 14, -- the most it turns either way, in degrees
        seconds = 6, -- seconds for one swing there and back
        shakeEvery = 4, -- seconds between shakes (0: never)
    },
}

function TurnCamera:Start()
    self.time = 0
    self.nextShake = self.shakeEvery
end

function TurnCamera:Tick(dt)
    self.time += dt
    self.entity:set("Camera", "rotation", math.sin(self.time / self.seconds * 2 * math.pi) * self.swing)
    if self.shakeEvery > 0 and self.time >= self.nextShake then
        self.nextShake += self.shakeEvery
        Camera.shake(3, 0.6, self.entity)
    end
end

return TurnCamera

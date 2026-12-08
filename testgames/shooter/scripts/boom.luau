-- Boom: a burst of sparks (its ParticleEmitter), then it removes itself.

local Boom = {
    properties = {
        count = 24, -- particles in the burst
        lifetime = 0.8, -- seconds before the entity goes
        shake = 6, -- how far the camera shakes, in world units
    },
}

function Boom:Start()
    self.entity:emit(self.count)
    self.age = 0
    Camera.shake(self.shake, 0.35) -- every camera (docs/cameras.md#shake)
end

function Boom:Tick(dt)
    self.age += dt
    if self.age > self.lifetime then
        self.entity:destroy()
    end
end

return Boom

-- Boom: a burst of sparks (its ParticleEmitter), then it removes itself.

local Boom = {
    properties = {
        count = 24, -- particles in the burst
        lifetime = 0.8, -- seconds before the entity goes
    },
}

function Boom:Start()
    self.entity:emit(self.count)
    self.age = 0
end

function Boom:Tick(dt)
    self.age += dt
    if self.age > self.lifetime then
        self.entity:destroy()
    end
end

return Boom

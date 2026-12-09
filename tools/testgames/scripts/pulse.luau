-- Pulse: moves one of the sprite's shader settings up and down and back
-- (a flash that comes and goes, a sprite that dissolves and comes back),
-- with entity:setShaderParam (docs/shaders.md#from-a-script).

local Pulse = {
    properties = {
        param = "amount", -- the shader's param
        seconds = 2, -- up and back down
        low = 0,
        high = 1,
    },
}

function Pulse:Start()
    self.time = 0
end

function Pulse:Tick(dt)
    self.time = (self.time + dt) % self.seconds
    local half = self.seconds / 2
    local k = if self.time < half then self.time / half else (self.seconds - self.time) / half
    -- Steps of 1/32, so the same few pictures are worked out again and again.
    k = math.floor(k * 32 + 0.5) / 32
    self.entity:setShaderParam(self.param, self.low + (self.high - self.low) * k)
end

return Pulse

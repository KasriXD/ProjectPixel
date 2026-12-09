-- Shimmer: a band of light sweeps across the sprite, again and again.
param speed = 0.5 from 0 to 4
param strength = 0.4 from 0 to 1
local band = fract(uv.x + uv.y * 0.5 - time * speed)
if band > 0.8 then
    color.rgb = min(color.rgb + vec3(strength, strength, strength), vec3(1, 1, 1))
end

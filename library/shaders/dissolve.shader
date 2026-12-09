-- Dissolve: the sprite breaks up into pieces as `amount` goes from 0 to 1.
param amount = 0.5 from 0 to 1
param grain = 3 from 1 to 16
local n = noise(pixel / grain)
if n < amount then
    color.a = 0
elseif n < amount + 0.08 then
    color.rgb = vec3(1, 0.8, 0.3)
end

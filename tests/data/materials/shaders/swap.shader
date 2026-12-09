-- Colour swap: one colour of the picture becomes another (a second
-- player's clothes, a team colour), without a second picture.
param find = #ff0000
param replace = #3060ff
param near = 0.15 from 0 to 1
if distance(color.rgb, find.rgb) < near then
    color.rgb = replace.rgb
end

-- Scan lines: every other row of picture pixels a little darker, like an old screen.
param dark = 0.7 from 0 to 1
if mod(floor(pixel.y), 2) == 1 then
    color.rgb = color.rgb * dark
end

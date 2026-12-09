-- Outline: a line of colour around the sprite's shape, one picture pixel wide.
-- `margin 1` gives the line room outside the frame.
margin 1
param edge = #ffffff
if color.a == 0 then
    local around = 0
    for i = 0, 3 do
        local dx = 0
        local dy = 0
        if i == 0 then dx = 1 elseif i == 1 then dx = -1 elseif i == 2 then dy = 1 else dy = -1 end
        around = max(around, sample(uv + vec2(dx, dy) * texel).a)
    end
    if around > 0 then color = edge end
end

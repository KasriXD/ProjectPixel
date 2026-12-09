-- Flash: the sprite turns towards a colour for a moment (hit, pick-up).
-- A script sets `amount` (entity:setShaderParam("amount", 1)) and lets it fall.
param amount = 0 from 0 to 1
param tint = #ffffff
color.rgb = mix(color.rgb, tint.rgb, amount)

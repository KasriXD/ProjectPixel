-- Grey: takes the colour away (a frozen enemy, a locked door).
param amount = 1 from 0 to 1
local grey = luminance(color.rgb)
color.rgb = mix(color.rgb, vec3(grey, grey, grey), amount)

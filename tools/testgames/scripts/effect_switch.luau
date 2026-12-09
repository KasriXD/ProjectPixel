-- Effect Switch: turns a screen effect on and off every few seconds with
-- ScreenEffects.get (docs/screen-effects.md#from-a-script): the effects'
-- picture checks see it both ways.

local EffectSwitch = {
    properties = {
        effect = "Soft Focus", -- the effect's name in the Screen Effects service
        component = "Blur", -- its component
        seconds = 2, -- between switches
    },
}

function EffectSwitch:Start()
    self.time = 0
end

function EffectSwitch:Tick(dt)
    self.time += dt
    if self.time >= self.seconds then
        self.time -= self.seconds
        local effect = ScreenEffects.get(self.effect)
        if effect then
            effect:set(self.component, "enabled", not effect:get(self.component, "enabled"))
        end
    end
end

return EffectSwitch

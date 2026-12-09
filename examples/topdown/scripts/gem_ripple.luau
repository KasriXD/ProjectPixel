-- Gem Ripple: a shock wave runs over the screen each time a gem is
-- collected. It changes a screen effect from a script
-- (docs/screen-effects.md#from-a-script).
--
-- Attach to any entity in Server Scripts. The effect is a Distortion
-- (kind "ripple") in the Screen Effects service; its amount is 0 while
-- nothing happens, so it costs nothing then.

local GemRipple = {
    properties = {
        effect = "Gem Ripple", -- the name of the Distortion in Screen Effects
        strength = 3, -- game pixels the picture moves at first
        seconds = 0.8, -- how long the ripple takes to fade
    },
}

function GemRipple:Start()
    Events.on("coin_collected", function()
        local ripple = ScreenEffects.get(self.effect)
        if not ripple then
            return
        end
        ripple:set("Distortion", "amount", self.strength)
        Tween.to(ripple, { ["Distortion.amount"] = 0 }, self.seconds, { easing = "outQuad" })
    end)
end

return GemRipple

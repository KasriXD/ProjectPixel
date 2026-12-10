-- Font Rules: puts the objective line up, so the engine's own words are
-- drawn with the game's chosen font (settings.display.uiFont).

local FontRules = {
    properties = {
        objective = "Read every size",
    },
}

function FontRules:Start()
    Game.setObjective(self.objective)
end

return FontRules

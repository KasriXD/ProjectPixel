-- Lab rules: plays the music and shows what to do next on the screen, from
-- how far right any player has got ("x:text" steps separated by ";").

local LabRules = {
    properties = {
        steps = "0:PUSH THE CRATE INTO THE SLOT",
        music = "Theme",
        hint = "Hint", -- the screen Text that shows the step
    },
}

function LabRules:Start()
    self.list = {}
    for x, text in string.gmatch(self.steps, "(%d+):([^;]+)") do
        table.insert(self.list, { x = tonumber(x), text = text })
    end
    self.shown = 0
    if self.music ~= "" then
        Sound.playMusic(self.music, 0.4)
    end
end

function LabRules:Tick(dt)
    local furthest = -math.huge
    for _, player in Players.getAll() do
        furthest = math.max(furthest, player.position.x)
    end
    local step = 0
    for i, s in self.list do
        if furthest >= s.x then
            step = i
        end
    end
    if step > self.shown then
        self.shown = step
        local hint = World.find(self.hint)
        if hint then
            hint.text = self.list[step].text
        end
    end
end

return LabRules

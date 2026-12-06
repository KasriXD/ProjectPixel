-- Waves: sends drones from the spawn pads (tag "pad") in waves, shows the
-- wave and the score, and ends the level when the last wave is cleared.

local Waves = {
    properties = {
        waves = "3,5,7", -- drones in each wave
        gap = 0.6, -- seconds between drones of a wave
        pause = 2, -- seconds between waves
        waveText = "Wave", -- the Text that shows the wave
        scoreText = "Score", -- the Text that shows the score
        music = "Theme",
    },
}

function Waves:Start()
    self.sizes = {}
    for n in string.gmatch(self.waves, "%d+") do
        table.insert(self.sizes, tonumber(n))
    end
    self.pads = World.findWithTag("pad")
    self.wave = 0
    self.toSend = 0
    self.alive = 0
    self.timer = 1.5
    self.done = false
    if self.music ~= "" then
        Sound.playMusic(self.music, 0.45)
    end
    Events.on("drone_down", function()
        self.alive -= 1
        self:show()
    end)
    self:show()
end

function Waves:show()
    local wave = World.find(self.waveText)
    if wave then
        wave.text = self.wave == 0 and "GET READY" or string.format("WAVE %d / %d", self.wave, #self.sizes)
    end
    local score = World.find(self.scoreText)
    if score then
        score.text = string.format("SCORE %d", Game.getScore())
    end
    Game.setObjective(string.format("DRONES LEFT %d", self.alive + self.toSend))
end

function Waves:Tick(dt)
    if self.done or #self.pads == 0 then
        return
    end
    self.timer -= dt
    if self.timer > 0 then
        return
    end
    if self.toSend > 0 then
        local pad = self.pads[(self.toSend % #self.pads) + 1]
        World.spawn("Drone", pad.position)
        self.toSend -= 1
        self.alive += 1
        self.timer = self.gap
        self:show()
    elseif self.alive <= 0 then
        if self.wave >= #self.sizes then
            self.done = true
            Sound.play("Complete")
            Game.completeLevel("ARENA CLEARED!")
            return
        end
        self.wave += 1
        self.toSend = self.sizes[self.wave]
        self.timer = self.pause
        self:show()
    end
end

return Waves

-- Isle rules: counts the crystals, shows how many are left, and opens the
-- portal when the last one is collected. Walking into the open portal
-- finishes the level.

local Iso = require("Iso")

local IsleRules = {
    properties = {
        portal = "Portal", -- hidden until every crystal is collected
        portalCell = Vec2(14, 7),
        counter = "Crystals", -- the screen Text
        music = "Theme",
    },
}

function IsleRules:Start()
    self.total = #World.findWithTag("crystal")
    self.found = 0
    self.open = false
    self.done = false
    if self.music ~= "" then
        Sound.playMusic(self.music, 0.45)
    end
    self:show()
    self.listener = Events.on("crystal", function()
        self.found += 1
        self:show()
        if self.found >= self.total then
            self:openPortal()
        end
    end)
end

function IsleRules:show()
    local counter = World.find(self.counter)
    if counter then
        counter.text = string.format("CRYSTALS %d / %d", self.found, self.total)
    end
end

function IsleRules:openPortal()
    self.open = true
    local portal = World.find(self.portal)
    if portal then
        for _, part in { portal, table.unpack(portal:getChildren()) } do
            part.visible = true
        end
        portal:set("Light", "enabled", true) -- it glows in the dusk
        portal.scale = Vec2(0.2, 0.2)
        Tween.to(portal, { scale = Vec2(1, 1) }, 0.6, { easing = "outBack" })
        Sound.playAt("Portal", portal.position, 1)
    end
    local counter = World.find(self.counter)
    if counter then
        counter.text = "THE PORTAL IS OPEN!"
    end
end

function IsleRules:Tick(dt)
    if not self.open or self.done then
        return
    end
    local goal = self.portalCell + Vec2(0.5, 0.5)
    for _, walker in Iso.walkers do
        if vector.magnitude(walker.at - goal) < 0.6 then
            self.done = true
            Sound.play("Complete")
            Game.completeLevel("ISLAND COMPLETE!")
            return
        end
    end
end

return IsleRules

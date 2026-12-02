-- Shop: offers something the game sells when a player touches it. Add the
-- product in Studio (Project Settings -> Store) and put its id below. The
-- engine asks the player, with the price; the game never draws the question.
-- If they buy it, this shows a thank-you on the HUD for a few seconds and
-- sends the event "bought_<product>" with the player, so other behaviours can
-- hand out what was bought (docs/store.md). In Studio, purchases are tests.
--
-- Attach to an entity with a trigger BoxCollider, for example a sign.

local Shop = {
    properties = {
        product = "item_1", -- the product's id (Project Settings -> Store)
        thanks = "Thank you!", -- shown after a purchase
        seconds = 3, -- how long the thank-you stays
    },
}

function Shop:TriggerEnter(other)
    if other:hasComponent("Player") then
        Store.prompt(other, self.product)
    end
end

function Shop:Purchased(player, product)
    if product ~= self.product then
        return
    end
    Events.emit("bought_" .. product, player)
    if self.left == nil then
        self.previous = Game.getObjective()
    end
    Game.setObjective(self.thanks)
    self.left = self.seconds
end

function Shop:Tick(dt)
    if self.left ~= nil then
        self.left -= dt
        if self.left <= 0 then
            Game.setObjective(self.previous or "")
            self.left = nil
            self.previous = nil
        end
    end
end

return Shop

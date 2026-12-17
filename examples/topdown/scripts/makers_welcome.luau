-- Makers' Welcome: greets players who are in a group, by their role, in the
-- chat, with a line more for the group's higher ranks
-- (docs/scripting.md#groups).
--
-- Attach to an item in Server Scripts. `group` is the group's number (its
-- page's address on the website ends in #group=NUMBER). In Studio and when
-- playing on this computer, players are in the project's test groups
-- (Project Settings > Groups When Testing); on the platform, in their real
-- groups.

local MakersWelcome = {
    properties = {
        group = 1, -- the group's number
        minimumRank = 50, -- this rank and above (the Testers) hear the extra line
        extra = "Your rank lets you try new parts of the garden first.",
    },
}

function MakersWelcome:PlayerJoined(player)
    local role = Groups.roleIn(player, self.group)
    if role == nil then
        return
    end
    local name = "the group"
    for _, g in Groups.of(player) do
        if g.id == self.group then
            name = g.name
        end
    end
    Chat.sendTo(player, `Welcome, {role} of {name}!`)
    if Groups.rankIn(player, self.group) >= self.minimumRank and self.extra ~= "" then
        Chat.sendTo(player, self.extra)
    end
end

return MakersWelcome

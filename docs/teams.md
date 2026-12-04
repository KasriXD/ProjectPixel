# Teams

Teams split the players into sides: red against blue, hiders and seekers,
players and referees. Each team has a **name** and a **colour**; every
player is on one team (or none).

Status: implemented in Milestone 23 (version 0.23). Verified on Linux (unit
tests, players joining a server over the loopback network, Studio driven
with the mouse and keyboard) and in CI on Windows and macOS.

## Making teams

Right-click **Teams** in the Explorer and choose *Create > Team* (or click
*New Team* on the Teams page in Properties). A new team takes the first free
colour of Red, Blue, Green, Yellow, Orange and Purple; rename it in the
Explorer and change its colour in Properties. Each team has one more setting:

- **Auto Assign** (on by default): players who join go to the auto-assign
  team with the fewest players (the first in the Explorer when it is a tie).
  Turn it off for a team only scripts put players on, such as referees.

Two teams cannot have the same name, and teams cannot go anywhere but in
Teams.

## Where each team starts

A Player entity in the World has a **Team** setting (in Properties, under
Player). In multiplayer every Player entity is a start: players spawn from
the ones whose team is their own, taking turns if there are several; a
Player entity with no team is a start for anyone (used when a team has no
start of its own). Put a red Player entity on the left and a blue one on the
right, and each team starts on its own side.

Playing alone, the Player entities are the characters themselves: a
character with a team set is on that team, and one without is put on the
auto-assign team with the fewest characters.

## Teams in scripts

| | |
|---|---|
| `player.team` | The character's team (`""` for none). Server scripts can change it: `player.team = "Blue"`. When the character next respawns, it starts at its new team's start. |
| `Teams.getAll()` | The team names, in the Explorer's order. |
| `Teams.color(team)` | A team's colour, as `"#rrggbbaa"`. |
| `Teams.players(team)` | The characters on a team. |

```lua
-- On a flag in the World (an entity with a trigger): a point for the team of
-- whoever touches it.
local Flag = {}

function Flag:Start()
    self.points = {}
    for _, team in Teams.getAll() do self.points[team] = 0 end
end

function Flag:TriggerEnter(other)
    if other.team == "" then return end
    self.points[other.team] += 1
    Events.toAllPlayers("points", other.team .. " " .. self.points[other.team])
    other:respawn()
end

return Flag
```

Teams reach every player's computer with the characters, so client scripts
read `player.team`, `Teams.players` and `Teams.color` too (for example to
colour a scoreboard on the Player Screen); only server scripts change teams.

## Limitations

- Teams are made in Studio; scripts cannot add or remove teams while the
  game runs.
- Characters are not coloured by their team by themselves: use the team's
  colour in your scripts.

Design and rationale: [ADR 0048](adr/0048-client-scripts.md).

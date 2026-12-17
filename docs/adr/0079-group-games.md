# ADR 0079: Games of groups: the group's owner owns them, a "games" permission, players' groups for scripts

- Status: Accepted
- Date: 2026-12-17

## Context

Milestone 49b is the second part of groups (ADR 0078 split Milestone 49).
Teams that make games together (a studio, a clan making its own arena)
need games that belong to the group rather than one person, published from
Studio by the people the group trusts, shown "by" the group. Game makers
also ask "is this player one of our testers?" in their scripts, the way
other platforms let games give group members ranks, doors and titles.
Groups have no money of their own (ADR 0078), and every part of the
platform (earnings, limits, bans, moderation, sales lists) is built around
a game's `owner_id`.

## Decision

- **A group's game is owned by the group's owner.** Database version 12
  adds `games.group_id` (0: nobody's group). `owner_id` stays the person
  who gets the earnings, kept equal to the group's owner: handing a group
  over, or a deleted owner's group passing on, moves its games' `owner_id`
  too. Earnings, limits, moderation, bans and the creator's sales pages
  work unchanged, and there are no group funds. Deleting a group leaves
  its games as its owner's own games.
- **A sixth permission, `games` (32).** A role with it creates games for
  the group, publishes versions, edits them, uploads pictures, reads
  versions, players' saved data and clears leaderboards: the platform
  asks `managesGame` (administrator, owner, or a role in the game's group
  with `games`) where it asked "is this the owner". Roles that had every
  permission (31) get it when the database is upgraded; new Admin roles
  have it. The owner rank always has it.
- **Only the one who gets the earnings moves a game.** A game's owner may
  give it to a group they may make games for (the group's owner then owns
  it: that is giving the earnings away, the owner's choice); only the
  group's owner (or an administrator) takes a game out. Each move is in
  the group's log (`game`, `game_out`). A move to a new owner stops the
  game's servers, which carry the old owner's name. A group can have as
  many games as a person (`maxGamesPerUser`); a person's own count no
  longer includes group games.
- **"by GROUP" everywhere.** The game JSON has `group {id, name}` (a
  hidden group is named only to those who manage the game) and `canEdit`;
  the website's cards, game pages and charts, the launcher and Studio
  show the group; the group page has a Games tab
  (`GET /api/v1/games?group=ID`); `/games/mine` includes the games of
  groups you may make games for; `/users/{you}/groups` says where
  (`mayMakeGames`) for Studio's **Publish as**.
- **Scripts read groups the server got with the saved data.** The
  platform's player-data answer for a joining player (`serverLoadData`)
  adds `groups: [{id, name, role, rank}]` (at most 100; all when the player
  shows their groups, otherwise the main group and the game's group; no
  hidden groups). The game server's `IPlayerStore::takeGroups` hands them
  to `GameSession::setPlayerGroups` as the player is added, before
  `PlayerJoined` runs. Scripts: `Groups.of`, `Groups.isIn`,
  `Groups.rankIn`, `Groups.roleIn` (authority only, pure). No network
  message changes (the groups stay on the server): protocol 21.
- **Test groups for playing without a platform.** `testGroups` in
  project.json (up to 10 `{id, name, role, rank}`, written only when set)
  is what every player is in when playing alone, in Studio, or on a
  `px-server` without a platform; Studio edits it in Project Settings
  ("Groups When Testing").

## Consequences

- Earnings to the group's owner means a group whose owner leaves the
  platform passes its games' earnings to the heir; shared group funds and
  paying makers are a later milestone's (the economy milestones).
- Groups are read once, when a player joins: a role changed during a game
  takes effect the next time they join.
- A player who hides their groups is still seen by a game in its own
  group and their main group, so a group's games always know their
  members.
- The example group owns the top-down example; its `Makers Welcome`
  script greets members by role, tested end to end with a real game
  server (`tests/test_groups.cpp`).

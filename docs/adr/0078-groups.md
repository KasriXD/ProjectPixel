# ADR 0078: Groups: members with ranked roles and five permissions, a shout, join requests, bans and a log; Milestone 49 split into 49a (the website) and 49b (games and Studio)

- Status: Accepted
- Date: 2026-12-17

## Context

Milestone 49: "(W) Groups: groups for players and creators, with members,
roles and a page." The platform already has communities (ADR 0037, 0039,
0067): a wall of posts with three fixed roles (owner, moderator, member),
join requests and bans. People also need teams: a clan, a studio that makes
games together, a club with ranks. What makes a group is who is in it and
what each person may do, more than talking (communities do that).

"For creators" means more than a page: games owned by a group, published by
its members from Studio, earnings, and games that can read a player's group
and role. That part touches publishing, the store, Studio, the game server
and scripts, and needs the website's groups first. The rule "splitting
never cuts anything" asks for parts that each stand on their own.

## Decision

- **Milestone 49 is split.** **49a** (this ADR, version 0.49.0): groups on
  the platform and the website: members, roles, the page, the shout,
  requests, bans, the log, profiles, home, search, notifications, reports.
  **49b** (version 0.49.1): games owned by groups (published from Studio
  by members whose role allows it, "by GROUP" on game pages, earnings to
  the group's owner: no group funds), a "games" permission, and scripts
  that read a player's group and role in online games (through the game
  server, with a test setting in Studio), and the launcher showing groups.
- **Roles are ranked, with five permissions.** Each group has 2 to 20
  roles; a role has a name (30 characters), a **rank** (1 to 254, unique in
  the group; the owner's role is always 255) and permission bits: `shout`
  1, `accept` 2, `members` 4 (give roles, remove, ban), `edit` 8 (the
  page), `log` 16. A new group gets Owner 255, Admin 200 (all five) and
  Member 1 (none). Ranks keep order like a ladder: people manage only
  members whose rank is below theirs and give only roles below their own;
  the owner gives any role but the owner's. Only the owner (or a website
  administrator, who counts as the owner everywhere) renames the group,
  changes roles, hands it over or deletes it; the owner cannot leave.
  New members get the **lowest** role. **Deleting a role moves its members
  to the role just below** (never up: a deleted Admin role must not make
  its members owners of anything), so the lowest role cannot be deleted.
  Handing over gives the old owner the highest role below the owner; the
  new owner must be a member and own fewer than 5 groups.
- **The shout** is one line from the group (255 characters, 5 lines),
  written by anyone whose role may `shout`, shown on the group's page and
  on members' home pages (the newest 3 of the last 30 days), hidden across
  blocks and when the shouter is banned.
- **Joining**: `open`, `approval` (requests, at most 500 waiting) or
  `closed`; bans remove and keep people out until unbanned; an account owns
  at most 5 groups and is in at most 100. Names are unique (case ignored),
  3 to 40 characters, checked against the word list like everything else.
- **The log** (`group_log`) records every change with who did it (create,
  rename, edit, join, leave, accept, decline, remove, ban, unban, role,
  owner, shout, clear_shout, role_add, role_edit, role_delete, inherit),
  newest 2000 kept per group, read by roles with `log`, 50 a page. The
  website turns entries into sentences.
- **People's pages**: a **main group** (`users.main_group`, a group you are
  in) shown under your name with your role, and `users.show_groups`: hide
  the rest (the main group still shows). `GET /users/{name}/groups` gives
  `onlyMain` then.
- **Notifications** reuse the posts' table (ADR 0067) with `group_id` and
  `detail`: `group_accepted`, `group_role` (the role's name) and
  `group_owner`; never to yourself, hidden across blocks and when the group
  is hidden.
- **Reports** reuse `content_reports` with kind `group` (keeping the name,
  description and shout as they were); **Hide the group** hides it from
  everyone but administrators (404, even for its owner); it can be shown
  again.
- **Deleted accounts** leave all groups; a group they owned goes to the
  member with the highest role (the longest-serving of them, logged as
  `inherit`), or is deleted when nobody is left.
- **The example group**: `--examples` also starts "Project Pixel Makers"
  (a shout, a Tester role with `shout`), the examples account's main group.
- Database version 11 (`migrateTo11`): `groups`, `group_roles`,
  `group_members`, `group_requests`, `group_bans`, `group_log`;
  `users.main_group`, `users.show_groups`; `notifications.group_id`,
  `notifications.detail`. Backups copy the whole database, so groups are in
  them. Account export lists your groups, requests and shouts.
- **The website**: a **Groups** page (yours, then all; search, sort, start
  one) and a group's page with **About**, **Members** (by role, a role
  filter, name search, 100 a page, a menu per member), **Requests**,
  **Roles** (the owner edits them; others read what each may do) and
  **Log** tabs; everything built with DOM calls as before, checked on four
  phones by `tools/browser/phone_test.sh`.

## Consequences

- Groups and communities are separate things with separate roles: a
  community's moderators are not a group's roles. That keeps each simple; a
  group that wants a wall of posts starts a community.
- Five permissions are few on purpose: each is a button people understand.
  More (spending, game rights) come with the features that need them (49b's
  `games`).
- Ranks make order checks one comparison, but two roles cannot share a
  rank; the owner picks free numbers (1 to 254).
- No group funds, no group chat, no group pictures beyond an emblem and a
  banner colour; nothing costs money.
- Groups are checked in emulated Chromium on four phones and on the
  desktop, like the rest of the website; not on a real phone.

# ADR 0037: The website: communities, likes, a word list and a website on your own computer

- Status: Accepted
- Date: 2026-12-01

## Context

The founder asked for "a website where you can log in and see all the
public games, with your own profile, communities, etc.", hosted on their
own PC for testing before it goes on the internet. The platform already
served a `/play` page (log in, games, friends, playing in the browser), but
only after logging in, without people's pages, communities or a way for
administrators to moderate from the browser, and it took several command
line options to run one.

Communities mean people write to each other. Before that can be opened to
strangers (who may be young), the website needs reports, removal, bans and
a first filter for the worst words.

## Decision

1. **One website, served by px-platform** at `/play` (`/` points there).
   It stays one HTML page with plain JavaScript and the same strict content
   security policy; everything from people goes in as text, never as HTML.
   Anyone can look around (games, game pages, people's pages,
   communities); playing, liking, posting, joining and friends need an
   account, and those buttons lead to logging in and back.
2. **Communities** are groups with a wall of posts (plain text, 1000
   characters), started by anyone (five per account). The starter owns it;
   owners make moderators and can hand the community over. Owners and
   moderators remove posts and remove or ban people from the community.
   People who blocked each other do not see each other's posts. Deleting an
   account removes its posts; its communities pass to the longest-serving
   moderator or member, or are deleted when nobody is left.
3. **Reports about posts and communities** go to the website's
   administrators with a copy of what was reported (the post may be gone by
   the time they look). Administrators dismiss a report, remove the post or
   hide the community, or ban the author; one decision answers every open
   report about the same thing. The existing reports about games and
   people, the ban form and the audit log move into a **Moderation** page.
4. **A word list** (`TextFilter`) refuses account names, game titles and
   descriptions, bios, community names and posts with blocked words. It
   matches whole words, word starts (`word*`) and phrases after
   normalising case, look-alike digits and signs, and spelled-out letters.
   A short list is compiled in; the data folder's `blocked-words.txt` adds
   to it and is read again when it changes. It is a first line of defence,
   not moderation.
5. **Likes** on games (one per account, counted on the game) and a **kind
   of game** filter (the package's game type) in the catalog.
6. **A website on your own computer in one double-click**: `Start website`
   in the Windows download (and `Website.cmd` in the repository) runs
   px-platform with `--first-account-admin` (a new account becomes an
   administrator while there is none) and `--examples` (a website without
   games publishes the example projects, through the normal upload check,
   with their `thumbnail.png` and the new `description` in `project.json`).
   The download carries the browser player in `web-player/`, so games play
   on the website too. CI starts the website from the unzipped download on
   Windows, and a bot plays an example through a game server it starts.
7. **Releases happen by themselves**: a push to `main` with a version that
   has no release yet makes the tag, the release and its zip.

## Consequences

- Anyone with the download has a complete website to try, including
  moderation, without typing a command.
- The database gains version 4 (likes, communities, members, bans, posts,
  content reports); older platforms are migrated when they start.
- The word list catches only what is on it and only in English, and it can
  refuse innocent words; administrators can extend it, not yet remove
  built-in entries.
- No chat, replies, pictures in posts, notifications or community
  moderators' own report queue yet: those come when the website has real
  people on it.
- `project.json` may carry a `description`; older engines refuse such a
  project (unknown key), like any other new field.

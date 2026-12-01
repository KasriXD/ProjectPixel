# ADR 0039: Website 2.0: a home page, recommendations from likes and plays, charts and community settings

- Status: Accepted
- Date: 2026-12-01

## Context

The founder asked for "a better home page with a 'hey your name', a friends
row under it with all the online friends having priority over the offline
ones, a continue row of all the games you recently played, a recommended
row based on what games you like", charts, more on people's pages and more
settings for communities, "more like Roblox and Steam".

The platform knew how many times each game was joined, but not who played
what or when, so it could neither show "Continue" nor rank what is popular
this week. It runs on one computer with SQLite (ADR 0021), often with a
handful of people.

## Decision

1. **Plays are recorded when a join ticket is issued** (the website and the
   apps both join that way): `play_history` keeps, per person and game, the
   first and last time and how many times; `game_days` counts plays per
   game per UTC day. Nothing else is tracked (not how long anyone plays).
2. **Home is one request**, `GET /home`: the person, their Pixels, friends
   (playing, then online, then offline; by name), Continue and Recommended.
3. **Recommendations are worked out per request in SQL and C++**, from data
   the platform has anyway: for each public game the person did not make,
   play or like, a score of 3 per person who liked one of the same games
   ("people who liked this also liked"), 1 per person who played one of
   the same games, 2 per friend who likes it, up to 1.5 for being of the
   kinds they like and play, and a little for plays and likes overall. The
   biggest reason is shown with the game. The 500 most played games are
   considered.
4. **Charts** are queries: trending (plays in the last 7 days from
   `game_days`), playing now (the game servers' counts), most played, most
   liked and new; each up to 50, for all games or one kind.
5. **Profiles** gain a status (60 characters, through the word list), a
   banner colour, up to 6 favourite games, numbers, liked games and friends.
   People choose whether others see their liked games and friends.
6. **Communities** gain who can join (anyone, people the owner and
   moderators accept after they ask, nobody new), who can post (members,
   or only the owner and moderators), rules, a banner, the game they are
   about (shown on the game's page) and one pinned post.
7. **Members start on Home** after logging in; visitors still start on
   Games. "You" moves from the menu to the name at the top right.

## Alternatives considered

- **A recommendation model or an outside service**: better with many
  people, but nothing to learn from on a website with ten accounts, a
  dependency to run, and players' data leaving the platform.
- **Precomputed recommendations**: faster for big websites, but more
  moving parts; per-request queries take milliseconds at this size and can
  be cached later.
- **Counting plays from game servers (time played)**: more accurate
  "popular", but game servers report players, not sessions per account, and
  a join already says someone wanted to play.

## Consequences

- The database gains version 6 (`play_history`, `game_days`, profile
  columns, community settings, `community_requests`); older platforms are
  migrated when they start. Deleting an account deletes its play history;
  the data download includes it and the profile settings.
- With few people, recommendations are mostly "popular here" and charts
  are short; both get better as people play and like games.
- Trending counts joins, so joining many times in a day counts many times.
  Rate limits on joining (30 a minute) keep this small; a cap per person
  per day can come if it matters.
- Scores in recommendations are hand-picked weights; they are easy to
  change and tested by their order, not their values.

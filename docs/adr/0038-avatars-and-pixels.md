# ADR 0038: Avatars drawn in code, looks as text, and Pixels as a ledger of test money

- Status: Accepted
- Date: 2026-12-01

## Context

The founder asked for "your own 2D avatar that games that need avatars can
use in game, where you can upgrade your looks and outfit via a catalog",
and a currency like Robux that players spend in the catalog (and later in
games) and that creators can one day cash out. Buying the currency with
real money and cashing out were explicitly left for the launch.

An avatar has to look the same on the website (JavaScript, a canvas), in
the player and Studio (C++, SDL textures), in the browser player
(WebAssembly) and for every other player in a multiplayer game. Games are
pixel art at 320 x 180, so a figure must be small; the founder chose
24 x 32 pixels. Items need art, and there is no artist yet.

A currency, even a pretend one, must never be created or lost by a bug:
when it becomes real money, its history has to add up.

## Decision

1. **Art drawn by a program.** `tools/make_avatar_items.py` draws every
   skin and item from a small skeleton for each view, pose and frame, and
   writes one atlas (`engine/avatar/data/atlas.png`) and `catalog.json`.
   Each item is a sheet of 7 rows x 4 frames of 24 x 32: side view
   (standing 2, walking 4, jumping, falling), front and back views
   (standing 2, walking 4). Sleeves and near arms are a second "front"
   sheet drawn after everything else. Both files are compiled into the
   engine (the new `avatar` module) and served by the website.
2. **A look is text**: `s<skin>;item;item...`, at most one item per kind,
   at most 400 characters. `normalizeLook` drops unknown items and keeps
   one per kind, so an old engine shows what it knows. The engine and the
   website put a sheet together the same way (a fixed order of kinds, then
   a 1-pixel dark outline around the figure).
3. **An `Avatar` component** draws an entity as an avatar. It chooses its
   pose (standing, walking, jumping, falling) and facing from how the
   entity moves, so creators need no animation clips. With `playerLook`
   (the default) a player's character wears that player's look. The
   renderer keeps one texture per look (`AvatarTextures`, the 96 most
   recent).
4. **Looks travel with the player**: the platform puts the account's look
   in the join ticket (`pxct2`, signed with the rest), and a local client
   sends it in its hello message (protocol 5). The server applies it to the
   player's character, and replication sends it to everyone like any other
   field. The player app and Studio remember the logged-in account's look
   for playing offline.
5. **Pixels are a ledger.** Every change is a row in `pixel_transactions`
   (amount, balance after, kind, detail, item, who did it), written in the
   same database transaction as the new balance on the account, under the
   service's database lock. A change that would go below 0 is refused, so
   two purchases at the same moment cannot both spend the same Pixels.
   Kinds: `welcome`, `daily`, `purchase`, `gift`, `taken`.
6. **Pixels come only from the website for now**: a daily reward (50 per
   UTC day), administrators (with an audit entry) and, if a website turns
   it on, a welcome gift for new accounts. Both amounts are options; the
   welcome gift is 0 by default (0.13.1: the founder preferred Pixels to be
   earned rather than given at the door).
   Items are bought from the catalog and owned forever (`owned_items`);
   some starter items are free and owned by everyone. The platform checks
   that a saved look uses only owned items.

## Alternatives considered

- **Hand-drawn items or a downloaded pack**: better-looking, but no artist
  yet and licences to track; code-drawn art can be redrawn in one run when
  the style changes, and new items cost a few lines.
- **Separate sprites per item, layered at draw time**: no texture per look,
  but nine draws per character each frame and the outline would need a
  shader; one texture per look is cheap at 96 x 224 pixels.
- **Avatars as images uploaded by players**: anything could be uploaded
  and every one would need moderation.
- **A balance column without a ledger**: simpler, but nothing to check it
  against and no history for players, support or later accounting.
- **3D or bigger avatars**: do not fit the engine's pixel-art games.

## Consequences

- Every account has an avatar and a wallet; games can show players as
  themselves without any art of their own.
- The database gains version 5 (`users.pixels`, `avatar_look`,
  `daily_claimed`, `pixel_transactions`, `owned_items`); older platforms
  are migrated when they start. Deleting an account deletes its ledger and
  items; the data download includes them.
- The protocol is version 5 and tokens `pxct2`; older players cannot join
  newer servers (as with every protocol change), `pxct1` tokens are still
  accepted.
- Real money needs more before it is switched on: a payment provider,
  receipts, refunds, fraud checks, creators' earnings held before cashing
  out, and the law in each country. The ledger is the base for that.
- Scripts cannot read or change avatars yet; creators cannot make items.

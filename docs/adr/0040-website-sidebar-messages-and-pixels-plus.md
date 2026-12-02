# ADR 0040: Website 3.0: a sidebar, search in four places, messages between friends, and Pixels+ in test mode

- Status: Accepted
- Date: 2026-12-02

## Context

The founder asked for "the list of things on the left like Roblox does", a
search box that "opens a new frame where you can click what category you
want to search in", messages, and "our own version of Roblox Plus, with 3
tiers that all give different amounts of Pixels". They also asked that
people see no purchase history on the Pixels page, only ways to get Pixels,
the daily reward and a tip about Pixels+.

Real money is still for the launch (ADR 0038), so packs and the membership
have to be tryable without payments, and messages are the first place
where people write to each other privately, which needs the same care as
communities (ADR 0037).

## Decision

1. **A sidebar** for the person's own pages (Home, Profile, Messages,
   Friends, Avatar, Inventory, Communities, Pixels+, Settings, Moderation)
   and a slimmer top bar (Charts, Games, Catalog, Pixels, search, balance).
   Under 64rem the sidebar is a drawer behind a menu button, hidden from
   the keyboard when closed; the button shows the sum of the sidebar's
   counts.
2. **Search** offers Games, People, the Catalog and Communities as soon as
   something is typed; a results page has a tab for each and uses the
   existing lists (no new search index).
3. **Messages** are between friends only, and the receiver can say nobody
   may message them. Never between people who blocked each other; their
   conversation is hidden. Text goes through the word list (1000
   characters, 20 lines), a rate limit applies, and the receiver can report
   a message: it joins the content reports with a copy, and administrators
   remove it or ban its author. Messages arrive with the page's 15-second
   check, not pushed. Deleting an account deletes its messages both ways;
   the data download has them.
4. **Pixels+** has three tiers (450, 1000 and 2200 Pixels every 30 days;
   +10, +25 and +50 on the daily reward; a badge). A period's Pixels are
   given once: when joining, then lazily when the period has ended and the
   person is seen again (no back pay for months away). Leaving and joining
   again, or switching down and up, gives nothing more in the same period;
   moving up gives the difference. Everything goes through the ledger.
5. **Pixel packs** (400 to 10000) and Pixels+ are free in a **test store**,
   on by default; `--no-test-store` turns it off and the website says they
   come at the launch.
6. **The Pixels page shows no history**; administrators look up anyone's
   balance and last 50 changes on the Moderation page. The API keeps the
   history in `/me/pixels` (and the data download), as it is the person's
   own data.

## Alternatives considered

- **Messages to anyone**: easier to start talking, but strangers writing
  to children is the main risk of a social website; friends-only can be
  relaxed later with care.
- **Pushing messages over a WebSocket**: instant, but another connection
  to keep; 15 seconds is fine to start with.
- **A real subscription now**: needs a payment provider, receipts,
  renewals and refunds; test mode lets the founder try the whole flow now.
- **Renewing Pixels+ with a timer**: exact dates, but more moving parts;
  renewing when the person next appears gives the same Pixels.

## Consequences

- The database gains version 7 (`messages`, `message_policy`, the Pixels+
  columns); older platforms are migrated when they start.
- A public website must run with `--no-test-store`, or anyone can make
  Pixels for free.
- Messages are stored as written; administrators see only reported ones,
  through the report's copy.
- When payments come, packs and Pixels+ swap the test store for a payment
  step; the ledger and the rules about periods stay.

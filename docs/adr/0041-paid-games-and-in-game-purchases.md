# ADR 0041: Paid games and things sold in games, for Pixels, with the engine asking

- Status: Accepted
- Date: 2026-12-02

## Context

The founder's next milestone was "paid games and in-game purchases with
Pixels". Pixels are still test money (ADR 0038, ADR 0040): nobody pays
real money and creators cannot cash out until the launch, but the whole
flow (prices, buying, the creator's share, what people own) should work
now so that only the payment provider is missing at the launch.

Buying inside a game is the risky part. A game is untrusted code from any
creator; if it could draw its own "Buy" button or decide prices at run
time, it could trick players, especially children, into spending.

## Decision

1. **Products are declared, not invented at run time.** A project lists up
   to 50 products in `project.json` (`id`, `name`, `description`, `price`
   1-1,000,000, `kind`: `pass` or `consumable`). The platform stores them
   with each published version and charges **the published version's
   price**, never a number from a game server.
2. **The engine asks, not the game.** Scripts call `Store.prompt(player,
   id)`; the program running the game (px-player, the browser player,
   Studio) draws the question with the name, description and price, and
   only the player's own answer counts (`StoreAnswer` is accepted only for
   that player's open question). One open question per player, at most 16
   new ones per tick. Playing alone, the game pauses while it is open.
3. **Purchases go through an `IStore`.** `MemoryStore` makes **test
   purchases** (Studio, playing alone, tests: nothing charged, the
   question says so). `online::PlatformStore` on a platform game server
   asks the platform on a worker thread; scripts hear `Purchased(player,
   product)` on a later tick once it is charged. A player's passes are
   fetched while their saved data loads, so `Store.owns` is right from
   `PlayerJoined` on.
4. **Paid games** have a price (0-100,000) set by the creator on the
   website; joining a paid game or a friend in it needs `game_access`
   (`402 buy_first`). Passes can be bought on the game's page too;
   consumables only in the game.
5. **One ledger.** A sale is one database transaction: the buyer's ledger
   row (`game`, `pass`, `product`), the creator's `sale` row with
   `floor(price x creatorShare / 100)` (70% by default, `--creator-share`),
   a row in `sales`, and `game_access` or `game_passes`. Creators get their
   own things free and it is not a sale. Database version 8.
6. **Creations** shows a creator their games, prices, copies and things
   sold, earnings and the latest sales. Account deletion removes what an
   account bought and keeps creators' sales without the buyer.

## Alternatives considered

- **Games draw their own shop UI and call "buy"**: nicer looking, but a
  game could disguise a purchase or loop prompts; the engine's question is
  the safety line, as in Roblox's MarketplaceService prompts.
- **Prices from the game server**: simpler, but a modified or buggy server
  could charge anything.
- **Charging synchronously inside the tick**: easier scripts, but an HTTP
  call would stall the server; outcomes arrive on a later tick instead.
- **Refunds and gifting now**: needed eventually; they wait for real money
  and support tooling.

## Consequences

- Network protocol 6 (`StorePrompt`, `StoreAnswer`, `StoreResult`): older
  players get the usual "update" rejection.
- At the launch, only buying Pixels and cashing them out need a payment
  provider; prices, sales and shares already work.
- Creators cannot change prices without publishing again, and cannot take
  a pass back.

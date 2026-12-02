# The store: paid games and things sold in games

Creators can sell their games and things inside them for **Pixels**, the
website's currency ([avatars.md](avatars.md#pixels)). A creator gets
**70%** of every sale (a website can change this with `--creator-share`).
Design: [ADR 0041](adr/0041-paid-games-and-in-game-purchases.md).

> **Pixels are still test money.** Players get them free (the daily reward,
> Pixel packs and Pixels+ in test mode). What creators earn shows on their
> **Creations** page; cashing Pixels out for real money comes at the launch.

**Status:** implemented. Unit tests cover products in `project.json`, the
script API, the question over the network and in a session, and the
platform's API; a test with real game server processes buys a thing inside
a game and checks both balances; the website's browser test sets a price,
buys the game from its card and opens Creations, at computer and phone
sizes.

## Three ways to sell

| | Bought | Kept | Where |
|---|---|---|---|
| **A paid game** | once | forever | the game's page on the website |
| **A pass** | once | forever | the game's page, or inside the game |
| **A consumable** | again and again | the game decides (for example coins in saved data) | inside the game |

People who have not bought a paid game cannot play it or join friends in
it. A game's creator always plays it and has all its passes, for free.

## For creators

### A price for the game

On the website, open your game's page, click **Edit** and set **Price in
Pixels** (0 is free, at most 100,000). People see the price on the game's
card and page and a **Buy** button instead of **Play**. People who bought
it keep it, even if you change the price or make it free later.

### Things to sell inside the game

In Studio, open **Project > Project Settings** and scroll to **Store**.
**+ product** adds one:

| Field | |
|---|---|
| **Id** | what scripts use: 1-32 of `a-z`, `0-9`, `_`; unique |
| **Name** | shown to players, up to 40 characters |
| **Pixels** | the price, 1 to 1,000,000 |
| **Kind** | **Pass** (bought once, kept) or **Consumable** (bought again and again) |
| description | the line under the name, up to 200 characters |

Up to 50 products. They are saved in `project.json`
([project-format.md](project-format.md)):

```json
"products": [
  { "id": "vip", "name": "VIP", "description": "A golden name", "price": 100, "kind": "pass" },
  { "id": "gems", "name": "50 gems", "price": 25, "kind": "consumable" }
]
```

Prices are those of the **published version** the player is playing: a new
price applies when you publish again.

### Selling with scripts

The quickest way is the **Shop Sign** in the Toolbox (**Goals**): put it in
the level and set its **product** to the product's id. A player who walks
into it is asked whether to buy; after a purchase it shows a thank-you and
sends the event `bought_<id>` with the player. Or write it yourself
([scripting-api.md](scripting-api.md#store)):

```lua
local Shop = {}

function Shop:TriggerEnter(other)
    if other:hasComponent("Player") then
        Store.prompt(other, "gems")   -- the engine asks; returns false if nothing is asked
    end
end

-- Every behaviour hears this after a purchase: give them what they bought.
function Shop:Purchased(player, product)
    if product == "gems" then
        Data.increment(player, "gems", 50)
    end
end

function Shop:PlayerJoined(player)
    if Store.owns(player, "vip") then   -- a pass, bought here or on the website
        Sound.playFor(player, "fanfare")
    end
end

return Shop
```

- `Store.prompt(player, id)` asks one player about one product. The
  **engine draws the question** (name, description, price), never the
  game, so a game cannot trick people into buying. A player is asked one
  thing at a time; asking about a pass they have does nothing.
- `Purchased(player, product)` runs on every behaviour once the platform
  has charged them. Give consumables there (for example in saved data,
  [saved-data.md](saved-data.md)), because a consumable is not "owned".
- `Store.owns(player, id)` is true for passes they have.
  `Store.price(id)` is the price.
- These work where scripts have authority: playing alone, and on the
  server in multiplayer.

### Trying it

In Studio's **Play** and when playing alone in px-player, purchases are
**tests**: the question says so, nothing is charged and nothing is kept
after you stop. Online, on a game server the website started, the
website charges the player.

### Creations

**Creations** in the website's sidebar shows your games with their price,
how many copies and things each sold and what it earned, and the latest
sales (who bought what, and what you got). Your share arrives as Pixels
at once; your Pixels page history shows each one as **Sold**.

## For players

- **Buying a game:** its page shows **Buy for N Pixels**. You are asked
  once more, with what you will have left. Then **Play** appears and the
  game is yours.
- **Passes** are listed under **Store** on the game's page; buy them there
  or in the game. Other things are bought in the game.
- **In a game**, the question shows the thing, its price and Buy / No
  thanks. Keys: Left/Right or Tab to choose, Enter or Space to confirm, Y
  or N, Esc for no; a gamepad, a click or a tap work too. Playing alone,
  the game waits while you decide. A message says how it ended ("You
  bought Gems.", or why not, for example "You need 30 more Pixels").
- Your Pixels history shows **Bought a game**, **Bought a pass** and
  **Bought in a game**. Deleting your account removes what you bought;
  the data download lists it.

## For developers: the HTTP API

| Request | Does |
|---|---|
| `GET /api/v1/games/{id}` | also `price`, `owned` (free, yours or bought) and `products` (each `id`, `name`, `description`, `price`, `kind`, `owned`) from the latest version. Game lists carry `price` and `owned` too |
| `PATCH /api/v1/games/{id}` | also `price` (0-100000), by the creator |
| `POST /api/v1/games/{id}/buy` | buy a paid game: `{paid, balance, free}`; `402 not_enough_pixels` ("You need N more Pixels"), `409` when you have it |
| `POST /api/v1/games/{id}/products/{product}/buy` | buy a pass (consumables: `409 in_game_only`; a paid game not bought: `402 buy_first`) |
| `POST /api/v1/games/{id}/join`, `POST /api/v1/friends/{name}/join` | `402 buy_first` for a paid game not bought (administrators may play to moderate) |
| `GET /api/v1/me/creations` | your games (`price`, `sales`, `copies`, `items`, `earned`, `products`), the `recent` sales (`buyer`, `name`, `kind`, `price`, `earned`), totals and the creator `share` |
| `GET /api/v1/server/store/{userId}` | game servers: the passes a player on this server has (the creator: all) |
| `POST /api/v1/server/store/{userId}` `{product}` | game servers: the player said yes; charges the price of the version the server runs |
| `GET /api/v1/platform` | also `creatorShare` |

Every change of Pixels is one row in the ledger, written in one database
transaction with the sale: the buyer's `game`, `pass` or `product` row, the
creator's `sale` row, and a row in `sales`. Nothing is sold twice, and no
balance goes below zero.

The network protocol (version 6) carries the question (`StorePrompt`), the
answer (`StoreAnswer`, only for the player's own open question) and the
result (`StoreResult`).

## Limitations

- No real money yet: buying Pixels and cashing out come at the launch.
- No refunds, gifts of games, sales or discounts, or bundles.
- Prices are fixed per published version; a game cannot set a price at
  run time.
- Passes cannot be taken back by the creator, and products cannot be
  removed from people who bought them.

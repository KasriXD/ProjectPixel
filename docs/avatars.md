# Avatars and Pixels

Everyone on the website has a **2D avatar**: a little 24 x 32 pixel person
you dress from the **Catalog**. Games can show each player as their own
avatar. Outfits cost **Pixels**, the website's currency.

> **Pixels are test money.** Nobody can buy Pixels with real money yet, and
> they cannot be cashed out. You get them for free: the daily reward,
> **Pixel packs** and **Pixels+**, which are free in **test mode**, and gifts
> from the website's administrator. Pixels also buy **paid games** and
> things inside games, and creators get 70% of those sales
> ([store.md](store.md)). Paying for packs and Pixels+, and cashing
> creators' Pixels out, come when Project Pixel launches.

## For players

### Pixels

- A new account starts with **0 Pixels** (a website can choose to give new
  accounts some, below).
- Click **Pixels** (or your Pixels number) at the top: your balance,
  your **daily reward** (50 Pixels, once a day; a new day starts at
  midnight UTC) and the **Pixel packs**: 400, 800, 1,700, 4,500 or 10,000
  Pixels. In test mode they are free (**Get it free**); at the launch they
  will cost money.
- **Pixels+** (in the sidebar) is a membership with three plans:

  | Plan | Pixels every 30 days | Daily reward |
  |---|---|---|
  | Pixels+ Basic | 450 | 60 |
  | Pixels+ | 1,000 | 75 |
  | Pixels+ Premium | 2,200 | 100 |

  Every plan puts a **+** badge next to your name. You get the month's
  Pixels when you join and every 30 days after. Leaving keeps what you got;
  joining again in the same month gives nothing more; moving up to a
  bigger plan gives the difference. In test mode Pixels+ is free.
- Your **Inventory** (in the sidebar) shows everything you have to wear.

### The Catalog

**Catalog** in the website's menu shows every item: faces, hair, hats,
glasses, things around the neck, things on the back, shirts, pants and
shoes (95 items). Search, sort by price or name, or pick one kind.

Click an item to see it on your avatar, then **Buy** it. A few basic items
(a smile, two hairstyles, a blue T-shirt, jeans, white sneakers) are free
and already yours.

### Your avatar

**Avatar** in the menu (or **Change your avatar** on the **You** page)
opens the editor:

- pick a **skin colour** (10) and, for each kind, one of the items you own
  (or none, except for the face);
- **Turn** and **Walk** show it from every side and moving;
- **Save** keeps it; **Undo** goes back to what you had.

Your avatar shows on your page, and in every game that uses avatars.

### In games

When you play in the **player app** (Play online) or in the browser, games
with avatar characters show you as **your own avatar**, and other players
as theirs. The player app remembers your avatar from when you last logged
in, so offline games use it too. In **Studio**, **Play** uses the avatar of
the account you logged into under **Platform**.

## For creators

### An avatar character

The quickest way: in Studio's **Toolbox**, drag **Avatar Hero** into the
scene (a platformer or a top-down one). It is a player character drawn as
an avatar: whoever plays sees their own.

To turn any character into one, give it an **Avatar** component (in
**Rendering**) instead of a Sprite:

| Field | What it does |
|---|---|
| **Look** | the avatar shown when there is no player's own (empty: the default look) |
| **Player Look** | on: a player's character wears that player's avatar |
| **Offset** | where the middle of the figure is, from the entity's position |
| **Facing** | right, left, down (towards you) or up; moving turns it |
| **Layer**, **Visible** | like a Sprite |

The figure is 24 x 32 pixels. Give the character a collider that fits:
about 10 x 26 in a platformer, or 10 x 8 at its feet (offset 0, 11) in a
top-down game, like the Avatar Heroes in the Toolbox.

The avatar **animates by itself**: it stands, walks, jumps and falls (side
view) and walks up, down and sideways (top-down), from how the entity
moves. You do not need clips or an Animator.

An Avatar with **Player Look** that is not a player's character (a shop
keeper, say) shows its **Look**. Write a look by hand like this:

```
s2;face_smile;hair_short_brown;shirt_tee_blue;pants_jeans_blue;shoes_sneakers_white
```

`s2` is the skin colour (0 to 9), then one item id per kind; the ids are in
the website's Catalog (`/play/avatar/catalog.json`). Unknown items are left
out.

### Multiplayer

Each player's look travels with them: in the ticket the website gives when
they join an online game, or in their hello message on a local server.
Everyone sees everyone's avatar. A server keeps a player's look when the
level restarts.

## For website owners

- **Give or take Pixels**: on the **Moderation** page, under **Give or take
  Pixels**, type a name, an amount (a negative number takes them away, but
  never below 0) and why, and click **Give**. It appears in their wallet
  and in what moderators did.
- **See someone's Pixels**: **Moderation > See an account's Pixels** shows
  their balance, Pixels+ and last 50 changes.
- **Test mode**: Pixel packs and Pixels+ are free unless px-platform runs
  with `--no-test-store`; then the website says they come at the launch.
  Turn test mode off on a website open to strangers.
- **Change the gifts**: `px-platform --welcome-pixels 0 --daily-pixels 50`
  are the defaults; `--welcome-pixels 500` gives every new account 500, and
  `--daily-pixels 0` turns the daily reward off.
- Deleting an account deletes its Pixels and items; **Download your data**
  includes them.

## For developers: the HTTP API

| Request | Does |
|---|---|
| `GET /api/v1/me/pixels` | `balance`, `daily` (with the Pixels+ bonus), `canClaimDaily`, `nextDaily`, `plus`, `store` and the last `transactions` (the website does not show them) |
| `POST /api/v1/me/pixels/daily` | claim the daily reward (`409` if already claimed today) |
| `GET /api/v1/catalog` | `items` (with `owned` when logged in), `skins`, `slots`, the `default` look, `currency` and your `balance` |
| `POST /api/v1/catalog/{id}/buy` | buy an item: `409` if you own it, `402` if you do not have enough Pixels |
| `GET` / `PUT /api/v1/me/avatar` `{look}` | your look and items; `PUT` refuses unknown items (`400`) and items you do not own (`403`) |
| `GET /api/v1/users/{name}/avatar` | someone's look |
| `POST /api/v1/admin/users/{name}/pixels` `{amount, note}` | administrators: give or take Pixels |
| `GET /api/v1/admin/users/{name}/pixels` | administrators: someone's balance, Pixels+ and last 50 changes |
| `GET /api/v1/me/plus` | your Pixels+ (`tier`, `name`, `until`), the `tiers` and the `store` (`test` or `closed`) |
| `POST /api/v1/me/plus` `{tier}`, `DELETE /api/v1/me/plus` | join or change plan (1-3), leave; answers like `/me/pixels` without the history |
| `GET /api/v1/pixel-packs`, `POST /api/v1/pixel-packs/{id}/buy` | the packs; get one (test mode only, else `403 store_closed`) |
| `GET /play/avatar/atlas.png`, `/play/avatar/catalog.json` | the art and the catalog the website draws with |

Every change of Pixels is a row in a ledger (`pixel_transactions`) with the
balance after it, written in the same database transaction as the change;
a balance can never go below 0.

## How the art is made

`tools/make_avatar_items.py` draws every item in code (no hand-drawn files)
and writes `engine/avatar/data/atlas.png` and `catalog.json`, which are
compiled into the engine and served by the website. Each item is a sheet of
7 rows x 4 frames: side view (standing, walking, jumping and falling), front
view and back view. The engine and the website put a look together the same
way: the items in a fixed order, then a dark 1-pixel outline.

## Limitations

- Pixels are test money: packs and Pixels+ are free in test mode; no
  real payments, cashing out, paying creators, paid games or in-game
  purchases yet (a later milestone).
- Items come only from the built-in catalog; creators cannot upload their
  own yet.
- Scripts cannot read or change an avatar yet.
- Avatars are 2D, 24 x 32, one size. Top-down avatars have no diagonal
  views.

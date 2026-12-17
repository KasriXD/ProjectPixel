# The website

Project Pixel comes with a **website**: the games people made, with a page
for each game, a page for each person, **communities** where people talk,
and a **Moderation** page for the person who runs it. You can run it on your
own computer to try everything, and later put it on the internet.

It runs in your web browser, like any website, but it lives on your
computer: nothing goes to the internet unless you put it there.

## Start it

1. In the Project Pixel folder, double-click **Start website**.
2. A black window asks whether phones and other computers on your Wi-Fi may
   open it. Just press **Enter** for "only this computer", or type **y**
   and press Enter to share it on your Wi-Fi.
3. Your web browser opens the website a moment later, at
   **<http://127.0.0.1:8730/play>** (`http://localhost:8730/play` works too).

**Keep the black window open** while you use the website. Close it to stop
the website. Everything on it is kept for next time, in
`%LOCALAPPDATA%\Project Pixel\website` (on Linux and Macs: the folder you
give with `--data`).

The first time, the website already has the two example games on it, put
there by an account called `Pixel_Examples`.

![The website's Games page: the two examples with their pictures and likes](images/website-games.png)

### Your account: the administrator

Click **Log in**, type a name and a password and click **Create account**.
**The first account made on a new website is its administrator**: you. You
can then:

- see the **Moderation** page, where reports from other people arrive;
- remove posts, hide games and communities, and ban accounts.

Every account after that is a normal account. Make a second one (in another
browser, or a private window) to see the website the way other people do.

### On other devices

If you typed **y** when starting it, the black window shows an address like
`http://192.168.1.23:8730`. Open that on a phone or another computer on the
same Wi-Fi. If Windows asks whether **px-platform** may use the network,
allow it.

## What is on it

At the top: the website's name and **Charts**, **Games**, **Catalog** and
**Pixels** on the left, the **search box** in the middle, and on the right
your Pixels and your **account**: your portrait and name, which open a small
menu with **Profile**, **Avatar**, **Settings** and **Log out** (Log in when
you are not). On a narrow window the account shows only your portrait. On
the left, the **sidebar** with your pages: your
name, Home, Profile, Messages, Notifications, Friends, Avatar, Inventory,
Communities, Groups, Creations, Pixels+, Settings (and Moderation for
administrators), and **Log out** at
the bottom. On a phone (or a narrow window) the sidebar opens from the
**☰** button; a number on it says how many new messages, friend requests
and reports are waiting. Pages use the whole width beside the sidebar; the
search box stays in the very middle of the top bar whenever the bar has room
for it.

**Search**: type in the box at the top and pick where to look: **Games**,
**People**, the **Catalog**, **Communities** or **Groups** (Enter looks in Games; the
arrow keys choose). The results page has a tab for each, so one search can
look everywhere.

| Page | What you find |
|---|---|
| **Home** | when you are logged in: hello, your friends (playing first), games to continue, games recommended for you ([below](#home-and-charts)) |
| **Charts** | Trending, Playing now, Most played, Most liked and New, for all games or one kind |
| **Games** | every published game with its picture. Pick a kind (**Platformers**, **Top-down**), search, and sort by **Popular**, **New**, **Most liked** or **Playing now** |
| A game's page | its picture, description, who made it, plays, **likes** (the heart), its running **Servers** (with your friends on them; **Join** picks one), leaderboards, **Play** (or **Buy** for a paid game), the passes it sells (**Store**), and **Report** if something is wrong. Its maker can **Edit** the title, description and price ([store.md](store.md)) |
| A person's page | their avatar and portrait, their main group, bio, games, communities and groups, with **Add friend**, **Block** and **Report** |
| **Communities** | walls of posts for people who like the same games ([below](#communities)) |
| **Groups** | teams of players and makers, with members, roles and a shout ([below](#groups)) |
| **Catalog** | outfits for your avatar, bought with Pixels ([avatars.md](avatars.md)) |
| **Avatar** | dress your 2D avatar with what you own |
| **Pixels** | your balance, the daily reward, **Pixel packs** and a tip about Pixels+ ([avatars.md](avatars.md#pixels)) |
| **Pixels+** | the membership: three plans with Pixels every month ([avatars.md](avatars.md#pixels)) |
| **Inventory** | everything you have to wear, by kind |
| **Creations** | your games with their prices, what they sold and what you earned ([store.md](store.md#creations)) |
| **Messages** | conversations with your friends ([below](#messages)) |
| **Friends** | your friends, who is playing what, friend requests, **Message** |
| **Settings** | your status, banner, favourite games, what your page shows (your main group too), who may message you, portrait, bio, who may join your games, email, password, your data, deleting your account |
| **Moderation** | for administrators: reports, banning, and what moderators did |

Anyone can look around without an account. Playing, liking, posting,
joining communities and groups, and adding friends need one.

### Playing

**Play** on a game's page plays it in the browser when the website has the
browser player (the Windows download has it in the `web-player` folder). The game fills a
16:9 box as big as the page allows (black bars only for a game of another
shape); **Full screen** fills the screen, and leaving it gives the same box
back. In the browser a game fills its box even if it asks for whole-number
scaling (choose *Pixel perfect* in the game's settings for that). To stop, press **Esc** and
choose **Leave the game**: you are back on the game's page. **Join** next
to a server under **Servers** plays on that one (where your friends are,
say) instead of any with room. Or play it in the app: open **px-player**
(or the app on a phone), choose **Play online**, type the website's address
(`http://127.0.0.1:8730`, or the address the black window shows on other
devices) and log in with the same account.

### Your games on the website

In Studio, open **Platform > Publish, Play and Log In...**, log in with the
website's address (`http://127.0.0.1:8730`), and click **Create Game and
Publish** on the **Publish** tab. **Open on the Website** shows its page.

- The **description** comes from **Project > Project Settings >
  Description**; you can change it on the game's page later.
- The **picture** is `thumbnail.png` in the project folder if you put one
  there (320 x 180 pixels looks best), otherwise what the game's camera shows
  in the open scene.
- To **sell** the game, set a price under **Edit** on its page; to sell
  things inside it, see [store.md](store.md).

## Home and charts

When you are logged in, the website opens on **Home**:

- **Hey, your name!** with your avatar, and a button for your daily Pixels
  when you have not claimed them yet.
- **Friends**: everyone you are friends with, with their avatar. Those
  **playing** come first (a blue ring and the game's name, with **Join**
  if you may), then those **online** (a green ring), then the rest.
- **Continue**: the games you played lately, newest first, with **Play**.
- **Recommended for you**: games you have not played, each saying why:
  - *liked by people who like what you like*: people who liked a game you
    like also liked this one;
  - *a friend of yours likes it*;
  - *played by people who play what you play*;
  - *more platformers* (or top-down games): the kind you play most;
  - *popular here*, when there is nothing else to go on.

  Nothing is sent anywhere to work this out: the website looks at the likes
  and plays it already has, each time you open Home.

**Charts** shows the games in order, for all games or one kind:

| Chart | Order |
|---|---|
| **Trending** | played the most in the last 7 days |
| **Playing now** | the most people in its game servers right now |
| **Most played** | the most plays of all time |
| **Most liked** | the most hearts |
| **New** | published most recently |

**See all** shows the top 50 of one chart.

## Your page

Everyone has a page: click a name anywhere. It shows their avatar on a
coloured **banner**, their **status** (a short line, such as *Making a
speedrun game*), their **main group** (with their role in it), how many
friends, games, plays of their games, likes, communities and groups they
have, their **favourite games**, their games, the games they **like**,
their **friends**, their communities and their groups.

Change yours on **Settings** (in the sidebar):

- **Status**: up to 60 characters.
- **Banner**: one of 8 colours.
- **Favourite games**: up to 6, from your games, games you like and games
  you played; the arrow moves one up.
- **On your page**: whether others see the games you like, your friends
  and all your groups (you always see them on your own page).
- **Main group**: one of your groups, shown under your name with your role
  (even when you do not show the rest). **Make it my main group** on a
  group's page does the same.

## Messages

You can send messages to your **friends**: **Messages** in the sidebar, or
**Message** on a friend's page or in your friends list.

- The left side lists your conversations, newest first, with how many you
  have not read; the sidebar's **Messages** shows the total.
- Enter sends; Shift+Enter starts a new line. Up to 1000 characters.
- **Report…** next to a message sends it to the website's administrators.
- In **Settings**, **Who can send you messages** is **Friends** (the
  default) or **Nobody**.
- People who blocked each other cannot message each other, and their
  conversation disappears. Words on the word list are refused.

## Communities

A community is a group with a wall of posts: for a game, a kind of game,
speedrunning, pixel art, anything.

- **Start a community** on the Communities page: a name, what it is about
  and a picture. You **own** it.
- People **Join** it to post in it. Anyone can read it.
- The owner can make members **moderators** (on the **Members** tab), and
  hand the community over to someone else with **Make owner**.
- The owner and moderators can **remove posts**, and **remove** or **ban**
  people from the community. A banned person cannot join again until
  unbanned.
- Anyone can **report** a post or a whole community to the website's
  administrators.

![A community: its description, a box to write a post, and posts with a moderator's badge](images/website-community.png)

People who blocked each other do not see each other's posts. If someone
deletes their account, their posts go, and a community they owned goes to
its longest-serving moderator (or member).

A new website starts with one community, **Project Pixel Examples**, about
the example games: its pinned post has a picture and a link to the first
example, and a reply shows how replies look.

### Replies, pictures and reactions

![A post with two pictures, a mention, a link and reactions; under it, a reply with pixel art](images/website-posts.png)

- **Reply** under any post. Replies go under the post they answer (one
  level: a reply to a reply goes under the same post and starts with
  `@` and the name of the person you answer). The wall shows the newest
  three; **See all N replies** (or the post's time) opens the post on a
  page of its own, which you can share: its address ends in
  `#post=<community>/<post>`.
- **React** with one of six reactions (👍 ❤️ 😂 😮 😢 🎉); tap a reaction
  again to take it back. **Who reacted** lists everyone.
- **Links open.** Website addresses in a post (`https://...` or
  `www....`) become links. A link to another website asks first (**Leave
  Project Pixel?**, with the whole address) and opens in a new tab;
  links on this website (like `#game=12` or `#communities`) open at once.
  A post can have at most 5 links.
- In a community where **only the owner and moderators** can post, every
  member can still reply.

Removing a post removes its replies with it.

### Pictures in posts

**Add pictures** under the box: up to **4** in a post (or a reply), PNG
or JPEG (an iPhone turns its photos into JPEG when you pick them), up to
8 MiB each. Each picture is checked by the platform as soon as you add it
(you see **Checking...**), and then:

- it must really be a PNG or JPEG picture, at least 4 pixels a side and at
  most 6144 (a photo from a 50-megapixel camera is too large: make it
  smaller first);
- it is made at most **1600** pixels on its longest side (a picture
  exactly 2, 3 or 4 times too large keeps sharp pixels);
- a photo is turned the right way up, and **everything hidden in the file
  goes**: the place it was taken, the camera, the date;
- photos (no see-through parts, many colours) are saved as JPEG; pixel art
  and pictures with see-through parts stay PNG.

Tap a picture to see it bigger (pixel art is shown by whole steps, with
sharp pixels; with several pictures, **<** and **>** go through them).
Pictures are only shown to people who may see the post, and they go when
the post goes. A picture added but never posted goes after a day; you can
have at most 20 waiting.

### Mentions

Write `@` and a name to mention someone: while you type, the box suggests
your friends first, then everyone whose name starts that way. A mention of
a real account becomes a link to their page, and they get a
**notification** (at most 10 mentions in a post).

**Notifications** (in the menu; the number says how many are new) lists
mentions and replies to your posts, newest first; **Open** goes to the post.
Groups notify you too: when a group lets you in, gives you a role or makes
you its owner ([groups](#groups)).
Nobody gets notifications from someone they blocked (or who blocked them),
or from a hidden community. In **Settings**, **Who can mention you in
posts** is **Everyone**, **Friends** or **Nobody** (the name still shows,
but they get no notification and it is not a link); replies to your posts
always notify you.

### Community settings

The owner changes these with **Edit** on the community's page:

| Setting | Choices |
|---|---|
| **Who can join** | **Anyone**; **People you accept**: they click **Ask to join**, and the owner and moderators **Accept** or **Decline** them on the **Requests** tab; **Nobody new for now** |
| **Who can post** | **Every member**, or **Only the owner and moderators** (a news community) |
| **Rules** | up to 1000 characters, shown under the description |
| **Banner** | one of 8 colours |
| **The game it is about** | any public game: the community shows it, and the game's page lists its communities |

The owner and moderators can **Pin** one post: it stays at the top.

## Groups

A group is a team: a clan of players, a studio of people who make games
together, a club. Communities are about talking; a group is about **who is
in it and what each of them may do**.

![A group's page: its shout, the tabs, and the log of what happened](images/website-group.png)

- **Start a group** on the **Groups** page (in the sidebar): a name (3 to
  40 characters; no two groups have the same name), what it is, an emblem
  and who can join. You **own** it. You can own at most 5 groups and be in
  at most 100.
- **Join** it, or **Ask to join** when the group accepts people first.
  **Leave** it whenever you like (the owner cannot leave: hand the group
  over first, or delete it).
- The **Groups** page lists your groups first (with your role), then all
  groups, the biggest first (or the newest). Search finds groups by their
  name and description.

### Roles

Every member has one **role**. A new group has three:

| Role | Rank | May |
|---|---|---|
| **Owner** | 255 | everything, and only the owner renames the group, changes the roles, hands it over or deletes it |
| **Admin** | 200 | post the shout, accept people, manage members, change the page, read the log, make the group's games |
| **Member** | 1 | be in the group |

The owner can rename them, add up to 20 roles in all (on the **Roles**
tab: a name, a **rank** from 1 to 254 and what the role may do), and
change or delete them. What a role may do:

- **Post the shout**: the line every member sees (below).
- **Accept people** who asked to join (the **Requests** tab).
- **Manage members**: give roles, **remove** and **ban** people.
- **Change the page**: the description, emblem, banner and who can join.
- **Read the log**: the **Log** tab.
- **Make the group's games**: create games for the group and publish them
  from Studio ([below](#games-of-a-group)).

**The rank keeps order**: people manage only members whose role is
**below** theirs, and give only roles below their own (the owner gives
any). New members get the **lowest** role. Deleting a role gives its
members the role just below it (never a higher one); the lowest role
cannot be deleted. **Make owner...** (in a member's menu) hands the group
over: the old owner gets the highest role below the owner.

### The shout

The **shout** is a short message from the group to its members (up to 255
characters): it is shown at the top of the group's page and on every
member's **Home** page under **From your groups** (the newest 3 shouts of
the last 30 days). Links in it work as in posts. Anyone whose role may
**post the shout** writes a new one or clears it.

### Requests, bans and the log

- **Who can join**: **Anyone**, **People you accept** (they **Ask to join**;
  the **Requests** tab shows them, with a number on it), or **Nobody new
  for now**.
- A **banned** person is removed and cannot join or ask again until
  someone unbans them (the **Members** tab lists who is banned, for those
  who manage members).
- The **Log** keeps what happened: who joined, left, was let in, removed,
  banned, given a role, the shouts, the changes to the page and the roles
  (the newest 2000 entries).
- The **Members** tab lists everyone by role, highest first; choose a role
  or type the start of a name to find someone.

You get a **notification** when a group lets you in, gives you a role, or
makes you its owner. Anyone can **report** a group; the website's
administrators can hide it.

If an owner deletes their account, the member with the highest role (the
longest-serving of them) becomes the owner; a group nobody is left in goes.

A new website starts with one group, **Project Pixel Makers**, owned by
the examples' account: it has a shout, a **Tester** role of its own, and it
is that account's main group.

### Games of a group

A group can **own games**, so a team makes them together:

- Anyone whose role may **make the group's games** (the owner always)
  creates a game for the group in Studio (**Publish as** in the Publish
  window: [studio.md](studio.md#publishing-for-a-group)), publishes new
  versions of it, and changes its title, description, price and players per
  server: on the website the game page's **Edit** button, in Studio *My
  Games*. Others in the group can play it like anyone.
- The game's page and its card say **by** the group's name (the link opens
  the group). The group's **Games** tab lists its games, the most played
  first.
- **Earnings go to the group's owner**: Pixels from selling the game and
  things in it go to whoever owns the group (groups have no Pixels of
  their own). Handing the group over hands its games over too.
- **Moving a game**: the owner of a game can give it to a group they may
  make games for (*Edit > Group*); the group's owner then owns it. Only the
  group's owner takes a game out of the group again (it becomes their own).
  The group's log says each time (**added the game**, **took out the
  game**).
- A group can have as many games as a person (100 on a new website).
  Deleting a group leaves its games with its owner; if the owner deletes
  their account, the group and its games pass on (above).

**Scripts know a player's groups**: in an online game, scripts read which
groups a player is in and their role and rank in each, for example to
greet a group's members or to open a door only for its testers
([scripting.md](scripting.md#groups)). The game server asks the platform
when a player joins (with their saved data). A player who chose not to
show their groups shares only their main group and the game's own group.

The example group owns the top-down example: its **Makers Welcome**
script greets the group's members by their role in the chat.

## Moderation

Reports arrive on the **Moderation** page (the number next to it says how
many are waiting):

| Report about | What you can do |
|---|---|
| A post, a message, a community or a group | **Dismiss** it, **Remove the post** / **Remove the message** / **Hide the community** / **Hide the group**, or **Ban** its author (a group's owner). A report about a post keeps a copy of its pictures (shown with the report) until it is dealt with; one about a group keeps its name, description and shout as they were |
| A game | **Dismiss** it, **Hide the game**, or **Ban the owner** |
| A person | **Dismiss** it, **Clear their page** (bio and portrait), or **Ban** them |

You can add a note each time; it goes into the list of **what moderators
did** at the bottom of the page. **Ban or unban an account** there by name.
Banned people are logged out, cannot log in, and their games disappear.

Removing a post or a message cannot be undone; hiding a game, a
community or a group can: open its page (administrators still see it) and
click **Show again**.

**See an account's Pixels**: type a name to see their balance, Pixels+ and
their last 50 changes (people do not see a history on their own Pixels
page; this is for questions like "where did my Pixels go?").

## The word list

Some words are not allowed anywhere on the website: in account names, game
titles and descriptions, bios, community names and posts. Someone who uses
one is asked to choose other words. A short list is built in (swearing,
sexual words, slurs, "kill yourself" and the like), and it also catches
look-alikes: `B4D` and `b a d` count as `bad`.

Add your own words to **`blocked-words.txt`** in the website's data folder
(`%LOCALAPPDATA%\Project Pixel\website\blocked-words.txt`), one per line:

```
# a comment
word          the whole word, in any case
word*         any word that starts with it
two words     those words one after the other
```

The website reads the file again within a minute of a change. The list is a
first line of defence only: it does not understand meaning, so reports and
moderators are still needed.

The same list (the built-in one and yours) applies to **chat in games**,
where words on it are hidden with `#` instead of refused; game servers the
website starts get the file when they start ([chat.md](chat.md)). Reports
players make from a game's chat appear among the reports about accounts,
with what that player said lately.

## On a phone

Most people visit the website on a phone, so every page is made for a phone
screen as well as a computer:

![The website on an iPhone 14 Pro: Home, a conversation, the account menu and Log in](images/website-phone.png)

- **Nothing is wider than the screen.** Rows that do not fit (the avatar's
  slots, the search tabs, the kinds of items) scroll sideways with a finger.
- **Everything you tap is at least 44 points** (about 7 mm), the size Apple
  asks for, with room between buttons, so a thumb hits the right one. On a
  computer with a mouse the buttons stay smaller.
- **Clear of the notch.** The page keeps away from the notch or Dynamic
  Island, the rounded corners and the home bar, upright and sideways.
- **Typing.** Fields use 16-point text, so an iPhone does not zoom in when
  you tap one. The phone's keyboard shows the right key: **Next** after
  your name, **Go** after your password, **Search**, **Send** for messages,
  numbers for prices. Names are not given a capital letter or "corrected".
  When the keyboard comes up, the field you type in stays in view.
- **Signing in.** Type your name, press **Next**, type your password and
  press **Go**. Phones can fill in and save your name and password.
- **Menus.** **☰** opens the sidebar; tap outside it to close it. Your
  portrait (top right) opens the account menu, which always stays on the
  screen. A **…** menu near the bottom of the screen opens upwards (or the
  page moves a little), so none of its choices hides under the home bar.

### How it is tested

`tools/browser/phone_test.sh` (in CI, the "Browser cross-play" job) opens
every page and dialog of a website with people, friends, messages, a
community, groups (each tab of a group's page, a member's menu, editing a
group) and a report, on four phones: an **iPhone 14 Pro** (upright and
sideways, with the Dynamic Island and the home bar), an **iPhone SE**, an
**Android phone** (upright and sideways) and a small **320-point** phone.
On each it checks that nothing goes past the screen's edge, that every
button and link is large enough to tap, that fields have 16-point text and
other text is readable, that nothing is under the notch or the home bar,
and that the field stays in view with the keyboard up. It also makes an
account and logs in by tapping and typing. It runs in Chromium pretending
to be each phone; real phones have not been tried yet.

## Without the Windows download

`Start website` runs this:

```
px-platform --data DATA_FOLDER --first-account-admin --examples examples
```

- `--first-account-admin`: a new account becomes an administrator while
  the website has none.
- `--examples DIR`: a website with no games yet publishes the projects in
  `DIR` (each with its `thumbnail.png` and the description from its
  `project.json`).
- `--web-player DIR`: the browser player (`px-player.js`, `.wasm`, `.data`
  from the WebAssembly build); the download's `web-player` folder is found
  by itself.
- `--bind 0.0.0.0 --public-url http://ADDRESS:8730`: other devices on your
  network (each device is sent to game servers at the address it used to
  reach the website; `--public-host ADDRESS` sends everyone to one address).

Everything else (HTTPS, email, backups) is in the
[platform guide](platform.md); putting a website on the internet is in the
[deployment guide](deployment.md).

## For developers: the HTTP API

The website uses the platform's HTTP API like the apps do
([platform.md](platform.md#http-api), [social.md](social.md#http-api)). New
in 0.12.0:

| Request | Does |
|---|---|
| `GET /api/v1/games?type=platformer&sort=liked` | games of one kind; `sort` also takes `liked` |
| `PUT` / `DELETE /api/v1/games/{id}/like` | like a game or stop; answers `{"likes", "liked"}`. Games carry `likes` and, for the person asking, `liked` |
| `GET /api/v1/communities?search=&sort=members\|active\|new` | communities |
| `POST /api/v1/communities` `{name, description, emblem}` | start one (at most 5 per account) |
| `GET` / `PATCH` / `DELETE /api/v1/communities/{id}` | one community (with your `role` in it); the owner changes or deletes it |
| `POST /api/v1/communities/{id}/members` | join |
| `GET /api/v1/communities/{id}/members` | members by role (and, for moderators, `banned`) |
| `DELETE /api/v1/communities/{id}/members/{name}[?ban=1]` | leave, or remove someone (and ban them) |
| `PUT /api/v1/communities/{id}/members/{name}/role` `{role}` | the owner: `member`, `moderator` or `owner` (hands it over) |
| `DELETE /api/v1/communities/{id}/bans/{name}` | unban |
| `GET /api/v1/communities/{id}/posts?before=ID&limit=30` | posts, newest first, with `more` |
| `POST /api/v1/communities/{id}/posts` `{body}` | post (members; 1000 characters, 20 lines) |
| `DELETE /api/v1/communities/{id}/posts/{post}` | remove a post (its author, moderators) |
| `POST /api/v1/communities/{id}/posts/{post}/reports`, `POST /api/v1/communities/{id}/reports` `{reason}` | report a post or a community |
| `GET /api/v1/users/{name}/communities` | the communities someone is in |
| `GET /api/v1/admin/content-reports[?state=all]` | administrators: reports about posts and communities |
| `POST /api/v1/admin/content-reports/{id}/resolve` `{action, note}` | `dismiss`, `remove` or `ban_author` |
| `POST /api/v1/admin/communities/{id}/hide` `{hidden, note}` | hide a community or show it again |

New in 0.49.0 (groups; the rules are in [Groups](#groups)):

| Request | Does |
|---|---|
| `GET /api/v1/groups?search=&sort=members\|new&limit=&offset=` | groups: `id`, `name`, `description`, `emblem`, `banner`, `owner`, `members`, `joinMode`, `created`, and for the person asking `you` (`may`, `role`, `requested`, `banned`, `main`) |
| `POST /api/v1/groups` `{name, description, emblem, joinMode}` | start one (`201`; at most 5 owned, 5 a day) |
| `GET` / `PATCH` / `DELETE /api/v1/groups/{id}` | one group, with its `shout` (`text`, `by`, `at`) and `roles`; `PATCH` takes `name` (the owner), `description`, `emblem`, `banner`, `joinMode`; the owner deletes it |
| `POST /api/v1/groups/{id}/members` | join (`200`), or ask to (`202 {"requested": true}`); `403 closed` / `banned` |
| `GET /api/v1/groups/{id}/members?role=ID&search=&offset=` | members by role, highest first (100 a page, `total`); `banned` for those who manage members |
| `DELETE /api/v1/groups/{id}/members/{name}[?ban=1]` | leave, or remove (and ban) someone below you |
| `PUT /api/v1/groups/{id}/members/{name}/role` `{roleId}` | give a role below yours |
| `PUT /api/v1/groups/{id}/owner` `{username}` | hand the group over to a member |
| `DELETE /api/v1/groups/{id}/bans/{name}` | unban |
| `GET /api/v1/groups/{id}/requests`; `POST` / `DELETE .../requests/{name}` | who asked; accept / decline (or take back your own) |
| `GET` / `POST /api/v1/groups/{id}/roles` `{name, rank, permissions}` | the roles (`permissions`: `shout`, `accept`, `members`, `edit`, `log`, `games`); the owner adds one (`201 {roles, role}`) |
| `PATCH` / `DELETE /api/v1/groups/{id}/roles/{role}` | the owner changes or deletes a role (its members get the role below) |
| `PUT` / `DELETE /api/v1/groups/{id}/shout` `{text}` | post or clear the shout |
| `GET /api/v1/groups/{id}/log?before=ID` | what happened, newest first, 50 at a time, with `more` |
| `POST /api/v1/groups/{id}/reports` `{reason}` | report a group |
| `GET /api/v1/users/{name}/groups` | someone's groups with `theirRole` and `main` (only the main group, with `onlyMain`, when they hide the rest); in your own list `mayMakeGames` marks where you may make games |
| `PATCH /api/v1/me` | also `mainGroup` (a group's id or `null`) and `showGroups`; profiles carry `mainGroup` and `stats.groups` |
| `GET /api/v1/home` | also `shouts` (`group`, `text`, `by`, `at`) |
| `GET /api/v1/me/notifications` | also `group_accepted`, `group_role` (`detail`: the role) and `group_owner`, with `group` |
| `POST /api/v1/admin/groups/{id}/hide` `{hidden, note}` | hide a group or show it again; content reports carry `kind: "group"` |

New in 0.42.0 (posts 2.0):

| Request | Does |
|---|---|
| `POST /api/v1/pictures` (the picture as the body) | upload a PNG or JPEG for a post (8 MiB at most): `201 {"picture": {id, width, height}}`, checked and made smaller; `422 check_failed` (with why), `413`, `409 too_many` (20 waiting) |
| `GET` / `DELETE /api/v1/pictures/{id}` | the picture (for those who may see its post; a waiting one for its owner) / take back a waiting one |
| `POST /api/v1/communities/{id}/posts` | also `pictures` (up to 4 ids), `replyTo` (a post's id); the body may be empty with a picture |
| `GET /api/v1/communities/{id}/posts` | posts carry `pictures`, `mentions` (real accounts), `reactions` (`{kind: count}`), `reacted` (yours), `replyCount` and the newest 3 `replies` |
| `GET /api/v1/communities/{id}/posts/{post}?after=ID` | a post with its replies, oldest first, with `more` and `replyCount`; asking for a reply gives its post and `focus` |
| `PUT` / `DELETE /api/v1/communities/{id}/posts/{post}/reactions/{kind}` | react or take it back: `like`, `love`, `laugh`, `wow`, `sad`, `cheer` |
| `GET /api/v1/communities/{id}/posts/{post}/reactions` | who reacted, oldest first |
| `GET /api/v1/me/notifications` | mentions and replies (`kind`, `from`, `community`, `post`, `excerpt`, `seen`), newest first, 200 at most |
| `POST /api/v1/me/notifications/seen` | marks them seen; `GET /api/v1/me/social` and `/home` carry `notifications` (how many are new) |
| `PATCH /api/v1/me` | also `mentionPolicy` (`everyone`, `friends`, `nobody`) |
| `GET /api/v1/admin/content-reports/{id}/pictures/{n}` | administrators: a reported post's pictures (reports carry `pictures`, how many) |

New in 0.16.0: paid games, passes and Creations, listed in
[store.md](store.md#for-developers-the-http-api).

New in 0.13.0: Pixels, the catalog and avatars, listed in
[avatars.md](avatars.md#for-developers-the-http-api).

New in 0.15.0:

| Request | Does |
|---|---|
| `GET /api/v1/messages` | your conversations: the other person (`username`, `look`, `plus`), the `last` message and `unread`; and the total `unread` |
| `GET /api/v1/messages/{name}?before=ID&limit=` | a conversation, newest first, with `more`; marks theirs read; `with.canMessage` (and `why` not) |
| `POST /api/v1/messages/{name}` `{body}` | send (friends only; `403 cannot_message` with the reason) |
| `POST /api/v1/messages/{id}/reports` `{reason}` | the receiver reports a message |
| `GET /api/v1/me/social`, `GET /api/v1/home` | also `unreadMessages` |
| `PATCH /api/v1/me` | also `messagePolicy` (`friends` or `nobody`); profiles carry `plus` and, for others, `canMessage` |
| Pixels+, Pixel packs, an account's Pixels | see [avatars.md](avatars.md#for-developers-the-http-api) |

New in 0.14.0:

| Request | Does |
|---|---|
| `GET /api/v1/home` | the home page: `user` (with `look`, `status`), `pixels`, `friends` (playing, then online, then the rest; with `look` and `presence`), `friendRequests`, `continue`, `recommended` |
| `GET /api/v1/me/recent?limit=` | games you played, newest first, each with `lastPlayed` |
| `GET /api/v1/me/recommended?limit=` | games for you, each with a `reason` |
| `GET /api/v1/charts?type=&limit=&chart=` | the charts (`trending`, `playing`, `played`, `liked`, `new`), each with `title`, `about` and `games` with `rank` and `value` |
| `GET /api/v1/games?sort=trending` | also `sort=new` (by publishing date) |
| `PATCH /api/v1/me` | also `status`, `banner` (0-7), `favorites` (up to 6 game ids), `showLikes`, `showFriends` |
| `GET /api/v1/users/{name}` | also `look`, `status`, `banner`, `stats`, `favorites`, `liked` and `friendList` (unless hidden) |
| `POST` / `PATCH /api/v1/communities[/{id}]` | also `joinMode` (`open`, `approval`, `closed`), `postMode` (`members`, `moderators`), `rules`, `banner`, `gameId` (or `null`) |
| `POST /api/v1/communities/{id}/members` | in an `approval` community: `202 {"requested": true}`; `closed`: `403` |
| `GET /api/v1/communities/{id}/requests` | the owner and moderators: who asked to join |
| `POST` / `DELETE /api/v1/communities/{id}/requests/{name}` | accept / decline (or take back your own) |
| `PUT /api/v1/communities/{id}/pin` `{post}` | pin a post (`null`: none); the first page of posts carries `pinned` |
| `GET /api/v1/games/{id}/communities` | communities about a game |

Text that breaks the word list is refused with `400 blocked_words`.
`GET /api/v1/platform` says `"firstAccountAdmin": true` while the next new
account would become the administrator.

## Limitations

- On phones the website was tested in a browser pretending to be each
  phone (Chromium), not yet on a real iPhone or Android phone.
- The website on your computer is for trying things out and for people on
  your Wi-Fi. For the internet it needs a server, an address and HTTPS
  ([deployment guide](deployment.md)).
- Groups have no wall of posts or chat (a community is for that), no
  funds of their own, and no pictures of their own (an emblem and a banner
  colour). Groups owning games come in Milestone 49b.
- Communities have no chat. Replies are one level deep. Pictures are PNG
  or JPEG only (no GIFs, videos or HEIC files as they are); there is no
  way to edit a post (remove it and post again).
- Notifications arrive when the page checks (every 15 seconds), not
  instantly, and only on the website (no phone notifications or email).
- The word list knows English only and matches words, not meaning.
- Pixels are test money: they cannot be bought or cashed out yet.
- Messages are between friends only, text only, and arrive when the page
  checks (every 15 seconds), not instantly. No group conversations.
- Search finds people by the start of their name only.
- Recommendations only know likes, plays and friends on this website; with
  few people they are mostly *popular here*.
- Plays are counted when someone joins a game (from the website or the
  app), not how long they play.
- The Windows download's website runs without email, so there are no
  password resets by email: an administrator can make a reset link with
  `px-platform --data DATA_FOLDER --reset-link NAME`.

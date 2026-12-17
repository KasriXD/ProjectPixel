# The launcher

How players who only play find games, friends and scores: the launcher in
px-player (computers, Android, iOS) and the platform's `/play` page
(browsers). Both talk to a platform ([platform.md](platform.md)); friends
and invitations are described in [social.md](social.md), leaderboards in
[leaderboards.md](leaderboards.md). Design: [ADR 0029](adr/0029-launcher-in-the-player.md).

**Status:** implemented. The desktop launcher is tested against a real
platform on Linux in CI (every page, playing, joining a friend, inviting
from a game, picking a server, a game on the network, the saved login) and
was used with a mouse and keyboard on Linux (X11). The browser page is
tested in headless Chromium with the real WebAssembly player in CI, at
computer and phone sizes. On an emulated Android phone and a simulated
iPhone in CI, the apps open the launcher, join a game hosted on the
computer (getting the game from it) and join a platform game's server from
its list, each time playing with a desktop player.
**Not yet used by a person on a phone or in a browser.**

## px-player

Started without a game, px-player opens the launcher:

```sh
px-player                                   # the launcher
px-player --platform https://example.com   # the launcher, with this platform's address filled in
```

- **Play now** (the first screen, when games are on this computer): the
  bundled examples on computers, the game that comes with the app on
  phones, in big buttons. No account needed.
- **On your network**: games hosted on computers and phones on the same
  Wi-Fi ([below](#on-your-network)). No account needed.
- **Play online: log in** with the platform's address, your name and password, or
  *Create an account*. *Stay logged in on this device* keeps the login (the
  same login Studio uses; logging in from either logs in both). The next
  start logs in by itself. *Forgot your password?* sends a reset link to
  the account's confirmed email address ([accounts.md](accounts.md)).
- **Games**: the platform's games with their pictures, how often they were
  played and how many play right now; search and order (popular, new,
  playing now). A card opens the game's page.
- **A game's page**: picture, description, *Play*, friends playing it (with
  *Join* when they let you), the game's **servers** ([below](#servers)) and
  its leaderboards, for everyone or only your friends.
- **Friends**: invitations, requests to you (*Accept*, *Decline*), your
  friends with what they are doing (*Join* when you may, *See the game*
  otherwise), requests you sent (*Take back*), and *Add a friend* by name
  (names starting with what you type are suggested). The *...* button
  removes a friend, blocks or reports someone.
- **You**: your portrait (one of 16), a short text about you, who may join
  you in games (friends, or only friends you invite), the people you
  blocked; your email address (confirmed by a link), changing your
  password, *Log out* and *Delete your account...* ([accounts.md](accounts.md)).
  **Your groups** lists the [groups](website.md#groups) you are in, your
  main group first, with your role, how many are in each and where you
  make the group's games. Games of a group say **by** the group's name.
- **On this device** and **On your network** (on the games page after
  logging in): the same games that play without a platform.

*Play* or *Join* starts the game in the same window. In the game's menu
(Esc, Start or the pause button) *Invite a friend* lists your friends;
inviting one shows them an invitation to the game server you are on, for
ten minutes or until you leave it. *Leave the game* (or *Back to
games* for games on this device) returns to the launcher; closing the
window quits.

Keyboard, gamepad and touch all work: the arrow keys (or the pad) move
between buttons, Space (or the pad's South button) presses one, and on
touch screens a finger drags the page to scroll. Android's back button goes back to the
games, then leaves the app.

### Options

| Option | |
|---|---|
| `--launcher` | open the launcher even with other options |
| `--platform URL` | the platform's address (without `--play`: for the launcher) |
| `--user NAME --password TEXT [--register]` | log in (or make the account) at once; with `--frames` the login is not saved |
| `--open PAGE` | the first page: `game:ID`, `friends`, `you`, `account` (your page, at its account settings), `person:NAME` (a friend's menu open), `report:NAME`, `delete` (the popups), `forgot` (the login page's *Forgot your password?*); or start `play:ID`, `join:NAME`, `server:ID:N` (server N of the game's list), `local:N` (the Nth game on this device) or `lan:N` (the Nth game found on the network, once it is found) |
| `--name NAME` | your name in games on the network when not logged in (also kept from the name box) |
| `--frames N --screenshot FILE` | tests: draw N frames once nothing is loading, save the last one, quit; a game started with `--open` also plays N frames first, then returns to the launcher |
| `--invite NAME` | with `--play ID`: invite this friend once in the game |
| `--device NAME [--held upright\|sideways]` | the launcher as on a phone or tablet: its screen in points, its notch and home bar, fingers (`iphone-14-pro`, `iphone-se`, `android-phone`, `android-small`, `ipad`, `android-tablet`, `computer`, `laptop`); held upright unless `--held sideways`. A game started from it holds the phone its own way |
| `--window-size WxH`, `--safe-area L,T,R,B` | any window shape, and the edges a notch and a home bar keep clear |
| `--check-layout` | with `--frames`: check the last frame ([On a phone](#on-a-phone)) and fail if something is wrong |

`PX_PLATFORM_DIR` changes where the login and downloaded games are kept
(normally `~/.config/projectpixel/platform`, `%APPDATA%\ProjectPixel\platform`
or `~/Library/Application Support/ProjectPixel/platform`; on phones the
app's own folder). `PX_UI_SCALE` sets the size of the launcher's text and
buttons (normally from the screen).

### On your network

![On your network: a game hosted on this computer, the name box and the address box](images/launcher-network.png)

The list shows games hosted on the same network by `px-server`,
`px-player --host` and Studio's multiplayer test (with *Phones Join*): the
game's title, the server's name, how many play and how many fit, and where
it runs (*this computer*, or its address). Tap one to join. The game comes
from the server the first time (*Getting ... from the server: 40%*); it is
kept, so the next time play starts at once. Games made with another version
of Pixel Player show *needs Pixel Player 0.x* and cannot be joined.

- *Your name* (when not logged in): the name others see; kept for next time.
  Logged in, your account's name is used.
- *Or type an address*: when the game does not show up (another port, or a
  network that keeps devices apart): `192.168.1.20` or `192.168.1.20:7790`.

The list is looked for while it is on screen: every 10 seconds the launcher
asks the network's broadcast addresses and this computer, and every 30
seconds also each address of its network (how it works:
[multiplayer.md](multiplayer.md#games-on-your-network)). On an iPhone the
first search asks for permission to find devices on the local network:
allow it, or the list stays empty. Games kept from servers are in
`network-games` in the launcher's folder (the newest eight).

### Servers

![A game's page with its server list: server 1, where a friend plays](images/launcher-servers.png)

A platform game's page lists its running servers: *Server 1*, *Server 2*,
how many play on each, and the friends there who let friends join. *Join*
puts you on that server (*Full* and *You are here* cannot be pressed);
*Play* still picks one with room for you. Servers with someone you blocked,
or who blocked you, are not listed. The list refreshes every 10 seconds
while the page is open, and with *Refresh*.

### On a phone

![The launcher on an iPhone 14 Pro: the first page, the games, friends and a friend's menu](images/launcher-phone.png)

The launcher is made for fingers on phones and tablets:

- **Big enough to tap.** Every button, field, tab and menu item is at
  least 44 points tall and wide (about 7 mm), the size Apple asks for. On
  a computer with a mouse it stays as compact as before (`--touch` makes it
  finger-sized there too). Its text is 15% larger on phones and tablets,
  except on the narrowest phones (under 360 points across, such as many
  cheap Android phones), where everything must fit in 320 points.
- **Tabs at the bottom.** Held upright (narrower than 600 points), *Games*,
  *Friends* and *You* sit across the bottom, under your thumb; a number in
  a dot on *Friends* counts new friend requests and invitations. Held
  sideways and on tablets they stay at the top.
- **Nothing off the edge.** Buttons that do not fit beside a name go on
  the next line; the order of games is three buttons instead of a
  drop-down; long messages wrap.
- **Clear of the notch.** The launcher stays inside the screen's safe area
  (away from the notch or Dynamic Island, the rounded corners and the home
  bar), upright and sideways; menus open beside their button and popups in
  the middle of the safe area.
- **Either way.** The launcher turns with the phone, upright or sideways.
  A game then holds the phone the way it was made for, and leaving it
  turns the launcher back to either way.
- **Scrolling.** Drag the page with a finger; flick it and it keeps
  going for a moment, slowing down. A touch stops it.
- **Typing.** The phone's keyboard suits the field: no capital letter or
  corrections in names, addresses and searches; a password keyboard for
  passwords; an email keyboard for email addresses; sentences for *About
  you* and reports. **Enter** after your name moves to the password. The
  phone keeps the field you type in above its keyboard (SDL tells it where
  the field is).

#### Checking the layout

`--check-layout` (with `--frames`) checks every button, field and menu item
of the last frame and logs each problem, then fails the run:

```
px-player --launcher --device iphone-se --open friends --frames 30 --check-layout
Launcher layout on the friends page: 15 items checked on a 375 x 667 point screen (fingers: 44 points), no problems
```

It finds buttons smaller than a finger (44 points, on phones, tablets and
with `--touch`), words that do not fit on their button, items cut off at
the side, and items under the notch, a rounded corner or the home bar.
Dear ImGui reports every item it adds through its test hooks
([ADR 0058](adr/0058-launcher-on-phones.md)).

#### Trying the Android app on your own phone

Every CI run builds the Android app. On the run's page on GitHub
(*Actions*, the run, *Artifacts*), download **android-apk**, unzip it and
open `pixel-player.apk` on the phone (Android asks to allow apps from that
source once). It is a test build: it updates over itself, and its game on
the device is the platformer. The same app on an iPhone needs a paid Apple
developer account to install outside the App Store (TestFlight), which
waits until the launch.

### Phones and tablets

The Android and iOS apps open the launcher. The game built into the app is
listed under *On this device* and plays without a platform. On Android,
HTTPS platforms are checked against the phone's trusted certificates. iOS
gives the TLS library no access to the system's trusted certificates: build
the app with `-DPX_CA_BUNDLE=/path/to/roots.pem` (for example Mozilla's
list, as curl ships it) to log in to HTTPS platforms; `http://` platforms
work without it (only on networks you trust).

Phones join games on the Wi-Fi and platform games like computers do. A
platform on a computer at home is reached at its network address
(`http://192.168.1.20:8730`, with the platform started with `--bind
0.0.0.0`); its game servers are then reached at the same address
([platform.md](platform.md#running-a-platform)).

Test runs on Android pass options as an extra:
`adb shell am start -n dev.px.player/.PlayerActivity --es args "--open local:0"`.
Other apps can start the app the same way, so only `--open` with pages or
games on the device, `--frames`, `--verbose`, `--touch`, `--launcher`,
`--performance`, `--battery-level` and `--check-layout` are taken from it, and the options that join games online (`--open lan:N`,
`--open server:ID:N`, `--name`, `--user`, `--password`, `--register`, and
`--platform` for `http://10.0.2.2` or the phone itself) only in test runs
(with `--frames`, which save nothing and end by themselves).

## The browser

The platform's `/play` page does the same in a browser: the games with
pictures (*Play* on each card plays at once), a page per game with its
leaderboards, friends, your profile and account settings (email address,
password, downloading your data, deleting the account), and while playing,
a panel to invite friends to the game server you are on. Playing needs the
WebAssembly player on the platform (`--web-player`, see
[platform.md](platform.md#browsers)); without it the page has everything
but the *Play* buttons and says to use the app. Links in the platform's
email open `#verify=TOKEN` (confirms the address) and `#reset=TOKEN`
(choose a new password) on this page. Addresses: `/play#games`, `#game=ID`, `#friends`, `#you`;
`#play=ID` and `#join=NAME` start the player only when the page itself went
there after a click, so a link from elsewhere cannot make you join a game
or a person: it opens the game's page or the friends page.

The player cannot be stopped inside a page: leaving a game, or opening
another page while playing, loads the page again.

## Game pictures

Games show a picture in the catalog: 320x180 pixels, made by the platform
from any PNG or JPEG of at least 16x9 pixels (up to 4 MiB), in a separate
process like game uploads. Owners send one with Studio's *Picture of the
open scene* when publishing (what the game's camera shows), with
`px-headless --publish --thumbnail PICTURE`, or with
`PUT /api/v1/games/{id}/thumbnail`. Pictures are served with an `ETag`.

## Testing

| Test | What it covers |
|---|---|
| `launcher_smoke_headless_display` (ctest, every platform) | the launcher opens without a platform, starts a game on this device, gets the window back and draws again |
| `tools/launcher/launcher_check.sh BUILD_DIR OUT_DIR` (Linux CI) | a platform with a published game, three accounts and a bot playing: every launcher page with screenshots, playing from the launcher, joining a friend, joining server 1 from the list, inviting a friend from a game, the saved login; a `px-server` game listed under *On your network*, joined, and the game got from it |
| `tools/browser/social_test.sh NATIVE WEB OUT [desktop\|phone]` (CI, with the real WebAssembly player) | the browser page: pictures, a game's page and leaderboards, accepting and sending friend requests, the profile, links not starting the player, joining a friend and inviting one; nothing wider than the screen |
| `tools/browser/accounts_test.sh NATIVE OUT [files\|smtp] [desktop\|phone]` (CI) | the page without a browser player: account settings, links from the mail, password reset and change, the data download, deleting the account |
| `launcher_check.sh`, phones | every page and popup (games, a game, friends, a friend's menu, a report, you, account settings, deleting the account, the first page, *Forgot your password?*) on an iPhone 14 Pro, an iPhone SE and an Android phone (upright and sideways), a small Android phone (320 points across) and an iPad (both ways) with `--check-layout`: 80 runs |
| `tools/android/emulator_check.sh`, the iOS job | the apps open the launcher, start the game on the device and go back to the launcher; the first page with `--check-layout` on the emulated phone |
| `tools/android/online_check.sh`, `tools/ios/online_check.sh` (CI) | the apps find a game hosted on the computer, get it and play with a desktop bot; log in to a platform on the computer and join server 1 of a game from its list, where a desktop bot plays; then the launcher's pages, logged in, with `--check-layout` on the phone's own screen |

## Limitations

- The launcher shows the platform's text in Dear ImGui's built-in font:
  Latin letters only (names are Latin by rule; game titles and
  descriptions in other scripts show as `?`).
- No notifications outside the app: invitations show when the launcher,
  the page or the game's menu next asks the platform (every 10 to 15
  seconds).
- One platform at a time; switching means logging out.
- On phones the launcher was checked on emulated and simulated phones and
  with phone screens on a computer, not yet on a real phone. The phone's
  keyboard kinds and keeping the field above the keyboard are left to the
  phone (through SDL) and are untested.
- *On your network* finds games on the same network only, IPv4 only, on
  ports 7777 to 7792 (others by address). Networks that keep devices apart
  (many guest and public Wi-Fi networks) hide them entirely.
- The browser page cannot stop a running game without loading again.

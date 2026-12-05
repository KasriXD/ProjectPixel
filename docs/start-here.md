# Start here

Project Pixel is for making small 2D games and playing them, alone or with
friends. There are two programs you will use:

- **Studio** (`px-studio`) is where you **make** games.
- **Player** (`px-player`) is where you **play** them.

This page shows how to get them, play a game, make your first game and play
together. Nothing here needs programming.

## 1. Get the programs

### The easy way: download (Windows 10 and 11)

1. Open the download page:
   **<https://github.com/KasriXD/ProjectPixel/releases/latest>**
2. Under **Assets**, click the file named like
   `ProjectPixel-0.28.0-windows-x64.zip`.
3. Open your **Downloads** folder, **right-click** the zip file and choose
   **Extract All...**, then **Extract**. Put it wherever you like (for
   example your Documents folder).
4. Open the folder that appears. Everything is in it:

| In the folder | What it is |
|---|---|
| `px-studio` | **Studio**: make games |
| `px-player` | **Player**: play games |
| `Start Here` | this guide |
| `Play together - host`, `Play together - join` | play with a friend on the same Wi-Fi (section 4) |
| `Start website` | your own website for the games, with communities (section 5) |
| `examples`, `library`, `docs` | the example games, the ready-made things in Studio's Toolbox and the guides. Keep them next to the programs. |
| `px-server`, `px-headless`, `px-platform`, `web-player` | tools that the others start for you, and for advanced use |

**"Windows protected your PC"?** The first time you open each program,
Windows may show a blue box, because the programs are new and not signed
yet. Click **More info**, then **Run anyway**. Windows only asks once per
program.

Don't start the programs from inside the zip file without extracting it:
they need the folders next to them.

### The other way: build it yourself

Only needed if you want to change the engine itself, or if you are on Linux
or a Mac. See [Build it yourself](#7-build-it-yourself) at the end.

## 2. Play a game

Double-click **px-player**. The Player opens with **Play now**: the games
on this computer. Click one to play it.

![The Player's first screen: the games on this computer, then playing online](images/start-launcher.png)

| To | Press |
|---|---|
| Move | arrow keys, or A and D (top-down games: also W and S) |
| Jump | Space (or Z, W, Up) |
| Start the level again | R |
| Open the menu: volume, settings, quit | Esc |

A gamepad works as soon as it is plugged in. **Play online** below the games
is for a platform: a website where people publish games and play them
together. Someone running a platform gives you its address; you then make an
account there ([section 5](#5-share-your-game-online)).

To play a game you made: drag its folder onto `px-player`, or press **Play**
in Studio.

## 3. Make your first game

1. Double-click **px-studio**.
2. On the start page, click **Start the Tutorial**.

   ![Studio's start page with the Start the Tutorial button and the templates](images/start-welcome.png)

3. Studio makes a new game called *My First Game* and opens it. A small
   **Tutorial** window on the right says what to do next, and ticks each step
   off by itself when you have done it:

   1. **Add a hero**: drag the hero from the **Toolbox** (on the left) into
      the **Scene** in the middle.
   2. **Give it ground**: drag **Ground** in, just below the hero.
   3. **Try it**: press **Play** at the top (or F5). Press **Stop** (or F5)
      to go back to editing.
   4. **Add three coins** from the Toolbox.
   5. **Add a way to win**: a **Goal Flag** (or **Collect-All Rules**: get
      every coin to win).
   6. **Play and win**: play until you see *LEVEL COMPLETE*.
   7. **Save it**: Ctrl+S.

   ![Studio with the Tutorial window: the steps done so far are ticked](images/start-tutorial.png)

That's a game. It is saved in your **Documents** folder, in
**Project Pixel Games\My First Game**. Next time, open Studio and click it
under **Recent projects** on the start page (or **File > Open Recent**).

### Getting around in Studio

| Part | What it does |
|---|---|
| **Toolbox** | Ready-made things: heroes, ground, coins, keys, enemies, goals. Drag them into the Scene. |
| **Scene** (middle) | Your level. Click a thing to select it, drag to move it. Mouse wheel zooms; drag with the right mouse button to look around. |
| **Explorer** | A list of everything in the level (under **World**), and the game's other parts: the sky and darkness (**Atmosphere**), the music (**Audio**), and places for scripts and objects that are not in the level yet. |
| **Properties** | The settings of what you selected: change a coin's value, a hero's speed, a sign's words. |
| **Assets** | Your game's pictures, sounds and scripts. Drag your own pictures and sounds onto the Studio window to add them. |
| **Output** | Messages, and what went wrong if something did. |
| **Play / Stop** (top) | Try the game right there (F5). Nothing you do while playing changes your level. |

Useful keys: **Ctrl+S** save, **Ctrl+Z** undo, **Ctrl+Y** redo, **Delete**
remove, **Ctrl+D** make a copy.

### More ideas

- Add **Spikes** and a **Slime** (Hazards and Enemies in the Toolbox).
- Put a **Key** and a **Lock Block** in the way.
- A **Sign** with your own words (select it, then change its words in Properties).
- Your own music and sounds: drag `.wav` or `.ogg` files onto Studio
  ([sound guide](audio.md)).
- Change how things behave by editing their scripts: double-click a script
  in **Assets** ([scripting guide](scripting.md)).

To start another game: **File > New Project**, or **Templates** on the start
page. Pick a template: an empty level (*Empty Platformer*: side view,
jumping; *Empty Top-down*: seen from above) to build yourself, or a ready
game to change: an obby with checkpoints, a coin rush, a dark dungeon, a
physics playground or one of the two examples ([templates](templates.md)).
Give it a name and click **Create**. **Help > Tutorial** runs the tutorial
again at any time.

Not sure what a button does? Hold the mouse over it: a tooltip explains it,
and the line at the bottom of the window too. **F1** shows the **Help**
panel, which explains things at length.

## 4. Play together

**Try it on your own computer first:** in Studio, **Play > Test
Multiplayer > Server + 2 Players** starts the game for two players, each in
their own window.

**Two computers on the same Wi-Fi or network** (both need the same version
of the download):

1. On your computer, double-click **Play together - host** and choose the
   game. It shows this computer's address, like `192.168.1.23`, and opens the
   game.
2. On your friend's computer, double-click **Play together - join**, type
   that address and choose the same game.
3. If Windows asks whether `px-player` may use the network, click **Allow**.

To play your own game together, your friend needs a copy of its folder
(choose 3 in *Play together* and type or drag the folder in).

Over the internet, players meet on a website (next section).

## 5. Your own website

Project Pixel has a **website**: every game with its own page, likes, best
scores, people's pages, **communities** where people talk, and a
**Moderation** page for you. Try it on your computer:

1. Double-click **Start website** and press **Enter**. Your web browser
   opens it (at `http://127.0.0.1:8730/play`), with the two example games
   already on it. Keep the black window open while you use it.
2. Click **Log in**, then **Create account**. **The first account is the
   administrator**: you.
3. Look around: **Home** shows your friends, games to continue and games
   for you; **Charts** shows what is popular; the **sidebar** on the left
   has your pages (on a phone, tap **☰**), including **Messages** for
   your friends and **Pixels+**; the search box at the top looks
   everywhere. Open a game, give it a
   heart, start a community and post in it.
4. Dress your **avatar**: click the **Pixels** number at the top and claim
   your daily 50 **Pixels** (pretend money; as the administrator you can
   also give yourself some on the **Moderation** page). Buy something in the
   **Catalog**, then wear it on the **Avatar** page.
   Games with an **Avatar Hero** (in Studio's Toolbox) show you as your
   avatar ([avatars and Pixels](avatars.md)).
5. To put your own game on it, in Studio: **Platform > Publish, Play and
   Log In...**, log in with the address `http://127.0.0.1:8730`, then
   **Create Game and Publish**.

Players can also log in under **Play online** in the Player with the same
address. Everything about the website, including letting phones on your
Wi-Fi open it: [the website guide](website.md).

Putting a website on the internet for other people is a job for a server
computer: see the [deployment guide](deployment.md) and the
[platform guide](platform.md).

## 6. If something goes wrong

| Problem | What to do |
|---|---|
| "Windows protected your PC" | Click **More info**, then **Run anyway** (section 1). |
| A program closes straight away, or says examples or the library were not found | Extract the whole zip file and keep `examples`, `library` and `docs` next to the programs. |
| No sound | Esc in the game: check **Volume**, **Music** and **Effects**. *No sound* there means Windows has no sound device for it. |
| Studio's text is too small or too big | **View > UI Scale**. |
| Studio's panels are in a mess | **View > Layout > Reset Layout**. |
| The game shows a red message | A script has a mistake: the message says which file and line. Studio's **Output** shows it too. |
| A friend cannot join | Both of you need the same version; the address must be the host's; allow `px-player` through the firewall when Windows asks. |
| The website does not open | Is its black window still open? Open `http://127.0.0.1:8730/play` yourself. "Address in use": it is already running in another window. |
| "has a word that is not allowed here" | The website's word list refused it: choose other words ([the word list](website.md#the-word-list)). |
| Something else | Studio: look in **Output**. Then tell us what you did and what you saw. |

## 7. Build it yourself

Only for changing the engine, or for Linux and Mac. On Windows:

1. Install, once:
   - **Build Tools for Visual Studio** from
     <https://visualstudio.microsoft.com/visual-cpp-build-tools/> and tick
     **Desktop development with C++** while installing;
   - **CMake** from <https://cmake.org/download/> (the *Windows x64
     Installer*; choose *Add CMake to the system PATH*);
   - **GitHub Desktop** from <https://desktop.github.com/>, then
     **File > Clone repository** and `KasriXD/ProjectPixel`. (Already have
     it? Click **Fetch origin**, then **Pull**, to get the newest version.)
2. In the repository folder, double-click **Build.cmd**. The first time
   takes about 10 to 20 minutes; after that, a minute or two.
3. Double-click **Studio.cmd** to make games, **Play.cmd** to play.

Building on Linux and macOS, the tests and every option:
[README](../README.md#building).

## Words you will see

| Word | Means |
|---|---|
| **Project** / game | One game: a folder with everything in it. |
| **Scene** / level | One level of a game. |
| **Entity** / thing | Anything in a level: the hero, a coin, a wall. |
| **Component** | One part of a thing: its picture (Sprite), its box for bumping into things (Collider), its words (Text). Shown in Properties. |
| **Asset** | A file the game uses: a picture, sound, font, script or level. |
| **Script** / behaviour | Instructions that make a thing do something, like a coin adding points. Written in Luau. |
| **Toolbox** | Ready-made things to drag into a level. |
| **Website** / platform | Where games are published and played together, with people's pages and communities. `px-platform` runs it. |
| **Community** | A group on the website with a wall of posts. |
| **Avatar** / **Pixels** | Your little person on the website and in games / the website's pretend money for dressing it. |

The other guides go deeper: [Studio](studio.md), [scripting](scripting.md),
[sound](audio.md), [text](text.md), [playing together](multiplayer.md),
[the website](website.md).

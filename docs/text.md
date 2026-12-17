# Text

Games show text with the **Text** component: a sign in the level, a name
above a character, the score in a corner of the screen. Text is drawn with **outline fonts**
(the shapes of the letters, drawn sharp at any size) or **bitmap fonts**
(pictures of letters at one size), both made in Studio from a normal font
file. Sound is in [audio.md](audio.md); the decisions behind fonts are
[ADR 0035](adr/0035-bitmap-fonts.md),
[ADR 0072](adr/0072-outline-fonts.md),
[ADR 0073](adr/0073-joined-letters-and-right-to-left.md), for words
in colours, bold words and pictures inside texts,
[ADR 0076](adr/0076-rich-text.md), and for waving, shaking and typing
out, [ADR 0077](adr/0077-text-effects.md).

## The Text component

Studio: **Create > Text**, or drop a font in the Scene view. Fields:

| Field | Meaning |
|---|---|
| `text` | what it says, UTF-8, at most 2000 bytes; a new line starts a new line |
| `font` | a font asset (an outline font or a bitmap font); none means the built-in pixel font |
| `size` | outline fonts: how tall the letters are, in game pixels (0: the font's own size); bitmap fonts ignore it |
| `scale` | how big, on top of the size; whole numbers keep pixel fonts crisp |
| `color` | the letters' colour |
| `anchor` | which point of the text sits at the entity's position (see below) |
| `align` | how the lines of a text of several lines line up: `left`, `center`, `right` |
| `direction` | `auto` (the first strong letter decides: Arabic or Hebrew reads right to left), `ltr` or `rtl` ([below](#right-to-left-and-joined-letters)) |
| `richText` | reads tags in the words: `[b]bold[/b]`, `[color=gold]gold[/color]`, `[icon=coin]` ([below](#rich-text)) |
| `typingSpeed` | letters a second when it types out, one after another (0: all at once; [below](#typing-out)) |
| `typingSound` | a sound played as its letters appear (none: silent) |
| `wrapWidth` | longer lines break at spaces (0: only at new lines) |
| `lineSpacing` | extra pixels between lines |
| `shadow` | a one-pixel drop shadow in this colour (transparent: none) |
| `background` | a box behind the text (transparent: none) |
| `padding` | around the text inside the box |
| `layer` | draw order, like sprites |
| `screen` | part of the screen (the HUD) instead of the world |
| `visible` | drawn or not |

The anchor is one of `top-left`, `top`, `top-right`, `left`, `center`,
`right`, `bottom-left`, `bottom`, `bottom-right` (Studio offers the list).

### In the world

A world text moves with its entity and is drawn among the sprites by its
layer. With anchor `bottom`, a text sits on its entity's position with its
middle: right for a name above a head.

### On the screen (the HUD)

A screen text stays put while the camera moves, and is drawn above the
world (among other screen texts by layer). Its anchor also chooses the point
of the screen it is measured from, and the entity's own position is the
distance from there: anchor `top-right` with position (-6, 6) puts the text
6 pixels in from the top-right corner, whatever the resolution.

In multiplayer, a screen text inside a player's character (a child of the
Player entity) is that player's HUD: only they see it. Other screen texts
are seen by everyone. Studio's Scene view shows screen texts inside the
frame of the game camera, as they will appear.

## Scripts

```lua
local score = World.find("Score")
score.text = "SCORE " .. Game.getScore()  -- what it says
score.textColor = "#ff8000"               -- "#rrggbb" or "#rrggbbaa"
score.visible = false                     -- hides its Text (and its Sprite)
score:set("Text", "size", 24)             -- an outline font's size, in game pixels
```

Only authority scripts change texts; in multiplayer the change is sent to
every player like any other component. The examples' Level Rules script
shows the score in a Text named by its `scoreText` property.

## Rich text

![Words in bold, slanted, underlined, struck through and in colours, in a smooth font, in pixel-art letters and in the built-in letters; coins, tiles and a gem inside texts; a wrapped box; a coloured part of a joined Arabic word](images/rich-text.png)

Turn on a Text's **Rich Text** (`richText`) and its words can change look
in the middle: a **bold** word, a word in gold, a coin picture between two
words. Tags in square brackets say where:

```
Collect [b]5 gems[/b] and find the [color=gold]golden key[/color] [icon=Key]
```

| Tag | What it does |
|---|---|
| `[b]...[/b]` | bold |
| `[i]...[/i]` | slanted (italic) |
| `[u]...[/u]` | a line under the words |
| `[s]...[/s]` | a line through the words |
| `[color=gold]...[/color]` | the words in a colour: a name, or `#rgb`, `#rrggbb`, `#rrggbbaa` (`colour` works too) |
| `[icon=coin]` | a picture of the game, sitting in the line like a letter |
| `[wave]...[/wave]` | the words wave up and down ([text effects](#text-effects)) |
| `[shake]...[/shake]` | the words shake |
| `[pause=1]` | typing out waits a second here ([typing out](#typing-out)) |
| `[speed=2]...[/speed]` | typing out goes twice as fast here (0.5: half as fast) |
| `[[` | a `[` shown as it is |

The colour names are white, black, grey (gray), red, orange, yellow, gold,
green, lime, cyan, blue, purple, pink, brown, silver, magenta and teal.
A colour with see-through (`#ff000080`) is see-through on top of the
text's own: a half-transparent text stays half-transparent.

The rules are forgiving, like a person reading the words:

- Tags may sit inside each other: `[b]bold and [i]both[/i][/b]`.
- A tag left open lasts to the end of the text, across lines.
- Anything in brackets that is not a tag, or a closing tag with nothing
  open (`[/b]` alone), is shown as written: `Score [10]` shows `[10]`.
- Tag names are not case-sensitive (`[B]` is `[b]`).

### Pictures inside texts

`[icon=NAME]` puts a picture of the game in the text, at its own size (a
16 x 16 picture is 16 game pixels; one with [detail](high-resolution.md#detail)
2 is half that). Its middle sits at the middle of the letters, and a picture
taller than the letters makes its line taller. More settings:

| Setting | Example | What it does |
|---|---|---|
| `size` | `[icon=coin size=16]` | the picture this tall in game pixels (its shape kept) |
| `tile` | `[icon=Items tile=3]` | a tile of a tileset (counted from 0, row by row) |
| `rect` | `[icon=Sheet rect=16,0,16,16]` | a part of a picture: x, y, width, height in its pixels (one frame of a sheet) |

A name with spaces goes in quotes: `[icon="Lock Block"]`. Pictures keep
their own colours (a coloured word does not colour them), but they fade
with a see-through text and get its shadow. A name the game has no picture
or tileset for is drawn as a checkerboard, and the player's log says why
once. A text holds at most 64 pictures; a picture is at most 512 pixels.

### How bold and slanted letters are made

Fonts come in one weight. The engine makes bold and slanted letters from
them:

- **Smooth outline fonts**: the letter shapes themselves are made thicker
  (a 24th of the letters' size, holes shrink) or leaned (a fifth of their
  height), then drawn by the engine like any letter: sharp at any size.
- **Pixel-art letters** (bitmap fonts, the built-in font and pixel-art
  outline fonts): a bold letter is drawn twice, one pixel apart (more for
  big fonts); a slanted one has its rows shifted a pixel every four rows.
  They stay crisp pixel art.

Underlines and lines through words are as thick as a 14th of the letters'
size (at least a pixel); the line through goes through the middle of the
small letters (the font's `x`).

Right to left and joined letters work as always: `مر[color=gold]حب[/color]ا`
colours the middle of a joined Arabic word without breaking it apart.

### In Studio

Tick **Rich Text** in the Text's Inspector (or press **Read the Tags** when
Studio sees tags in a plain text). Under the fields:

- **B**, **I**, **U**, **S** put tags around the selected words (with
  nothing selected, at the cursor).
- **Colour** offers the named colours and any other colour.
- **Picture** lists the game's pictures and tilesets (with the tile number
  to use) and puts the tag at the cursor.
- Studio warns about pictures the game does not have.

The Scene view and the game view show rich texts as players see them.

### From scripts

Set the words with tags like any text. A player's name or chat line may
have a `[` in it: `RichText.escape` writes it so it is shown as typed, and
`RichText.plain` gives the words without tags:

```lua
local banner = World.find("Banner")          -- its Text has Rich Text on
banner.text = "[b]" .. RichText.escape(player.playerName) .. "[/b] found [icon=Key]"
print(RichText.plain(banner.text))           -- "Kim found " (no tags, no pictures)
```

In multiplayer, `richText` is sent to every player with the text
(protocol 20). Rich text works the same on phones, tablets and computers,
in the world and on the screen.

## Text effects

![Words waving and shaking in the built-in letters and in a smooth font, a line under waving letters, and a text typing out part way](images/text-effects.png)

In a rich text, words can move: a title that waves, a scared character's
shaking words, a glowing reward that bobs.

```
[wave]Welcome![/wave]  I am [shake]so[/shake] scared.  [wave=4 speed=2]Treasure![/wave]
```

| Tag | What it does |
|---|---|
| `[wave]...[/wave]` | the letters go up and down, one after another, like a wave along the line |
| `[wave=4]` | 4 text pixels up and down (at most 64; without a number, a fifth of the letters' height) |
| `[wave speed=2]` | twice as fast (from just above 0 to 10 times) |
| `[shake]...[/shake]` | each letter jumps to a new place near its own, 15 times a second |
| `[shake=2 speed=0.5]` | 2 text pixels each way, half as often |

Both can be mixed with every other tag: a gold, bold, waving word, a line
under waving letters (the line moves with them), a picture that waves.
The innermost wave counts: `[wave=2]a [wave=5]b[/wave] c[/wave]`.

Things to know:

- The text is laid out first, as if nothing moved: moving letters never
  push other words around or make the box bigger. Leave room above and
  below a waving line.
- Letters of pixel fonts (the built-in letters, bitmap fonts, pixel-art
  outline fonts) move by whole pixels of the font, so they stay sharp.
  Smooth fonts move smoothly.
- Moving letters follow the game's clock for effects: they stop while the
  game is paused, and every player's device moves them by itself (nothing
  is sent over the network for them). Players see the same wave, not
  necessarily at the same moment.
- A text with moving letters is drawn again every frame, which costs a
  little more on phones than a still one.

## Typing out

Set a Text's **typing speed** (`typingSpeed`) above 0 and its letters
appear one after another, that many a second, like a character talking.
This works for plain texts and rich texts alike. In a rich text,
`[pause=N]` waits N seconds (at most 10; `[pause]` alone is half a
second) and `[speed=N]...[/speed]` types those words N times as fast
(0.05 to 20):

```
Hello there...[pause=1] [speed=0.3]I have been waiting[/speed] for [wave]you[/wave].
```

- A text starts typing when it appears: when the scene starts, when a
  prefab is spawned, when a script makes it.
- **Changing the words types them again from the start.** Setting the same
  words again changes nothing.
- The whole text is laid out first, so words do not jump to the next line
  while they type, and the box behind it (`background`) has its full size
  from the start.
- A **typing sound** (`typingSound`) plays as letters appear (not for
  spaces), at most 20 times a second. Each player's device makes the sound
  itself from what it shows, so nothing extra is sent over the network.
  A world text's sound comes from where the text is; a screen text's
  sound is heard everywhere.
- In multiplayer, the words, the speed and when typing started are sent
  with the text (protocol 21); every player sees it type at the same game
  time. A client script's own texts type out on that device.

### Typing from scripts

```lua
local talk = World.find("Talk")
talk.text = "Hello! [pause=0.5]Welcome to the island."   -- types out from the start

function Talker:Tick()
    if Input.pressed("talk") then
        if talk:isTyping() then
            talk:skipTyping()        -- show the rest at once
        else
            talk.text = nextLine()   -- the next line types out
        end
    end
end
```

| Method | What it does |
|---|---|
| `entity:isTyping()` | true while letters are still to come (or a `[pause]` after the last one) |
| `entity:skipTyping()` | shows the whole text now, until its words change |
| `entity:restartTyping()` | types the same words again from the first letter |

### Typing in Studio

The Text's Inspector has buttons for the effect tags under the rich text
buttons: **Wave**, **Shake** and **Slow** (`[speed=0.5]`) go around the
selected words, **Pause** puts `[pause=0.5]` at the cursor.

While you edit, texts are shown whole in the Scene view. Press **Preview
Typing** (under the fields of a Text with a typing speed) and every text
that types out does so in the Scene view, as in the game; **Show Whole**
stops it. Pressing **Play** types texts out as the game does, with their
sounds.

## Fonts

### The built-in font

Every game has **Pixel Default**, an 8-pixel font baked from
[Press Start 2P](https://github.com/google/fonts/tree/main/ofl/pressstart2p)
by The Press Start 2P Project Authors, used under the SIL Open Font
License 1.1 (`engine/render/fonts/OFL.txt`). It has the Latin letters
(with Latin-1 and Latin Extended-A accents), Greek and Cyrillic. It is
compiled into the engine, so a game needs no files for it. Its lines are 10
pixels apart.

### Outline fonts

![Inter at many sizes, kerned pairs, Swedish and Russian letters, a wrapped text, and Press Start 2P as a pixel-art outline font at 8 and 16 pixels](images/outline-fonts.png)

Import a `.ttf` or `.otf` file in Studio (**Assets > Import**, or drop the
file on Studio) and choose **Outline font (any size)**. Studio keeps the
shapes of the letters in one file, `fonts/<name>.pxfont`, and every text can
then ask for its own `size`: 7 pixels for small print, 20 for a title, 80
for a "GAME OVER". The engine draws each letter itself the first time it is
needed at a size, into a picture of letters kept while the game runs, so:

- letters are **sharp on every screen**: a smooth outline font is drawn at
  the screen's own pixels (a 320 x 180 game on a phone that shows each game
  pixel as 3 screen pixels gets letters drawn 3 times as large, not a small
  picture made blurry);
- **kerning** is kept: pairs such as `AV`, `To` or `Wa` sit as close as the
  font's designer wanted (Studio's **Kerning** box), in every script;
- **pixel art** fonts stay crisp: tick **Pixel art** and every pixel is
  fully on or off at the game's own pixels, with letters, spaces and
  kerning on whole pixels (Press Start 2P at 8 or 16 pixels looks exactly
  like a pixel font);
- every renderer, phone and computer draws the **same letters**: plain
  arithmetic in the engine, no graphics chip and no system font code.

The size Studio asks for is the size texts use when they ask for none (and
the size the engine's own words use, below). Studio also asks which
characters to keep: Latin, Greek and Cyrillic; accents as separate marks;
Arabic; Hebrew; or everything in the font. It ticks the writing systems the
font is made for and shows how many characters of each it has (Chinese,
Japanese and Korean: [below](#chinese-japanese-and-korean)). A text that grows
smoothly (a size tweened from 10 to 40) gets a picture for each whole size
it passes; pictures not drawn for two seconds are let go.

From the command line:

    px-headless --import-font MyFont.ttf --output fonts/myfont.pxfont [--size 16] [--pixel] [--threshold 128] [--characters 20-7E,A0-FF|all] [--no-shaping] [--no-kerning]

(add it to `project.json` as a `font` asset; `--characters` takes
hexadecimal characters and ranges, or `all`, `--threshold` is how much of a
pixel a pixel-art letter must cover to be on, `--no-shaping` leaves out the
font's rules for joined letters and marks, `--no-kerning` its kerning).
`--shape TEXT [--direction auto|ltr|rtl]` also prints how the engine shapes
each line of TEXT with the font (to compare with other shapers).

### Right-to-left and joined letters

![Arabic with joined letters, lam-alef and vowel marks, Hebrew with points, a wrapped Arabic sentence aligned right, and a number inside Arabic, all in Noto Sans outline fonts](images/right-to-left.png)

Arabic and Hebrew read **right to left**, and Arabic letters **join**: each
letter has up to four shapes (alone, at the start of a word, in the middle,
at the end), lam and alef become one letter (لا), and vowel marks sit on
the letters they belong to. Outline fonts carry the font's own rules for
all of this (OpenType's GSUB, GPOS and GDEF tables), compiled by Studio
into the `.pxfont` file; the engine applies them itself, the same way on
every device, so a game needs nothing more than a font made for the
language and the text:

- **Direction.** Each paragraph reads in the direction of its first strong
  letter (`direction` `auto`), or as the Text says (`ltr`, `rtl`). Inside
  it, words of the other direction and numbers keep their own order:
  `النتيجة 120 نقطة` shows 120 left to right inside the Arabic. This is
  Unicode's bidirectional algorithm, checked against all of Unicode's
  test cases. Brackets turn round in right-to-left text.
- **Joined letters.** Arabic letters take their joined shapes, with the
  font's ligatures and the zero-width joiner and non-joiner (U+200D,
  U+200C) respected. A font without the rules (or imported with
  `--no-shaping`) still joins Arabic if it has Unicode's ready-made joined
  shapes, as many older fonts do.
- **Marks.** Accents, Arabic vowels and Hebrew points are put on their
  letters where the font says (marks on marks too), and kept with their
  letter when a line breaks.
- **Ligatures and kerning.** The font's standard ligatures (such as "fi"
  in many Latin fonts) and kerning in every script.
- **Lines.** Long texts wrap at spaces as before; each line is then shown
  in reading order, right to left in a right-to-left paragraph. A text's
  `align` is kept as it is: a right-to-left text usually wants `right`.
- **Bitmap and pixel fonts.** Bitmap fonts get the reading order and the
  turned brackets too (one picture a character, no joining); texts with
  only left-to-right letters are laid out exactly as before.

The engine's shaping is checked against HarfBuzz (the shaper browsers use)
on Arabic, Hebrew and Latin texts: the same letters, the same places. Find
fonts made for a language (Noto has one for nearly every script) and
import them; the [fonts test scene](test-games.md) shows Noto Sans Arabic
and Noto Sans Hebrew, and the top-down example has a pixel-art Arabic sign.

### Indic and South-East Asian scripts

![Devanagari with a reph and joined consonants, Thai with tone marks over vowels, Khmer with a consonant written under another, and Sinhala's joined shri, in Noto Sans outline fonts](images/indic-scripts.png)

The scripts of India and South-East Asia (Hindi and the other Indian
languages, Sinhala, Thai, Lao, Khmer, Burmese, Balinese and many more)
are not written one letter after another. Letters **combine** into new
shapes, and some are **drawn somewhere else** than where they are typed:

- In Hindi, `कि` is typed KA then the vowel sign I, but the vowel sign is
  drawn **before** KA. `र्` at the start of a cluster becomes a small hook
  (the reph) drawn **above** the end of the cluster: `धर्म`. Consonants
  joined by a virama (्) become one shape: `क्ष`, `त्र`.
- Tamil, Bengali and Malayalam vowel signs can wrap round their consonant
  (drawn partly before, partly after).
- In Thai, tone marks sit above vowel marks (`น้ำ`), and SARA AM splits
  into a ring above and a vowel after.
- In Khmer and Burmese, a consonant can be written **under** another
  (`ស្រី`), and Burmese's medial RA wraps round its consonant (`ကြ`).

The engine does all of this as HarfBuzz 8.3 does, with its five shapers
for these scripts (Indic, Khmer, Myanmar, Thai and Lao, and the Universal
Shaping Engine for the rest), using the font's own rules. You only need a
font made for the language: import it with **its writing system ticked**
in the Import Font window (an outline font, with "The font's rules" on)
and type the text as people type it.

- **A cluster stays together.** A consonant with its vowel signs and
  marks is one cluster: a line never breaks inside it, and it is drawn as
  the font says.
- **A sign without its letter** (a vowel sign at the start of a word, for
  example) is shown on a dotted circle `◌`, as in browsers, so a typing
  mistake is easy to see.
- **The joiners** (U+200D zero-width joiner, U+200C non-joiner) choose
  between joined and separate forms, as the language needs: `ශ්‍රී` in
  Sinhala.
- **Only outline fonts.** A bitmap font has one picture a character, so it
  cannot combine letters: Studio does not offer these writing systems for
  bitmap fonts.
- **Pixel art too.** An outline font imported as pixel art keeps the rules:
  the top-down example's welcome sign has a Hindi line in a pixel-art
  Noto Sans Devanagari next to its Arabic one.

The engine's shaping was compared with HarfBuzz 8.3 on 20 000 random texts
in each of Devanagari, Bengali, Gurmukhi, Gujarati, Oriya, Tamil, Telugu,
Kannada, Malayalam, Sinhala, Thai, Lao, Khmer, Myanmar, Balinese and
Javanese: the same letters, in the same places, in the same clusters, every
time. The tests keep 400 texts of each of 15 of them (with Noto Sans fonts in
`third_party/fonts/noto`). The [fonts test scene](test-games.md) shows
Devanagari, Thai, Khmer and Sinhala.

### Chinese, Japanese and Korean

![A line in Inter whose Chinese, Japanese and Korean letters come from Noto Sans SC and KR, a Chinese sentence wrapped between its characters, and the top-down example's pixel-art welcome sign](images/chinese-japanese-korean.png)

Chinese, Japanese and Korean fonts have tens of thousands of letters (Noto
Sans SC has 31 036), and a game usually needs a few hundred of them. The
engine copes with both:

- **Keep only what the game uses.** In the Import Font window, tick
  **Characters the game's texts and scripts use**: Studio reads every scene,
  prefab and script of the game and keeps just those characters (it shows
  how many there are, and how many the font has). A sign with two words
  makes a font of a few kilobytes. Add the common sets too when players
  type in chat or the game builds texts from parts:
  - **Chinese, simplified**: 3755 common characters (GB 2312 level 1), or
    all 6763;
  - **Chinese, traditional**: 5401 common characters (Big5 level 1);
  - **Japanese**: kana, and 2965 common kanji (JIS level 1), or 6355;
  - **Korean**: 2350 common Hangul syllables (KS X 1001), or all 11 172;
  - Chinese, Japanese and Korean punctuation and full-width letters.

  The sets marked "all" are never ticked by themselves: a whole font is
  several megabytes, which players download with the game (see
  [performance.md](performance.md#budgets)).
- **Big fonts open quickly.** The `.pxfont` file packs each letter's shape
  into a few bytes (version 3, about half the size of before), and the
  engine unpacks a letter only when a text first needs it.
- **Letters drawn as needed.** As for every outline font, each letter is
  drawn the first time it is shown at a size. When a size's picture of
  letters is full (4096 x 4096 pixels: thousands of letters),
  the engine starts it again with only the letters on screen, so a game can
  show any number of different characters over time.
- **No rules needed.** These scripts are written one letter after another
  (no joining), so a font's rules matter less; kerning and the font's
  full-width forms are kept.
- **Pixel art too.** Import with **Pixel art** ticked: the top-down
  example's welcome sign says 欢迎 ようこそ 환영 in pixel-art Noto Sans SC
  and KR next to its Arabic and Hindi lines. Chinese characters need about
  12 game pixels to be readable.

The repository has Noto Sans SC (Simplified Chinese, with Japanese kana)
and Noto Sans KR (Korean, with kana and 8 000 Chinese characters) in
`third_party/fonts/noto`. For Japanese texts use a Japanese font (Noto Sans
JP), and for Traditional Chinese a Traditional one (Noto Sans TC): the same
character is drawn a little differently in each country.

Vertical writing (top to bottom, as in some Japanese books) is not offered.

### Fallback fonts

One font rarely has every letter: Inter has no Chinese, Noto Sans Arabic
has no Latin letters. A game can list **fonts for other writing systems** in
**Project Settings** (`settings.display.fallbackFonts`): when a text's own
font lacks a letter, the engine draws it from the first font in the list
that has it, on the text's own line, at the text's size and with the text's
colour. So a scoreboard in Inter can show a player's Korean name, and the
chat (in the small pixel font) shows Chinese.

- Only **outline fonts** can stand in (at most 8, tried in their order).
- Each letter goes to one font; accents and marks stay with the letter
  before them, and the font's rules work inside each font's part of the
  line.
- The fallback font's letters sit on the text's baseline; a font with taller
  or shorter letters looks a little different next to the text's own.
- The engine's own words and the player's chat use them too, and Studio's
  Scene view shows them. Studio's own text boxes (Inspector,
  Explorer) draw letters its interface font lacks from the computer's own
  fonts (Microsoft YaHei, Malgun Gothic and others on Windows; Noto or
  WenQuanYi on Linux), without joining or right-to-left order.
- Without a fallback font, missing letters show as `?` (missing marks show
  as nothing).

### Where lines break

A text with a **wrap width** breaks into lines where Unicode's line
breaking rules (UAX #14, Unicode 15.1) allow, as browsers do:

- English and most languages break **after spaces and hyphens**
  (`well-` / `known`); "$1.50", "12:30" and "3.14" stay whole.
- Chinese and Japanese break **between any two characters**, but a line
  never starts with a closing mark (`。`, `，`, `」`, `ー`, small kana such as
  `ょ`) and never ends with an opening one (`「`, `（`).
- Korean, which writes spaces between words, breaks at spaces.
- A word longer than the line breaks where it must.
- Thai, Lao, Khmer and Burmese write words without spaces; breaking between
  their words needs a dictionary, so they break only at spaces.
- A line separator (U+2028) always starts a new line.

The engine passes all 10 274 of Unicode's own line breaking tests
(`third_party/unicode`).

### The engine's own words

The engine writes a few words on the game's screen itself: the objective
line (`Game.setObjective`), the control hints at the start, "LEVEL
COMPLETE!", the number of players online and the touch buttons' labels.
They use the small pixel font unless the game chooses one of its fonts in
**Project Settings > Font of the engine's words** (`settings.display.uiFont`):
an outline font is drawn at the size of those words (letters about as tall
as the pixel font's) and sharp on every screen. A touch button's word is
only a few game pixels tall, so a pixel-art outline font is drawn there
at the screen's pixels instead of the game's. A bitmap font chosen here
is scaled to that size (the touch buttons keep the pixel font). The player's own menu, chat and notices keep the
player's font.

### Bitmap fonts

Choose **Bitmap font (one size)** when importing. Studio asks for a size in pixels
and whether the edges are smooth, then makes two assets in `fonts/`: the
letters as a picture (a texture asset) and the font (`*.font.json`) that
says where each letter is. Pixel mode turns every pixel fully on or off,
which keeps pixel fonts crisp at any scale; smooth mode keeps soft edges, for
fonts shown at the size they were made at. The letters made are Latin
(ASCII, Latin-1, Latin Extended-A), Greek, Cyrillic and a few punctuation
marks; the font's own name and the file are written into the font as its
source. Check that the font's licence allows embedding it in a game.

**Detail** (1x to 4x in Studio) makes the letters that many times larger in
the picture and draws them at the size you asked for: a 24-pixel font with
2x detail is a 48-pixel picture of letters, drawn as large as a 24-pixel
font. Screens that show the game larger than its own size (most phones)
then get sharp letters instead of blurry ones. In a game with the Smooth
look, Studio starts at smooth edges and 2x detail
([high-resolution.md](high-resolution.md#detail)).

From the command line:

    px-headless --bake-font MyFont.ttf --size 16 --output fonts/myfont [--smooth] [--line-height 18] [--detail 2]

writes `fonts/myfont.png` and `fonts/myfont.font.json` (add both to
`project.json`: a texture, then a font naming it with `"texture"`).

Characters a font lacks are shown as `?`, and so is broken UTF-8.

### The font file

```json
{
  "format": "px.font",
  "formatVersion": 1,
  "texture": "a texture asset id",
  "size": 8,
  "lineHeight": 10,
  "ascent": 8,
  "source": "what it was made from",
  "glyphs": [[65, 108, 19, 7, 7, 0, 0, 8]]
}
```

Each glyph is `[codepoint, x, y, width, height, offsetX, offsetY, advance]`:
the letter's rectangle in the texture, where its top-left goes relative to
the pen at the top of the line, and how far the pen then moves. Fonts have at
most 20000 glyphs and sizes up to 1024 pixels.

A font made with more detail has `"detail": 2` (1 to 8; written only when
not 1). All its sizes are then in the picture's pixels, and the text is laid
out with each of them divided by the detail.

### The outline font file

`*.pxfont` files start with `PXOF` and a version (3), then the font's
measurements in font units (units per em, ascent, descent, line gap),
whether it is smooth, its pixel-art threshold, its own size, the source
text, each letter (how far the pen moves, the box around it, what kind of
letter it is, its outline as moves, lines and quadratic curves, packed into
small numbers), which
letter each character shows, and the font's rules for joining, ligatures,
marks and kerning; numbers are little-endian. Engines read it strictly:
everything in order, every letter and rule a number names must exist,
every point inside its letter's box, at most 65 535 letters and 4 096
outline steps a letter, 32 MiB, nothing after the end; anything else
refuses the file with a message that names it. Version 1 (0.47.0) and
version 2 (0.47.1, 0.47.2) files are still read. See [project-format.md](project-format.md#outline-fonts).

## Why games carry no font files

Games never carry TrueType or OpenType files. Font files are complicated
programs for a rasterizer, and stb_truetype (which bakes fonts in Studio and
`px-headless --bake-font`) is not made for files from strangers. Players'
devices only read a picture and a list of rectangles; the upload check
checks every rectangle is inside its picture, and the picture is stored
again as PNG like every image. Outline fonts keep that rule: Studio reads
the font file on the creator's computer and writes only the letters'
outlines in the engine's own small format, which players' devices read
with a strict decoder (tested with damaged files) and draw with the
engine's own code. See [security.md](security.md).

## Limitations

- A bitmap font has one size (make another for another size, or use an
  outline font).
- Rich text's bold and slanted letters are made from the font (a font's
  own bold file, imported as another font, looks better; one text cannot
  switch fonts in the middle). Pictures in texts do not animate, and texts
  of other parts of the game (the chat, the objective line, Buttons) do not
  read tags.
- The built-in pixel font has no Chinese, Japanese or Korean letters: list
  an outline font as a [fallback font](#fallback-fonts). Vertical writing
  is not offered.
- Indian and South-East Asian scripts were checked with Noto Sans fonts;
  a font made for an older way of writing a script (before OpenType's
  newer Indic rules) is shaped as HarfBuzz does, but untried. Thai, Lao,
  Khmer and Burmese write without spaces between words: lines break only
  at spaces (breaking between words there needs a dictionary).
- Letters no font of the game has are shown as `?` (or nothing, for a
  missing accent). Fallback fonts follow the list's order, not the
  text's language (a Japanese name in a list that starts with a Chinese
  font is drawn in the Chinese font's style).
- `align` does not follow the direction by itself.
- Vertical writing and the font's optional features (small capitals,
  old-style numbers, stylistic sets) are not offered.
- Outline fonts' letters are drawn on the processor the first time each is
  needed at a size (a few milliseconds for a whole alphabet); a size's
  picture of letters stops growing at 4096 x 4096 pixels.
- Texts do not rotate with their entity.
- Waving and shaking letters move by themselves on each device (not at
  the same moment for every player). There are no other effects yet (no
  rainbow colours, no letters fading in one by one), and the chat, the
  objective line and Buttons do not wave or type out.
- Typing out shows a letter at a time; a word made of joined letters
  (Arabic) or a syllable of an Indian script appears as a whole when its
  first letter's turn comes.
- Clicking a text in the Scene view selects it by its position handle, not
  by its letters.
- The player's own menu, chat and notices always use the small pixel font
  (the engine's words on the game's screen can use the game's font, above).

# Chat

Players can talk while they play together: type a message, or pick a quick
phrase. The game's creator decides what players may say, and everything
said is checked and cleaned where the game is decided (the server, or your
own computer when playing alone), so a changed game cannot get around it.

![Chat in a game: two lines, one with a phone number hidden, and a message being typed](images/chat.png)

Status: implemented in Milestone 24 (version 0.24). Verified on Linux (unit
tests; a server and players over the loopback network; real game servers
started by the platform, with a report reaching its moderators; two player
windows typing with real keys and clicking names; Studio driven with the
mouse and keyboard) and in CI on Windows and macOS.

## For players

| | |
|---|---|
| **Enter** | Opens the chat box. Type, then **Enter** to send; **Esc** closes it without sending. |
| **Tab** | Opens the **quick phrases** ("Hi!", "Good game!", "Follow me!"...): **Up**/**Down**, then **Enter**, or click one. In the box, **Tab** switches between typing and the phrases. |
| **Chat** button | On a touch screen, at the top left: opens the box and the phone's keyboard. |
| Click a **name** | In the open chat: **Mute** (you no longer see what they say in this game) or **Report** (the moderators get what they said). |
| `/mute Name`, `/unmute Name`, `/report Name why`, `/help` | The same, typed. |

While the box is open, your keys go to the chat, not the game. The last
lines show over the game for 10 seconds; open the box to see more.

### On phones

![Typing on a phone: the box at the top of the screen, with Send](images/chat-on-phone.png)

The **Chat** button opens the box at the **top** of the screen, where the
phone's keyboard does not cover it, with the latest lines under it and a
**Send** button (the keyboard's Enter sends too). The keyboard starts
sentences with a capital and may suggest and correct words: the word it is
still putting together shows underlined, and is sent with the rest.
Putting the keyboard away (or the back button) closes the box. While the
box is open the touch controls and the pause button do nothing.

**What you cannot say**: words on the platform's [word list](website.md#the-word-list)
become `####`, and so do links, email addresses and phone numbers (numbers of
7 digits or more), so nobody can be sent somewhere or contacted outside the
game. A message is at most 200 characters, and you can send 3 in any 5
seconds (*Wait a moment before you say more*).

**Blocking**: someone you blocked on the website or in the launcher is not
put on your game servers, and if you still end up playing together, the
server passes no chat between you.

**Reporting**: a report goes with what that player said lately, as the game
server heard it (not as anyone's computer shows it), to the platform's
moderators, beside reports made on the website. Each player can send 3
reports a minute.

## For creators

Click **Chat** in the Explorer. Its page in Properties has the game's chat
settings (they are kept in `project.json`):

| What players may say | |
|---|---|
| **Anything** (the default) | Whatever they type, cleaned as above, and the quick phrases. |
| **Quick phrases only** | Only the phrases on this page. The safest choice for a game for young players: nothing can be typed. |
| **Nothing (chat off)** | No chat box. Lines from the game's scripts still show. |

**Quick phrases**: the default ones, or your own (*Write your own*): up to
24 phrases of up to 40 characters, for example the commands of your game.

**In Studio**, while the game plays, the Output panel has a *Say in chat*
box: what you type goes into the game's chat as if a player said it, and
chat lines show in Output.

### Chat in scripts

Server scripts can speak in the chat and hear what players say (the [API
reference](scripting-api.md#chat)):

```lua
-- In Server Scripts: a chat command.
local Commands = {}

function Commands:Start()
    Chat.send("Welcome! Type /coins to count the coins.")
    Chat.onMessage(function(player, text)
        if text == "/coins" then
            Chat.sendTo(player, "Coins left: " .. #World.findWithTag("coin"))
        end
    end)
end

return Commands
```

| | |
|---|---|
| `Chat.send(text)` | A line from the game to everyone (shown in yellow). |
| `Chat.sendTo(player, text)` | A line from the game to one player. |
| `Chat.onMessage(function(player, text) ... end)` | Called with each message players send, as others see it (hidden words already `#`). Returns an id for `Events.off`. |

Lines from scripts go through the word list too. Client scripts do not
see the chat.

## For operators

The word list for chat is the website's: the built-in list
(`engine/runtime/data/blocked-words.txt`) plus `blocked-words.txt` in the
platform's data folder, which the platform gives each game server it starts
(`px-server --blocked-words FILE`). A server you run yourself takes the
same option. Without a platform, reports are written to the server's log.

## How it works

The player's program sends what was typed (`ChatSay`); the server checks it
against the game's settings and the limits, cleans it (the word list,
contact details, at most 200 bytes), gives it to the scripts and sends the
line (`ChatLine`) to every player except those where one blocked the other
(the platform's join ticket lists whom each player blocked). A refusal comes
back as a note only for the sender. Reports (`ChatReport`) carry only the
reported player's number and the reason; the server adds what that player
said (it keeps their last 20 lines) and sends it to the platform with its
server key. Playing alone, the same session code does all of it on your
computer. Design and rationale: [ADR 0049](adr/0049-chat.md).

## Limitations

- Chat lines are not shown over characters' heads (no speech bubbles).
- There is no team chat; a game can make one with `Chat.onMessage` and
  `Chat.sendTo`.
- Mutes last for the game you are in; block someone to keep them away.
- The word list matches whole words in Latin letters (with look-alikes such
  as `b4d`); it is a first line of defence, and reports do the rest.
- Voice chat is not planned for now.

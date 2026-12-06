# ADR 0057: The website on phones: touch sizes only for touch, safe areas, keyboard hints and a phone audit in CI

- Status: Accepted
- Date: 2026-12-06

## Context

Milestone 32: "The website on phones: every page works on a phone screen,
with signing in and typing." The website (`services/platform/web`) already
had a narrow layout (the sidebar behind **☰**, the top bar wrapping), and
`website_test.js` ran a phone-sized window. But nothing checked every page:
a first audit of every page and dialog on four phones found more than 3000
problems. Buttons and links were 24 to 36 pixels tall (Apple asks 44
points), fields had 14-pixel text (an iPhone zooms the page in when a field
with text under 16 pixels is tapped), the page was drawn under the Dynamic
Island and the home bar (`viewport-fit=cover` without safe-area padding),
rows of tabs and slots squeezed into tiny buttons, the account menu went
past the screen's left edge on narrow phones, and the phone keyboard showed
the wrong keys (a capital first letter in names, no **Next**/**Go**).

## Decision

1. **Touch sizes only on touch screens.** Every tap target is at least 44 x
   44 CSS pixels and fields have 16-pixel text inside `@media (pointer:
   coarse)`. Computers with a mouse keep the denser controls they had, so
   nothing that works today changes there. Links inside a sentence keep
   their size (as Apple's and the WCAG guides allow), stand-alone links get
   the height.
2. **Safe areas.** The top bar, the page and the sidebar pad with
   `env(safe-area-inset-*)`, upright and sideways.
3. **Rows that do not fit scroll sideways** (avatar slots, search tabs,
   item kinds) instead of shrinking or wrapping into many lines.
4. **Keyboard hints in the HTML**: `enterkeyhint` (next, go, search,
   send, done), `autocapitalize="none"`/`autocorrect="off"` for names and
   emails, `inputmode="numeric"` for amounts, `autocomplete` for sign in.
   **Enter** in the name field moves to the password when it is empty. When
   the visual viewport shrinks (the keyboard), a focused field outside it is
   scrolled into view.
5. **Menus stay on the screen**: the account menu is moved in when it would
   pass an edge (it is lined up with a button that moves when the top bar
   wraps).
6. **A phone audit in CI** (`tools/browser/phone_test.sh`, Browser
   cross-play job): Playwright with touch and mobile emulation on an iPhone
   14 Pro (safe areas emulated with the DevTools protocol, upright and
   sideways), an iPhone SE, an Android phone (upright and sideways) and a
   320-point phone. It seeds a website with friends, messages, a community,
   a report and purchases, visits every page and dialog as a visitor and as
   the administrator, and checks overflow, tap sizes, field and text sizes,
   the notch and home bar (by what is actually seen at those points, after
   scrolling), dialogs fitting, and fields staying above a simulated
   keyboard. It makes an account and logs in by typing.

## Consequences

- Phones get a website that is comfortable with a thumb; computers look
  as before.
- New pages and dialogs are checked automatically: a too-small button or a
  row wider than the screen fails CI with the page, the element and its
  size.
- The audit is an emulation: real iPhone Safari and Android Chrome
  (keyboard behaviour, safe areas, text zoom) have not been tried. The CI
  step installs its own, newer Playwright (1.63) because the one the other
  browser tests pin (1.49) cannot emulate safe areas; with an older browser
  the notch checks are skipped with a note.
- The simulated keyboard is a smaller window, not a real keyboard covering
  the page.

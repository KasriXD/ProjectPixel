# CLAUDE.md: everything a new session needs

This file is the hand-off between chat sessions. It explains the project,
the founder, the rules we work by, how a milestone is done and verified, how
the code and CI fit together, and what was learned the hard way. **Read it
all before doing anything.** Then read the parts of `ROADMAP.md`,
`ARCHITECTURE.md`, `CONTRIBUTING.md` and `docs/` that the task touches.

Last updated: 2026-12-25, after Milestone 50 (v0.50.0). **Next: Milestone 51.**
Update this file whenever a rule, a habit or the state changes (at least
the "Where we are" section after every milestone).

---

## 1. The project in one paragraph

**Project Pixel** (working title; code prefix `px`) is a 2D user-generated
game platform like Roblox, for 2D: a C++20 engine, a creator app (**Studio**),
a player app (**px-player**, which is also the launcher, the Android app,
the iPhone app and the browser player), a dedicated game server
(**px-server**), a headless runner for tests and bots (**px-headless**) and
the online platform service with its website (**px-platform**). Games are
scripted in sandboxed **Luau** (and visual scripts compiled to Luau),
multiplayer is server-authoritative with prediction, and everything is
built with CMake. The vision is in `PROJECT_VISION.md`. The repository is
`KasriXD/ProjectPixel` on GitHub (branch `main`).

## 2. The founder (the user)

- He is the founder and product owner. Not a programmer: **write to him in
  plain, simple language**, no jargon unless he uses it. Casual tone is fine.
- He lives in Sweden (Europe/Stockholm). Translations start with Swedish
  (Milestone 139).
- **His phone is an iPhone 14 Pro** (2556 x 1179, Dynamic Island). His
  computer is a **Windows 11 PC**. He has **no Mac**.
- **His usage is limited.** Keep replies short, don't narrate every step,
  don't spawn sub-agents unless he asks, don't repeat things he can read.
- He drives the work by writing **"Next milestone."**: do the next undone
  milestone from the list (section 4) completely, start to finish, without
  asking questions (decide sensibly, note the decision). One milestone per
  "Next milestone.". If he was stopped by a usage limit mid-milestone and
  writes again, continue where it stopped.
- He may ask side questions between milestones: answer them briefly.

### The report after each milestone (his format, agreed 2026-12-06)

Short. Only:

1. **Changes made**: what was implemented, in plain words (a short list).
2. **Big limitations and risks**: only the really big ones.
3. **Results**: a quick, simple line or two (tests, CI, what was tried).

No "how to test" section, no long per-configuration tables, no recap of
steps. Mention the version released. If something important is pending
from him (an account, a decision), say so in one line at the end.

## 3. Founder decisions (2026-12-05) and the goal

The goal: Project Pixel can make **every kind of 2D game, and some 2.5D**,
not only pixel games: the kinds on Steam's most popular 2D lists (Terraria,
Stardew Valley, Hollow Knight, Celeste, Undertale, Vampire Survivors,
Balatro, RimWorld, Cuphead, Age of Empires II...), on **phones as well as
computers**, with a stronger website. **Launch (real servers, real money)
waits until the list is done.**

- Games are made for the Project Pixel platform and played on it; **no
  export to stand-alone apps**. **Creators own the IP of their games**: they
  may make the same game with the same assets in any other engine.
- **Mobile is most players: every milestone works on phones.**
- **On hold:** launch, voice chat, and making games on a phone or in a
  browser.
- **Nothing that costs real money before launch (2026-12-06).** Paid
  accounts and services (the Apple Developer Program, app stores, servers,
  domains, paid APIs) wait until launch. Do the free part of a milestone,
  and note the paid part as waiting for launch; don't ask him to pay.
- **Out of reach by choice:** games whose core is a special engine of its
  own (Noita's every-pixel simulation, Factorio's scale) and true 3D
  (Inscryption). The 2.5D milestones cover fake depth only.

## 4. The milestone list and the rules

The list is in `ROADMAP.md`, section **"Next milestones: the ultimate 2D
platform (agreed 2026-12-05)"**: Milestones **25 to 144**, grouped (Mobile,
Measuring, Drawing, Physics, Animation and assets, Game systems, Scale,
Multiplayer and input, Audio, Creators' tools, Stability and reach, The
check). Website milestones are marked **(W)**. Done ones are marked
`(**Done**)`. Milestones 0 to 24 were done before this list (their
sections are earlier in ROADMAP.md).

**Rules for every milestone** (from ROADMAP.md; follow them exactly):

1. It works on phones (Android and iPhone) as well as on computers, or it
   is not done.
2. Pixel games stay a first-class mode: nothing that works today gets worse.
3. Each feature comes with **Studio tools, docs, tests and an example**.
4. The test games (Milestones 34 and 35, once they exist) keep passing, and
   get the new feature where it fits.
5. Verified as before: all tests, ASan+UBSan, the Windows build, real-input
   runs, CI; then the concise report.
6. **Splitting never cuts anything.** Big features are split into parts so
   each gets full attention; nothing is dropped or simplified to make a
   part smaller. Each part is finished and usable on its own, a part comes
   only after the parts it builds on, and a part that turns out too big is
   split again, never trimmed.

Standing discipline: **inspect before changing; build and test after
changing; never claim a result that was not tested** (say "untested" or
"not tried" plainly). Read the code and the relevant ADRs first.

## 5. Where we are (update after every milestone)

- **Version 0.50.0.** Milestones 0-50 are done (47 Fonts in four
  parts: 47a-47d, ADR 0072-0075; 48 in two: 48a rich text, ADR 0076, and
  48b text effects, ADR 0077; 49 in two: 49a groups on the website, ADR
  0078, and 49b groups for creators and in games, ADR 0079; 50 real
  physics, ADR 0080). **Next: Milestone 51 "Physics queries and
  scripts"** (v0.51.0; see the pointers below). The four test games are
  permanent checks, also on phones (rule 4).
- **The real-iPhone test app (TestFlight) waits for launch**: it needs a
  paid Apple Developer account, and he has an iPhone 14 Pro and no Mac
  (his decision, 2026-12-06). The Android test app is the CI artifact
  `android-apk`.
- Recent milestones, so you know what exists:
  - **50 Real physics: bodies and shapes** (ADR 0080, docs/physics.md):
    **Box2D 3.2.0** vendored unchanged in `third_party/box2d` (commit
    `178495ba...`; `python3 tools/update_box2d.py` fetches and checks it;
    our own `CMakeLists.txt` there: `-ffp-contract=off`, `/fp:precise`,
    Debug at -O2, `BOX2D_DISABLE_SIMD` in browsers). `engine/physics`:
    `Shapes.hpp` (`Convex{points[8], count, radius}`, `boxShape`,
    `circleShape`, `capsuleShape`, `placedAt`, `gapBetween`, `overlaps`,
    `sweep`, `rayAgainst`, `convexPieces`, `convexHull`, `simplified`,
    `uprightBox` = "it is an upright box: exact rect maths"),
    `RigidWorld.hpp` (the only user of Box2D; its owner says all there is
    before each `step`: `solid`, `character`, `body(owner, settings, state,
    pieces, carried)`, `push`, `weighDown`; owner = entity index + 1, 0 =
    tiles; `forget`, `passingThrough`; state that differs from what the last
    step left = put there by its owner; 16 px = 1 m, 480 small steps a
    second), `Mover.cpp` (`CollisionWorld::moveShape`: characters of every
    shape, slopes to 50 degrees `kSteepest`; box among boxes = the old
    arithmetic digit for digit). `engine/core` Math: `Turn`, `turnOf`
    (exact at quarter turns), `angleOf`, `wrapAngle`, `boundsAround`.
    `engine/scene` now depends on physics: `Colliders.hpp` is the one place
    that says where colliders are (`collidersOn`, `appendColliders`,
    `bodyOf`, `appendBodyPieces`; **`ColliderFinder`** = the same answers
    for loops over all entities; `Registry::all<T>()`).
    Components: `CircleCollider{radius, offset, isTrigger}`,
    `CapsuleCollider{size, offset, isTrigger, upright}`,
    `PolygonCollider{points 3..64, offset, isTrigger, oneWay, upright}`
    (new `FieldKind::PointList`), `BoxCollider.upright`,
    `PhysicsBody.{rollingFriction, turns}` + runtime `spin`, `onGround`,
    `KinematicBody.floating`; requirements may be "A|B|C" (`kAnyCollider`).
    A body's shape = its own solid colliders + those of descendants without
    a body of their own (a KinematicBody ends it); an upright collider keeps
    its body from turning; a character's shape = only its own colliders
    (`characterShape`, Movement.hpp).
    `engine/runtime` `ScenePhysics` (used by GameSession): `moveBodies`
    (stepRigidWorld, SceneSolids::rebuild, carryRiders), `moveCharacters`,
    `triggerOverlaps`, `raycast`, `isBlocked`; the client predicts with the
    same `SceneSolids`. Order in a tick: scripts, bodies, solids, riders,
    controllers, characters (move, push, weigh down), triggers. **Scene
    format 6** (`migrateScene5To6`: old boxes `upright`, old bodies `turns:
    false`; prefabs and the clipboard too), **protocol 22**. Scripts:
    `entity.velocity/onGround` for bodies, `entity.spin`,
    `applyImpulse(impulse, at?)`. Studio: `engine/editor` `ColliderFit.hpp`
    ("Fit to Picture": outline of a picture for polygons),
    `StudioApp::addComponent/fitCollider`, corner list in the Inspector,
    outlines in the viewport, Ribbon "Physics", Toolbox category Physics +
    Ramp + Hill (library 61 assets, 54 objects), template Crate Climb.
    Studio's smoke test watches every item Dear ImGui adds (`SharedIds`):
    two things with one id are an error (Toolbox tiles are now known by
    kind + index + asset, not by name), and it counts errors from before
    Play too (`m_clearedErrors`; Play clears Output).
    `SharedIds::press("Duplicate")` presses a button by its name from the
    smoke test (also one scrolled out of view). Number fields take only what
    a file may hold: `NumberRange::least/most` (values `contains` allows, one
    limit or two), `ui::finite` (1e999 does not count). `SceneDocument`
    refuses what the game tree cannot hold (`canAddComponent`,
    `removeComponent`, `groupSelection` returns a Result; all through
    `refusedWith`), and test_services.cpp tries every component on
    everything. `px/core/Crash.hpp`:
    `reportCrashesOnConsole()` (first in every `main`: Windows debug builds
    print `CRASH: ...` with the functions, files and lines instead of
    opening a box that nobody clicks away) and `Watchdog` (Studio's smoke
    test: `HANGS: ...` when a frame takes 100 s).
    Test games: shooter bunker gap + barrels/crates (`bullet.luau` pushes),
    puzzle ball rolls; their routes were recorded again. After
    `tools/generate_test_games.py hd-platformer` restore
    `testgames/hd-platformer/fonts/inter.pxfont` (kept at version 1).
    Tests: test_shapes, test_mover, test_rigid_world (a fingerprint of 80
    things after 480 ticks, the same on every CI platform), test_colliders,
    test_scene_physics, test_collider_fit. Speed (Release, ms a tick): big
    world 0.48 (0.41 before), 200-crate heap 0.12, 10,000 blocks 1.5.
  - **49b (W) Groups for creators and in games** (ADR 0079,
    docs/website.md#games-of-a-group, docs/scripting.md#groups,
    docs/studio.md#publishing-for-a-group): **database version 12**
    (`migrateTo12`: `games.group_id` + index; roles with permissions 31 get
    63). A group's game has `owner_id` = the group's owner (kept in step in
    `handOver` and `leaveAllGroups`' inherit; account deletion now calls
    `leaveAllGroups` before collecting owned games; `eraseGroup` sets
    group_id 0). Permission `games` 32 (`kGroupGamesPermission`,
    `kAllPermissions` 63, website `PERMISSIONS`). `Context::managesGame(user,
    row)` = owner or a role with `games` in the game's group (sets
    `GameRow::manager`: owns without buying) or admin (returns true, not a
    manager: admins still buy paid games); used by update, publish,
    thumbnail, versions, player data, package download, leaderboard clear.
    `gameJson` adds `group {id,name}` (hidden group unnamed unless
    privileged) and `canEdit`. `POST /games {group}` (`groupForGames`: 403
    "Your role in X does not let you make its games (it needs the games
    permission)"; per-group limit = maxGamesPerUser), `PATCH {group}`
    (`moveGame`: only owner_id/admin; logs `game`/`game_out`; stops servers
    when the owner changes), `GET /games?group=`, `/games/mine` includes
    makers' group games, `/users/{you}/groups` `mayMakeGames`.
    `serverLoadData` answer adds `groups` (`playerGroups`: all if
    show_groups, else main + the game's group; no hidden; <= 100).
    Engine: `scripting::PlayerGroup`, `IScriptHost::playerGroups`, Api
    `Groups.of/isIn/rankIn/roleIn` (AuthorityOnly, pure; the client realm
    test counts 41 authority-only); `project::TestGroup`, `testGroups` in
    project.json (<= 10, written only when set, `testGroupProblem`);
    `GameSession::setPlayerGroups` (after `addPlayer`, before PlayerJoined
    runs), playing alone = test groups; `IPlayerStore::takeGroups`
    (`PlatformPlayerStore` keeps them per user), `GameServer::completeJoin`.
    Online: `GameInfo::groupId/groupName/canEdit`, `GameUpdate::groupId`,
    `GroupSummary`, `PlatformClient::groupsOf`, `createGame(..., groupId)`.
    Studio: Publish window "Publish as", My Games "by GROUP", Edit "Group";
    Project Settings "Groups When Testing". Launcher: "Your groups" on the
    You page, `byName(game)`. Website: game card/page "by" (link to the
    group), Edit `edit-earner` + `edit-group`, group tab Games
    (`loadGroupGames`), log sentences. `--examples`: the top-down example
    is "Project Pixel Makers"' game (`startExampleGroup(context, owner,
    game)`); `examples/topdown/scripts/makers_welcome.luau` (Server
    Scripts item "Makers Welcome") greets members by role in the chat
    (it shows at the start of every local play: test group Tester 50).
    Tests: test_groups.cpp (games of a group; an online game greeting a
    Tester, end to end), test_multiplayer.cpp, test_project.cpp,
    test_website.cpp, website_test.js, phone_test.js (Games tab),
    launcher_check.sh (a group's game, uses python3 to read JSON).
    Lesson again: `PlatformClient::groupsOf` looped over
    `json::parse(...).at("groups")` (a destroyed temporary): keep the
    parsed answer in a variable.
  - **49a (W) Groups: members, roles and a page** (ADR 0078,
    docs/website.md#groups): **database version 11** (`migrateTo11`:
    `groups` (name UNIQUE NOCASE, emblem, banner, owner_id, members,
    join_mode open/approval/closed, shout/shout_by/shout_at, hidden,
    hidden_note), `group_roles` (rank UNIQUE per group, permissions),
    `group_members` (role_id), `group_requests`, `group_bans` (by_id),
    `group_log`; `users.main_group`, `users.show_groups` (default 1);
    `notifications.group_id`, `notifications.detail`). Server:
    `services/platform/src/Groups.cpp/.hpp` (`registerGroupRoutes`,
    `leaveAllGroups` (account deletion: a group goes to the highest-ranked,
    longest-serving member, logged `inherit`, or is deleted), `hideGroup`,
    `inGroup`, `mainGroupOf`, `groupShouts`, `startExampleGroup`).
    Permissions (bits): shout 1, accept 2, members 4, edit 8, log 16 (JSON
    names in that order); owner role rank 255 (`kOwnerRank`), others 1..254
    unique, <= 20 roles; new group = Owner 255, Admin 200 (all), Member 1;
    new members get the lowest role; deleting a role moves its members to
    the role just below (the lowest cannot be deleted: 409); people manage
    only lower ranks and give only lower roles; website admins count as the
    owner (and join approval/closed groups directly, as communities); the
    owner cannot leave; handing over gives the old owner the highest
    non-owner role. Limits: name 3..40, description 1000/20 lines, shout
    255/5 lines, role name 30, own 5, be in 100, 500 requests, log 2000
    kept / 50 a page, members 100 a page; rate limits group-create 5/day,
    group-join 60/h, group-shout 20/h. Log actions: create, rename, edit,
    join, leave, accept, decline, remove, ban, unban, role ("Old\nNew"),
    owner, inherit, shout, clear_shout, role_add, role_edit (detail parts
    one a line: `name:OLD`, `rank:N`, `permissions:a+b`), role_delete.
    Notifications group_accepted / group_role (detail = role) /
    group_owner (`addNotification` in Communities.cpp). Reports kind
    `group`; "Hide the group" (`/admin/groups/{id}/hide`; 404 for everyone
    but admins). Routes: `/api/v1/groups` (GET search/sort, POST),
    `/groups/{id}` (GET/PATCH/DELETE), `/members` (POST join or ask = 202,
    GET `role`/`search`/`offset`, DELETE `{name}[?ban=1]`,
    PUT `{name}/role`), `/owner`, `/bans/{name}`, `/requests[/{name}]`,
    `/roles[/{id}]` (owner), `/shout` (PUT/DELETE), `/log?before=`,
    `/reports`, `/users/{name}/groups` (`onlyMain` when hidden); profile
    `mainGroup {id,name,emblem,banner,role}`, `stats.groups`, PATCH /me
    `mainGroup`/`showGroups`; home `shouts` (newest 3 of 30 days, not
    across blocks). Account export lists groups. `--examples` also starts
    "Project Pixel Makers" (a shout, a Tester role) = the examples
    account's main group. Website (play.js "Groups" block): `#groups`
    (yours, then all; search, sort, Start a group), `#group=ID` (banner,
    emblem, actions: Join / Ask to join / Take back / Leave / Make it my
    main group / Edit / Report; shout box + form; tabs About, Members (role
    filter, name search, `groupMemberMenu` per member), Requests, Roles
    (owner's per-role editor), Log (`logSentence`)), person page main-group
    chip + list, settings "Show the groups I'm in" + main group, home
    shouts, search place "Groups" (the find menu has 5 places), group
    notifications, moderation of groups; icon i-groups is a flag. Also
    fixed for phones: a "…" menu (`placeMenu`, capture-phase `toggle`)
    opens upwards or scrolls the page when it has no room above the home
    bar, menus are as wide as their longest choice, the find menu's height
    stops above the home bar (`bottomInset()` reads a probe with
    `env(safe-area-inset-bottom)`), and on phones a group's buttons get a
    row of their own; list rows of groups, members, requests and bans are
    `.group-item` (name >= 9rem, `.tags`/`.buttons` wrap to the right:
    CI's newer Chromium squeezed names to 43 px on the 320-point phone). Tests: tests/test_groups.cpp (4 cases),
    test_website.cpp (example group), website_test.js (a group from start
    to report), phone_test.js (each tab, a member's menu, editing, a shout
    and a new group typed with the keyboard up).
  - **48b Text effects** (ADR 0077, docs/text.md#text-effects,
    #typing-out): tags (rich text only) `[wave]`/`[shake]` (`=H` <= 64,
    `speed=S` <= 10; innermost counts; TextStyle fields), `[speed=N]`
    (0.05..20) and `[pause]`/`[pause=N]` (0.5 s default, <= 10;
    `RichText::pauses {before, seconds}`, before = reading order:
    paragraph characters + 1 per break; `plain()` = <= 1 style and no
    pauses). `engine/text` `Typing.hpp`: `typingTimeline(rich, lps)`
    `{characters, appears, duration}`, `typingProgress(tl, lps, start,
    now)` `{shown, total, typing}`, `kTypingNotStarted` -1,
    `kTypingSkipped` -2 (scene's float copies static_asserted),
    `typingSoundFor`. Layout: `PlacedGlyph::order/effect/effectX`
    (cluster = first char's order; fast plain path counts `\n` as one, no
    `\r`), `TextDecoration::parts {to, order}/effect/effectX` (one per
    word in effect runs), `TextLayout::effects` (`TextEffect` defaults:
    wave max(1, em*0.2), 1.5/s, wavelength 4 em; shake max(1, em*0.08),
    15 steps/s), `effectStep` (0 smooth outline, else 1/detail texels),
    `effectOffset(layout, effect, x, order, time)` (sine / integer hash,
    rounded to the step). `drawTextLayout(..., snap, TextMotion{time,
    shown})` hides order >= shown, moves effects; backgrounds always
    drawn. `FontCache::noteTextMotion()` log "Text effects: letters that
    wave, shake or type out, ..." (both phone picture checks read it for
    rich-text and topdown). Text fields `typingSpeed` (0..1000, written
    if changed), `typingSound` (sound asset, optional), `typingStart`
    (runtime, replicated; **protocol 21**). `SceneRenderOptions::gameTime`
    (player `pictureGameTime()`: online `GameClient::viewTime()`) and
    `typingPreview` (Studio, start 0); effects use `options.time`.
    `runtime` `TextTyping.hpp`: `startTyping(scene, now)` (end of
    `GameSession::tick`, and `GameClient::updateView` for client-made
    texts), `TypingSounds::update(scene, gameTime, out)` (per text <= 1 a
    frame, 20/s; silent when skipped or first seen finished; player
    `playSounds()` logs "Typing out: ..." once; Studio play mode).
    Scripts `entity:skipTyping/restartTyping` (OwnOnClient),
    `isTyping` (pure); `setText`/`set("Text","text")` restart only when
    the words change. Studio: Wave/Shake/Pause/Slow buttons, "Preview
    Typing"/"Type Again"/"Show Whole" (`StudioApp::typingPreviewStart`,
    ViewportPanel uses `ImGui::GetTime()`), smoke test case 9 waves the
    icon and previews typing. Example: top-down Garden Sign types at 16
    with `sounds/typing.wav` (`tools/examples/make_sounds.py typing`),
    `[pause=0.4]`, slow "...", waving "5 gems" (JSON edit). rich-text test
    scene: effects_builtin, effects_smooth, typing box (speed 2).
    Tests: test_text_effects.cpp, test_render.cpp, test_net.cpp fuzz.
  - **48a Rich text** (ADR 0076, docs/text.md#rich-text): `Text.richText`
    (`kFieldWrittenIfChanged`; **protocol 20**). `engine/text`
    `RichText.hpp`: `parseRichText` (never fails; `[b] [i] [u] [s]
    [color=NAME|#rgb|#rrggbb|#rrggbbaa]` (`colour`), `[icon=NAME size= tile=
    rect=x,y,w,h]` (NAME may be "quoted"), `[/x]`, `[[`; unclosed tags run
    to the end; unknown/invalid = literal; <= 64 icons, 512 px, 256-byte
    tags) -> `RichText{paragraphs{text, styles}, styles, icons}`; an icon
    is U+FFFC with its style's `icon` index; `plainRichText`,
    `escapeRichText`, `stripRichText`, `parseTextColor`,
    `namedTextColors()` (18). Layout: `layoutShaped(font, RichText,
    options)` in Text.cpp shapes the paragraph whole, style per glyph
    from `styles[cluster]`; `TextLayoutOptions::rich` + `icon` callback
    (`FontCache::icon(ref, tilesets)`: picture by name/id, `rect`,
    tileset tile via `TextureCache::tiles`, else checkerboard + warning
    once); `textLayoutOptions(Text)`. Smooth outline fonts: bold/italic
    outlines (`styledOutline`, `boldStrength` = upem/24, `kItalicSlant`
    0.2) in the same `OutlineAtlas` under keys `id | kStyleBold(1<<16) |
    kStyleItalic(2<<16)` (`addGlyphs(glyphs, face, styles)`); pixel art
    (bitmap, built-in, pixel outline): bold = drawn again 1 texel apart
    `max(1, lround(size/16))` times, italic = 4-row bands shifted.
    `PlacedGlyph::icon/ownColor/color`, `TextLayout::decorations/icons`
    (underline/strike t = max(1, round(em/14)); strike at the middle of
    the font's `x`); icons centred at ascent/2, taller ones grow the
    line; without icons y values are exactly the old ones.
    `drawTextLayout`: own colours x the text's alpha, icons white x alpha,
    shadows cover all. `FontCache::get(id, size, px, RichText, dir)`;
    log "Rich text: words in colours, bold, slanted, ..." (both phone
    picture checks read it for rich-text and topdown). Scripts
    `RichText.escape/plain` (pure; scripting links px::text privately).
    Studio: `drawRichTextTools` under a Text (B/I/U/S, Colour popup with
    named colours + picker, Picture popup with textures and tilesets +
    tile, missing-picture warning, "Read the Tags" when `hasRichTags`);
    selection remembered by an InputText CallbackAlways on Text.text;
    logic in `engine/editor` `RichTextEditing.hpp` (`wrapInTags`,
    `insertTag`, `iconTag`, `missingIcons`, `hasRichTags`); smoke test
    case 9/10 builds and lays out a rich text. Example: top-down "Garden
    Sign (Rich Text)" (JSON edit + `--resave`). `tests/data/rich-text`
    (`make_rich_text`, `python3 tools/generate_test_games.py rich-text`) =
    `gpu_pictures_rich-text` (ctest now **49**), 15th scene of both phone
    checks (Android category 1). Tests: test_rich_text.cpp, test_render.cpp,
    test_outline_fonts.cpp. Lesson: a strike line through solid capital
    pixel letters is invisible (same colour): test it on lowercase.
  - **47d Chinese, Japanese and Korean** (ADR 0075,
    docs/text.md#chinese-japanese-and-korean, #fallback-fonts,
    #where-lines-break): **.pxfont version 3** (`kOutlineFontVersion`
    3, reads 1-3): per letter advance, box, kind, markClass, step count,
    then packed steps (2-bit kinds 4 a byte, low bits first, zero pad;
    zigzag varints <= 3 bytes, canonical; deltas from (xMin,yMin), curve =
    control-pen then end-control); `OutlineGlyph::packedAt/packedSteps`,
    `blank()`, `OutlineFont::packed`, `outline(id, scratch)` (unpack one
    letter), `packOutline`/`unpackOutline`. `OutlineAtlas::newScene/
    restart` (full at 4096^2: once a scene keeps only letters used since
    newScene; `restarts()`), `addGlyphs(span, face)`, `setFallbacks`;
    FontCache frees outgrown textures two scenes later. Importer:
    `compactClasses` cuts PairClasses matrices to classes of kept
    letters (8 CJK letters 161 KB -> 2.3 KB); CJK sets (`CharacterSet::big`
    never auto-ticked) from `engine/fontbake/src/CjkSets.inc`
    (`tools/text/make_cjk_sets.py`, Python codecs: GB2312 L1 3755/all
    6763, Big5 L1 5401, JIS L1 2965/L1+2 6355, KS Hangul 2350, all Hangul,
    all ideographs, kana, punctuation); `fontHasCharacters`. **Fallback
    fonts**: `settings.display.fallbackFonts` (<= 8 .pxfont, no
    duplicates, written only when set; `deleteAsset` refuses one);
    `text::Faces{fonts, bitmap}`, `ShapedGlyph::face`, `kMaxFaces` 9,
    `chooseFaces` (first face with the char; marks/joiners inherit);
    shape cache key = all face serials (`FontData::serial` for bitmap
    fonts, from `newOutlineFontSerial`); `FontData::fallbacks` set per
    text by `FontCache::get(id, size, px, text)` only when the text has a
    letter its font lacks (also built-in/bitmap fonts, at their size),
    so lay out right after get; `PlacedGlyph::face`,
    `LoadedFont::textureOf(face)`; `FontCache::setFallbacks` (player,
    Studio `fonts()`), log "Fallback fonts: letters the text's font lacks
    drawn from N other font(s)" (both phone picture checks read it in the
    fonts scene); layoutText takes the shaped path when fallbacks are set.
    Chat uses `fontFor(text)`. **Line breaking**: `engine/text`
    `LineBreak.hpp` `lineBreaks(span)` (UAX #14 15.1, LB25 number
    tailoring; table bits in `kLineBreakValues`, `lineBreakProperties`);
    all 10 274 LineBreakTest cases (`PX_LINE_BREAK_TEST`; sample in
    tests/data/unicode); used by both layouts (break at last allowed
    place; mandatory after U+2028). Studio: Project Settings "Fonts for
    other writing systems" (Up/Remove/Add, Apply and Save), Import Font
    "Characters the game's texts and scripts use"
    (`EditorProject::charactersUsed`), Studio's ImGui fonts merge the
    computer's fonts (`systemFallbackFonts()`: msyh/malgun/... on
    Windows, Noto CJK/WenQuanYi/DejaVu on Linux; log "Studio's text
    boxes: ..."), smoke test case 10 checks the CJK sets. Noto Sans SC and
    KR SubsetOTF 2.004 in `third_party/fonts/noto` (OFL-cjk.txt). Fonts
    scene: Inter line "你好 こんにちは 안녕" via fallbacks SC+KR and a
    wrapped Chinese box; top-down example sign "欢迎 ようこそ 환영"
    (`welcome_chinese.pxfont` pixel art + fallback `welcome_korean`;
    `test_packages` counts 5 fonts). Tests in test_outline_fonts.cpp
    (fallbacks, setting, CJK import), test_text.cpp, test_render.cpp.
  - **47c Indic and South-East Asian scripts** (ADR 0074,
    docs/text.md#indic-and-south-east-asian-scripts): HarfBuzz 8.3's
    Indic, Khmer, Myanmar, Thai/Lao and USE shapers ported in
    `engine/text/src/ShaperIndic.cpp`, `ShaperKhmer.cpp` (Khmer+Myanmar),
    `ShaperUse.cpp` (USE + Thai/Lao), `ShaperInternal.hpp` (Run, Planner,
    pauses, `findRunSyllables`, `sortMerging` = HB's buffer sort with
    cluster merges, `preprocessVowelConstraints`); `Syllables.cpp` keeps
    HB's Ragel grammars as text and builds state machines (`Grammar`
    Indic/Khmer/Myanmar/Use; syllable = serial<<4 | kind). Unicode data:
    `tools/text_indic_tables.py` (port of gen-indic-table/gen-use-table,
    reads ppucd + `third_party/unicode/ms-use`), `shapingCategories(c)`,
    `vowelConstraints(first)`. **HB quirk copied**: ChainRuleSet/RuleSet
    with > 4 rules pre-filters by the next 1-2 letters with the input
    matcher (`Engine::applyContext`; changes ဉ‍န). Thai PUA fallback only
    when the font's chosen GSUB script is not 'thai'. Importer keeps
    `nukt akhn rphf rkrf pref blwf abvf half pstf vatu cjct cfar pres abvs
    blws psts haln rvrn stch`, first record of a duplicated feature, `dflt`
    language fallback. Noto Sans for 15 scripts in `third_party/fonts/noto`
    (unhinted, OFL); `tests/data/shaping/<script>.txt` 400 texts each from
    `tools/text/make_shaping_cases.py` (SYLLABIC list); scratch compare
    of 20 000 random texts per script = 0 differences (Javanese font not
    vendored). `fontbake::CharacterSet::needsRules` (Studio: outline only,
    sets a font lacks fold under "Other writing systems"),
    `fontbake::sharedCharacters` (space, joiners/marks, 25CC, danda don't
    count). Fonts scene: Devanagari/Thai/Khmer/Sinhala lines top right
    (4 more fonts); top-down example: pixel-art Hindi line
    (`fonts/welcome_hindi.pxfont`, `test_packages` counts 3 fonts).
  - **47b Joined letters and right-to-left** (ADR 0073,
    docs/text.md#right-to-left-and-joined-letters): new module
    `engine/text` (px::text; core, project): `Unicode.hpp` (UCD 15.1 from
    ICU ppucd.txt by `tools/generate_unicode_tables.py` -> 
    `UnicodeTables.inc`: category, bidi class, mirror, joining, script,
    ccc, decompose/compose, `arabicForm`, `rightToLeftScript`), `Bidi.hpp`
    (`resolveBidi`, `visualOrder`, `needsBidi`; full BidiTest files via
    `PX_BIDI_CHARACTER_TEST`/`PX_BIDI_TEST`, third_party/unicode/README.md),
    `Shaper.hpp` (`shapeRun` = HarfBuzz 8.3's behaviour: clusters, dotted
    circle, native-direction flip, normalization with Arabic/Hebrew mark
    orders, mirroring, Arabic joining stages, GSUB/GPOS with skippy
    semantics (context *input* uses the non-context matcher), late mark
    zeroing, fallback presentation forms/lam-alef/mark positions,
    delete_glyph cluster merges; missing char = '?', missing mark =
    hidden; `shapeParagraph` thread_local cache keyed by
    `OutlineFont::serial`, 0 = not cached). **.pxfont version 2**: glyphs by
    `GlyphId` (font's glyph 0 .notdef always kept as 0), `characters` map
    (`glyphOf`, `find`, `mapCharacters`), GDEF `GlyphKind` (Unknown = no
    GDEF classes; Component = unclassified), `ShapingTables` (sets,
    substitutions/positions lookups, per-script features); v1 still read
    (kerning -> PairPosition under DFLT kern). Importer reads GSUB/GPOS/GDEF
    in `engine/fontbake/src/Layout.cpp` (warnings, `ImportOptions::shaping`,
    `ranges = {}` = everything, `characterSets()`, `charactersInSets()`,
    `ImportedFont::fontGlyphs`). `FontData::outline` + `unitScale`
    (kerning/`kern()` removed; atlas glyphs keyed by GlyphId in `codepoint`);
    `layoutText` takes `layoutShaped` for outline fonts or text needing
    bidi (bitmap fonts: reading order + mirrors; plain LTR bitmap = old
    path). `Text.direction` auto/ltr/rtl (written if changed),
    **protocol 19**; `FontCache::get(..., text::Direction)`. Studio: Import
    Font character sets with counts (ticked when the font has >= 1/3),
    "Everything in the font", "The font's rules"; asset tooltip rules and
    scripts; smoke test checks the sets. `px-headless --import-font ...
    --characters all --no-shaping --no-kerning --shape TEXT --direction`.
    Noto Sans Arabic/Hebrew in `third_party/fonts/noto` (OFL; no Latin
    letters or brackets in them). Tests: `tests/test_shaping.cpp` with
    `tests/data/shaping/*.txt` from `tools/text/make_shaping_cases.py`
    (system libharfbuzz via ctypes, test-data tool only), `test_text.cpp`.
    Fonts scene (`make_fonts`) has Arabic/Hebrew/wrapped/number lines;
    top-down example has a pixel-art Arabic sign (`fonts/welcome_arabic.pxfont`,
    `test_packages` counts 2 fonts there). The HD platformer's inter.pxfont
    is still version 1 (proves v1 is read). Inter v2 = 0.28 MB (classes kept).
  - **47a Fonts at any size** (ADR 0072, docs/text.md#outline-fonts):
    outline fonts `*.pxfont` (asset type font; `project::OutlineFont`,
    `encodeOutlineFont`/strict `decodeOutlineFont`, `loadOutlineFont`,
    `isOutlineFontPath`; letters with moves/lines/quadratics in font
    units, advances, boxes, kerning pairs; `smooth` false = pixel art).
    Made by `fontbake::importFont(ImportOptions{ranges, smooth, threshold,
    size, kerning})` (stb shapes, cubics split into quadratics, own GPOS
    reader incl. extension lookups: Inter has 63200 pairs; kerning only
    for codepoints < 0x530 and 0x2018..0x2026), `EditorProject::
    importOutlineFont`, `px-headless --import-font FONT --output X.pxfont
    [--size --pixel --threshold --characters 20-7E,... --source]`.
    `engine/render` `OutlineText.hpp`: `rasterizeGlyph` (signed-area
    coverage, `-ffp-contract=off`/MSVC `/fp:precise`), `OutlineAtlas`
    (shelf packing 256x64 growing to 4096, letters keep their places).
    `FontCache::get(id, size, screenPixels, text)`: outline atlases per
    (font, size, detail), detail = ceil(screen px a game px) <= 8 for
    smooth fonts, 1 for pixel art; `beginScene()` lets go of atlases unused
    for 120 scenes beyond 16; `isOutline`, `outlineFont`. Log "Outline
    fonts: letters drawn by the engine, NAME at N pixels (...)" (both
    phone picture checks read it). `FontData::kerning` + `kern()` used by
    `layoutText`. `Text.size` (0 = the font's own; written if changed;
    **protocol 18**). `settings.display.uiFont` (written only when set,
    must be a font asset; `deleteAsset` refuses it): player `drawHud`
    draws objective, hints, LEVEL COMPLETE!, player count in it (11 UI
    px an em), touch labels too (a pixel-art outline font there at the
    screen's pixels: game-pixel letters were unreadable). Studio: Import
    Font modal (Outline/Bitmap; size, pixel art, kerning), Project
    Settings "Font of the engine's words" (needs **Apply and Save**),
    asset tooltip; smoke test case 9-10. HD platformer: Inter outline font
    (`p.outline_font`), uiFont; `tests/data/fonts` (`make_fonts`; `python3
    tools/generate_test_games.py fonts` makes only that) =
    `gpu_pictures_fonts` (ctest now **48**), 14th scene of both phone
    checks (Android category 1). `tests/test_outline_fonts.cpp`.
  - **46 Normal maps and colour** (ADR 0071, docs/lighting.md#normal-maps;
    speed fixes after its CI: shading only in 16-px squares where
    normal-mapped things are (`NormalMarks`); the processor's shader
    machine does each step for 64 pixels of a row (`Wide`, `applyWide`,
    one `PX_LANE_OPS` table for both machines; 3x faster); the GPU
    material shader runs the normal shading program by its own path (info
    flag 4, `normalShade()` in material.frag.glsl: the same 32 steps
    written out with `keepOne`; 7x faster on lavapipe). The Android check
    runs the normals scene with `--effects-on-last-frame` (whitelisted in
    PlayerActivity) and judges topdown as category 5.)
    `Sprite.normalMap`, `Tilemap.normalMap` (RGB = (n+1)/2, green up;
    blue < 64 = "no normal map", lit fully), `Light.height` (32) and
    `elevation` (sun, 45), `Lighting.detail` 1..4 (light map at detail x
    the game's pixels, capped by `SceneRenderOptions::screenPixels` and
    4096 a side; player/Studio set screenPixels), `ShadowCaster.color`
    (black = the old path; tinted triangles drawn with Multiply; corner
    rgb = opacity x colour, alpha = opacity). All `kFieldWrittenIfChanged`.
    `engine/assets` `NormalMaps.hpp` `makeNormalMap` (bevel from the
    outline, bumps from brightness, invert, smoothing, tiles that wrap);
    `engine/render` `NormalLighting.hpp` (`normalShadeProgram()` = a
    shading program, `shadeSettings`, `normalShadePixels()` 1<<20 phones/
    browsers, 1<<23 computers). `renderScene` draws the normal picture
    through a NormalsRenderer (normal-mapped things in their map's
    colours, white tint; the rest black; Add/Multiply sprites skipped;
    turned/flipped sprites via `TextureCache::normalPicture`, turned on
    the processor), then each shaded light in a cell multiplied by
    `shadeLightCell` (GPU: material.frag.glsl bake + `Blend::Mul`;
    classic: one read-back a frame, `shading::bake`, streaming texture
    MUL). `IRenderer2D::beginLights(size, ambient, detail)`,
    `beginNormals/endNormals/shadeLightCell`; FrameRecorder records all;
    `replay(false)` (`--effects-on-last-frame`) also skips normal shading
    (lavapipe: 0.25 s a frame in the normals scene otherwise). Logs
    "Normal maps: shaded on the graphics chip" / "... on the processor
    (the classic renderer reads the normal picture back)" (both phone
    picture checks read them). **Protocol 17.** Studio: Normal Map window
    (`NormalMapPanel.cpp`: sliders, a lit preview following the mouse,
    Make/Make Again -> `EditorProject::makeNormalMap` writes
    `<stem>_normal.png`, `editor::setNormalMap` one undo step), Assets
    "Make Normal Map...", Inspector button under Sprite/Tilemap; smoke
    test cases 7-8. `px-headless --make-normal-map PIC --output MAP
    [--strength --bevel --bumps --invert --smoothing --tiles WxH]`.
    Example: top-down rocks/trees; isometric rocks/crystals + detail 2;
    `tests/data/normals` (`make_normals`) = `gpu_pictures_normals`
    (ctest now **47**), 13th scene of both phone checks (Android category
    5: lights added in cells, <= 2 steps from OpenGL ES; shadows too). `tests/test_normal_maps.cpp`. Studio's Normal Map previews use
    `ui::addPixelImage` (ImGui::Image smooths small pictures).
  - **45 Soft light and shadows** (ADR 0070, docs/lighting.md): Light
    fields (all `kFieldWrittenIfChanged`): `kind` point/sun, `cone`,
    `angle`, `coneSoftness`, `softness`, `steps`, `size`, `shadows`,
    `shadowLength`; component **ShadowCaster** (`shape`
    box/circle/picture/tiles, size, offset, opacity, height, selfShadow,
    enabled; always written); `Layer::lit` (default true). `engine/render`
    `Shadows.hpp/.cpp`: `castShadow` (back-facing edge chains pushed
    away; soft wedges from `penumbraPicture` 256 px), `coneShadow`,
    `fillOutline`, `lightPicture` (128 px, strength in RGB), 
    `pictureOutlines` (<= 256 corners), `gridOutlines`/`cellOutlines`,
    `outlineArea`. `render::shadowOutlines(scene, e, textures, tilesets)`;
    `SceneRenderOptions::tilesets` (player/Studio set it). `lightScene` in
    SceneRenderer.cpp: lights with shadows or a cone go in **light cells**
    (`IRenderer2D::beginLightCells(size)` grow-only texture cleared
    opaque black / `endLightCells` / `addLightCell(cell, at)` Add +
    nearest), plain lights as before; `drawTriangles(texture, corners,
    blend)` (classic SDL_RenderGeometry, GPU quad a,b,c,c). Unlit layers:
    `canKeepLights`, `keepLights`, `applyLights`, `beginLitLayers`
    (transparent capture) / `endLitLayers` (multiply light map, composite
    premultiplied: SDL_BLENDMODE_BLEND_PREMULTIPLIED / GPU
    `Blend::Premultiplied`). FrameRecorder records all (a `Discard`
    renderer swallows refused cells); Scaled/Tinted renderers pass. Logs
    "Shadows: drawn ..." and "Layers the darkness does not cover: drawn
    ..." once (both phone picture checks read them for the shadows
    scene). **Protocol 16.** Studio: viewport gizmos (light reach/cone/
    size, sun arrow, caster outlines), Ribbon Insert > Shadows, Layers
    window Lit column, `StudioApp::tilesets()`, Toolbox Spotlight/
    Sunlight/Shadow Block; smoke test case 7 inserts a ShadowCaster.
    Example: top-down "Low Sun" + Lighting ambient #b4acc8, casters on
    walls (tiles), trees (circle), rocks (picture); **Android picture
    check category for topdown is now 4**. Isometric trees/rocks cast
    shadows. `tests/data/shadows` (`make_shadows`) = `gpu_pictures_shadows`
    (ctest now **46**), 12th scene of both phone checks.
    `tests/test_shadows.cpp`. Also M44's Metal allowance: `METAL_STEPS`
    (5th field in tests/CMakeLists.txt's list; effects 150).
  - **44 Screen effects** (ADR 0069, docs/screen-effects.md): 13th
    service **Screen Effects** (`serviceId(13)`, kind `screenEffects`,
    after Layers); each item holds exactly one of `Glow`, `ColorGrade`
    (with `lookup` N*N x N, `TextureCache::colorLookup`), `Blur`,
    `Distortion` (wave/ripple/heat/lens), `RetroScreen`, `ScreenShader`
    (M43 program, margin ignored); fields always written; `enabled`,
    `coversScreen` (RetroScreen default on). `scene::effectOf/
    effectEnabled/effectCoversScreen/effectComponents`, placeProblems.
    `render::effectChain(scene, textures, coverScreen, time, gamePixel)`;
    `renderScene` nests the screen chain around the world chain.
    `IRenderer2D::beginEffects(clear)` (may refuse) / `endEffects(chain)`,
    `canDrawEffects`, `effectsOnGpu`; FrameRecorder records them
    (`appendEffectKey`, `EffectChain::moves` = redraw every frame);
    ScaledRenderer passes. `planEffects(chain, size, pixelsPerUnit)` ->
    passes (Down/BlurX/BlurY/Up/GlowAdd/Grade/Distort/Retro/Shader =
    1..9, checked against effects.frag.glsl's "case N: // Name"), byte
    pictures between passes; GPU `effects.frag.glsl`; processor
    `EffectsMachine.cpp` (`runEffectsOnProcessor`; `-ffp-contract=off
    -O2`, also Machine.cpp, which now bakes big pictures on up to 8
    threads); `effectSin` polynomial; `processorEffectPixels()` 1<<19
    phones/browsers, 1<<22 computers, `processorEffectSize` (whole
    multiples), `kProcessorEffectSteps` 24M. Classic renderer: capture
    target, read back, processor, streaming texture drawn pixel for pixel
    (a full capture at size/scale). **material.frag.glsl reads bytes
    through an exact table** (uniform block `Bytes`, binding 2, pushed per
    bake; `num_uniform_buffers` 3): a GPU's unorm->float differed from
    b/255 in the last digit. **Lesson**: a big constant array indexed at
    run time in a shader is copied per pixel by lavapipe (5x slower: the
    effects picture check timed out in CI); put tables in uniform blocks. Glow table: max channel above
    threshold, scaled `k = 255/(255-t)`: a light background above the
    threshold glows fully (HD platformer uses 0.97 > its sky's 246).
    Log "Screen effects: worked out on the graphics chip" / "... on the
    processor, on at most N pixels" (both phone picture checks read it).
    Player menu SCREEN EFFECTS ON/OFF (`screenEffects=`), `drawing.effects`.
    Scripts `ScreenEffects.get/getAll` + set/Tween; client scripts may
    change them; **protocol 15**. Studio: `showEffects` (toolbar Effects,
    View > Screen Effects, ribbon View), `effectScale` = camera zoom,
    `m_sceneStats`; Explorer Create and Inspector "Add Effect"
    (`HierarchyPanel::drawEffectItems`); Toolbox section from
    `editor::effectLooks()` (12 looks, `addEffectLook`, one undo step;
    `Kind::Effect` payload, `object` = index); effect Order menu (Run
    First/Earlier/Later/Last via `moveInDrawOrder`); Toolbox sections
    unfold while searching; smoke test cases 9-10. Example: top-down
    "Garden Light" grade + "Gem Ripple" Distortion set off by
    `gem_ripple.luau` (Events "coin_collected", Tween amount to 0).
    Test games: HD platformer Glow (0.97/0.8/8), shooter Arcade Monitor,
    isometric Dusk; `tests/data/effects` (`make_effects`, `night_table`,
    `effect_switch.luau`) = `gpu_pictures_effects` (ctest now **45**;
    ~3 min alone, ~6 min under -j4), 11th scene of both phone picture
    checks. `tests/test_screen_effects.cpp`.
  - **43 Shaders** (ADR 0068, docs/shaders.md): `engine/shading`
    (`px::shading`, deps core only): `compile()` -> `CompileResult`
    (`Program{code, constants, params, margin, usesTime, hash}`; error
    `describe()` = "line N: ..."), Luau-like language (`local`, `if`,
    fixed `for` unrolled <= 64 rounds, vec2-4, swizzles, `#rrggbb[aa]`,
    values color/uv/pixel/size/texel/time/pi, 34 functions incl.
    sample/random/noise, `param x = v [from A to B]`, `margin N` <= 32),
    <= 256 steps (`Op` enum, no jumps: if = `Select`), safe arithmetic
    (clamped to 1e18, /0 = 0, angles wrapped, integer hash), `bake()` on
    the processor (`Machine.cpp`, `-ffp-contract=off`), `bakeCost`,
    settings helpers (`splitSetting`, `parseValue`, `checkSetting`,
    `paramValues`, `findSetting`, `setSetting`), `builtInFunctions/
    Values/keywords` for Studio. GPU: `material.frag.glsl` runs any
    program (two uniform blocks: SDL's 4 KiB limit), `precise`, same
    step order as Machine.cpp (`test_gpu_shaders` compares the step
    names); `halve.frag.glsl` makes mipmaps of smooth shaded pictures.
    `IRenderer2D`: `createMaterialTexture`, `bakesOnGpu()`,
    `bakeMaterial(MaterialBake)`, `SpriteDraw::blend` (`BlendMode`
    Normal/Add/Multiply: classic = SDL_BLENDMODE_ADD/MUL, GPU pipelines);
    FrameRecorder/ScaledRenderer pass bakes in order.
    `TextureCache::material(MaterialRequest)` -> `Material` (slot per
    picture+frame+program hash+param values+premultiply; 64 MiB / 2048
    slots, evicts unused > 8 scenes; processor budget 8M steps a scene
    for time-based rebakes; > 4096 a side = drawn plain with a warning),
    `shader(id)` (m_previews, then m_shaders, then the file; a broken
    one logs once and the sprite is drawn without it), `previewShader`
    (Studio's unsaved text; kept by `clear()`), `forgetShader`. Sprite
    fields `shader` (asset type `shader`, `.shader` files), `shaderParams`
    (<= 16 "name=value", `kMaxShaderParams`), `blend`; multiply uses a
    premultiplied bake. Log "Shaders: worked out on the graphics chip" /
    "... on the processor (the classic renderer draws their pictures)"
    (both phone picture checks read it). Scripts
    `entity:setShaderParam/getShaderParam` (OwnOnClient), `set("Sprite",
    "shader"|"blend", ...)`; **protocol 14**. PackageCheck compiles every
    shader (publishing refuses a broken one). Studio:
    `ShaderEditorPanel.cpp` (code via `CodeEditorView::setShader`,
    `CompletionSource::shader`, live before/after preview into a render
    target, preview params, time, word list; shader text kept in
    `EditorProject` script buffers: `readSource`/`setScriptBuffer`/
    `saveScript` accept shaders, `scriptInfo` is nullptr for them),
    `EditorProject::createShader`, `editor::setSpriteShader`,
    `applyLibraryShader`, Inspector `drawShaderParams`, Assets filter and
    "+ New > Shader...", Toolbox "Shaders" (library/shaders: outline,
    flash, shimmer, grey, swap, dissolve, scanlines; `LIBRARY_SHADERS` in
    tools/generate_library.py); smoke test cases 9-11. Example: top-down
    key Outline, gems Shimmer (**its generator is stale**: the committed
    example was edited by JSON + `--resave`, don't regenerate it);
    shooter drones Flash, HD platformer gems Shimmer;
    `tests/data/materials` (`make_materials` in generate_test_games.py)
    = `gpu_pictures_materials` (ctest now **44**), 10th game of both phone
    picture checks (Android category 4). Test games also got the
    library's coin/hazard scripts with vibration. **Lesson**: a picture
    check scene must draw pixel art at whole multiples of its pictures
    and turn it only by quarter turns: on the Android emulator a 16-px
    picture at 40 px and one turned to 225 degrees put screen pixels on
    picture-pixel edges, and SDL's own Vulkan and OpenGL ES renderers
    (and ours) picked differently (~100 pixels, up to 191 steps).
    `px-headless --compare-pictures` now prints "Where (16-pixel
    squares ...)" and the Android check logs it (CI artifacts cannot be
    downloaded from here: their storage host is not allowed).
  - **42 (W) Communities: posts 2.0** (ADR 0067, docs/website.md
    #replies-pictures-and-reactions, #pictures-in-posts, #mentions):
    database version 10 (`migrateTo10`: `posts.reply_to`,
    `post_reactions`, `pictures`, `notifications`,
    `users.mention_policy`, `content_reports.pictures`). Server in
    `services/platform/src/Communities.cpp`: replies one level
    (`replyTo`; members may reply in moderators-only communities), the
    wall gives `replyCount` + newest 3 `replies`, `GET .../posts/{id}`
    (a thread, `after`, `focus` for a reply), `erasePosts` (cascades
    replies, reactions, notifications, pin; used by delete, reports,
    account deletion), reactions (6 kinds, PUT/DELETE, who reacted),
    pictures (`POST /api/v1/pictures` raw body <= 8 MiB, 20 waiting, 30
    an hour; `storePostPicture` runs `px-headless --check-picture`
    in the sandbox via `Context::checkPicture`; engine/online
    `PostPicture.hpp` `makePostPicture`: PNG/JPEG, 4..6144 px, EXIF
    orientation, <= 1600 (whole factors nearest, else alpha-weighted
    box), JPEG q88 for opaque > 256 colours else PNG; stored by hash in
    `<data>/pictures/<hh>/`, backed up/restored/referenced in
    Operations.cpp; waiting ones removed after 24 h by
    `collectWaitingPictures`; open reports keep them), mentions (real
    accounts, <= 10), links (<= 5, counted by the server),
    notifications (`/me/notifications`, `/seen`; count in
    `/me/social` `notifications`; none across blocks or from hidden
    communities; reply+mention = one "reply"), `mentionPolicy` in
    PATCH /me. `--examples` also makes the "Project Pixel Examples"
    community (`publishExampleCommunity`: pinned post with a picture and
    `#game=1`, a reply). Website (play.js): `richText` (links built as
    DOM, `leaveTo` asks "Leave Project Pixel?"), `postItem`,
    `reactionBar(p, extra)` (extra buttons survive redraws: Reply),
    `composer` (uploads as pictures are picked, `#post-picture-input`),
    `mentionSuggestions`, the post page `#post=c/p`
    (`#post-thread-panel`, `#post-thread`, `loadPostThread`; the
    messages page already owns `#thread`/`loadThread`), the picture
    dialog (pixel art by whole steps), `#notifications` page and badge,
    settings "Who can mention you". The phone menu uses a top border
    (not padding) for the notch so it can scroll. Tests:
    `tests/test_posts.cpp`, example community in `test_website.cpp`,
    post pictures in the backup test (`test_operations.cpp`);
    `website_test.js` and `phone_test.js` (thread, notifications, a
    picture, reacting, who reacted, a reply, leaving) extended.
    Lesson: a range-for over `call(...).body[...]` uses a destroyed
    temporary (ASan caught it): keep the answer in a variable.
  - **41 Layers and parallax** (ADR 0066, docs/layers.md): a **Layers
    service** (12th service, `serviceId(12)`, kind `layers`, after
    Atmosphere) holds **Layer items** (only a `Layer` component; the
    entity name is the layer name): `number`, `parallax`, `anchor`,
    `zoomRate`, `scroll`, `repeat`, `visible`, `tint`, `sortByY` (all but
    number `kFieldWrittenIfChanged`); the first item with a number wins.
    `engine/scene` `Layers.hpp`: `layerLooks`, `findLayer`, `drawLayerOf`,
    `layersInUse`, `layerView` (centre = anchor + (C - anchor) * parallax
    - scroll * time; parallax exactly 1 keeps C; zoom^zoomRate),
    `toLayer`/`fromLayer`, `layerCopies` (<= 256). `renderScene` groups
    by layer (`LayerGroup`, `DrawOp` with tilemap rows for sortByY),
    `TintedRenderer` (skipped for white), per-copy views; lights follow
    `drawLayerOf`'s layer. `SceneRenderOptions::layerViews` (Studio edit
    = Parallax preview), `layerDrift` (Studio: playing), `hiddenLayers`
    (Studio's eye); drift uses `options.time` (the player's effects
    time). Scripts `Layers.get(name|number)`, `Layers.getAll()`; client
    scripts may change Layers items (`ScriptSystem` canChange);
    **protocol 13** (Layer replicates). Studio: `LayersPanel.cpp`
    (View > Layers, eye/lock/name/"Name it"/things/parallax),
    `showParallax` setting (toolbar, View menu, ribbon), picking and tile
    painting through `editor::LayerViews`, Explorer Order (Ctrl+(Shift+)]
    and [, `SceneDocument::moveInDrawOrder`) and Move to Layer
    (`setSelectionLayer`, `nameLayer`), Inspector `layer` field shows
    names; smoke test case 9/10 steps. HD platformer: Sky/Far Hills/
    Clouds layers (drift graph removed; hills picture tiles);
    `tests/data/layers` (`gpu_pictures_layers`, ctest now **43**; 9th
    game of both phone picture checks; Android category 4 = pixel art
    with colours multiplied: vs OpenGL ES at most 1 step, because SDL's
    own Vulkan and GLES renderers differ there: 67 px on the emulator).
    Limits: collisions stay at the
    placed positions; the darkness covers every layer (noted under M45);
    repeat copies are not pickable.
  - **40 Cameras 2.0** (ADR 0065, docs/cameras.md): new Camera fields,
    all `kFieldWrittenIfChanged` (a ComponentInfo flag: saved only when
    not the default): `rotation`, `offset`, `deadZone`, `smoothing`,
    `lookAhead`, `bounds` (own clamp rect; else the tilemaps'),
    `enabled`, `order`, `area` (part of the screen, 0..1), `background`,
    `border`, `borderWidth`; runtime-only `position`, `look`, `shake*`,
    `placed`. `runtime::updateCameras(scene, CameraStep{bounds, viewSize,
    viewZoom, dt, time})` places them (smoothing `1-exp(-dt/s)`,
    look-ahead turns in ~0.5 s, clamp by area/zoom/turn).
    `render::camerasForScene` (sorted by order; main = first enabled),
    `renderScene(scene, span cameras, ...)` draws each view clipped
    (`IRenderer2D::setClip`, both renderers + FrameRecorder +
    ScaledRenderer), then the border, then screen items once.
    `Camera2D::rotation` turns sprites/tiles/particles (texts stay
    upright). Shake: `Camera.shake(strength, seconds, camera?)` from game
    time; player menu SCREEN SHAKE ON/LESS/OFF (`screenShake=`).
    `settings.display.worldZoom {phones, tablets}`; log "Cameras: the
    world at 1.50x its zoom on a phone screen" (both picture_check.sh
    read it). Scripts `Camera.main/getAll/shake`. **Protocol 12**
    (camera fields replicate). TickBlend blends zoom and rotation.
    Studio: camera views/dead zone/bounds in the Scene view, Project
    Settings world zoom, game view draws all cameras, smoke test frames
    64-67. Test games: HD platformer look-ahead + 1.5x on phones, shooter
    radar + shakes, isometric bounds; `tests/data/camera-views`
    (`gpu_pictures_camera-views`, ctest now **42**; 8th game of the phone
    picture checks). Limits: a pixel game at an in-between zoom (1.5) can
    pick different texels at exact ties in the two renderers (the camera
    scene avoids near-zero turns); SDL's software renderer leaves gaps
    between turned tiles. Also: macOS picture checks use `--window-size
    960x540` and allow Metal 1 step in <= 30 px for smooth-movement pixel
    art; make_package.py waits for every example's thumbnail.
  - **39 Smooth movement** (ADR 0064, docs/smooth-movement.md):
    `settings.display.movement` `"pixel"`/`"smooth"` (`project::Movement`;
    unset = follows the look, `movementOrLook()`; written only when set);
    player `--movement` (launcher passes it, Android whitelist), log
    "Movement: smooth (things move by the screen's pixels, N a game pixel,
    drawn between ticks; ...)" / "Movement: pixel (...)", read by both
    picture_check.sh scripts. **Between ticks**: `runtime::TickBlend`
    (`remember` before the frame's last tick, `Scope` applies
    `FixedStepClock::alpha()` to every Transform and the camera while
    drawing, then puts them back; jumps > 64 at once, new entities as
    they are); progress 1 in `--frames` runs (tests stay exact) and kept
    while paused; the HUD is drawn after the scope ends. `lerpAngle`
    (core Math, short way round), `scene::blendTransforms` (flipped scale
    switches halfway), also used by Replication. **Pixel art between
    pixels**: `Camera2D::smoothPixelArt` -> `SpriteDraw::smoothPixels`
    (sprites, avatars; tiles stay nearest; FrameRecorder flag 8): classic
    = `SDL_SCALEMODE_PIXELART`, GPU = `pixelart.frag.glsl` (SDL's
    GetPixelArtUV, texel size uniform at set 3, `textureGrad`), pipelines
    indexed blend + 4 when pixel art. **Online**: `GameClient::
    updateView(now, tickProgress)` draws the own character between
    `m_predictedBefore` and the prediction; reconcile shifts both
    (protocol still 11). Studio: Project Settings Movement; play mode
    blends (`blendPlay`) and draws the game view at k = round(panel
    scale), 1..4, through `ScaledRenderer` (which now passes lights);
    smoke test frames 58-62 (elapsed 1.5 and 0.5 ticks to see 0.50).
    Shooter test game uses smooth movement; `tests/data/turning-pixels`
    (generated by `tools/generate_test_games.py`) is the picture checks'
    pixel-art scene: `gpu_pictures_turning-pixels` (ctest now **41**),
    7th game of both phone picture checks. A markdown anchor must be a
    heading (`test_markdown.cpp` reads only headings).
  - **38 High-resolution mode** (ADR 0063, docs/high-resolution.md):
    `settings.display.look` `"pixel"` (default) / `"smooth"`
    (`project::Look`; written only when smooth); asset `detail` 1..8
    (picture pixels per game pixel, `AssetRegistry::setPictureLook`,
    `detailOf`; written only when not 1); font `detail` (`FontData`,
    layout at 1/detail; `px-headless --bake-font ... --detail N`).
    **Mipmaps on the CPU** (`engine/assets` `Mipmaps.hpp`:
    `makeMipLevels` alpha-weighted box filter, `mipLevelFor` =
    ilogb(ratio) when ratio >= 2, `mipSource`, `textureBytes`) for Linear
    textures only, each level a texture of its own in **both** renderers
    (classic uses `SDL_GetRenderScale`, GPU `m_target.scale`), so pictures
    stay equal. **Tile borders**: `TextureCache::tiles()` -> `TileSheet`
    (smooth tilesets re-laid with 8-px extruded borders, slots multiple of
    8; pixel tilesets untouched, same float rects). **Smooth look**:
    `Camera2D::snap` = `SdlPlatform::gameScale()` (things snap to screen
    pixels; snap 1 = old behaviour); log "Look: smooth (...)" / "Look:
    pixel (...)" read by both picture_check.sh scripts. Studio: Assets
    picture menu Smooth + Detail, Project Settings Look (+ "Make all
    pictures ..."), font window Detail, sprites sized picture/detail,
    palette/tileset editor cells x detail; smoke test case 9 (in memory).
    `gpu_pictures_*` adds a "small" (android-small, frame 300) shot for
    smooth games. HD platformer: look smooth, 2x art (`art.DETAIL`,
    `D = 2` in the generator) and 2x font; its slopes/planks drawn in
    their own cell (`in_cell`): **art must not spill into the next tile**.
    **Never run `git clang-format` on staged JSON**: it reformats
    project files (it did once; restored from the index).
  - **37 GPU renderer: phones and browsers** (ADR 0062,
    docs/gpu-renderer.md#on-phones): Automatic = GPU on Android (Vulkan)
    and iOS (Metal) too. Classic by itself: browsers and Android API < 29
    (`automaticKeepsClassic`, log "... the GPU renderer is not used here:
    ..."), where it cannot start ("... cannot run here: ..."), and where
    it once stopped the app: `gpu-start.txt` (app version) in the player's
    settings folder, written before startGpu, removed after 30
    `frameShown()` calls or in the destructor; found for this version =>
    classic, also for a chosen GPU (`gpuStoppedTheApp`); `--renderer`
    skips it; the menu setting change deletes it. The device asks for no
    3D features (clip distance, depth clamp, anisotropy, indirect first
    instance; pipelines `enable_depth_clip`). Nothing drawn in the
    background (player `m_inBackground`, launcher skips iterate). Menu
    RENDERER row on phones ("GPU (CAN'T RUN)"). `--render-driver NAME`
    (player; the launcher passes it). Android app whitelist: `--renderer`,
    `--render-driver`, and in test runs `--package/--input-script/
    --screenshot` by bare file name in `getExternalFilesDir`.
    `tools/android/picture_check.sh` (emulator job): 6 games to frame 300,
    three runs each, **phone held upright** (`wm fixed-to-user-rotation`:
    SDL's classic Vulkan renderer pre-rotates its swap chain on a sideways
    phone and reads back a turned picture): GPU within 2 steps in 0.5% of
    the pixels of SDL's classic Vulkan (on SwiftShader SDL's own Vulkan and
    GLES renderers differ by a step in 46 touch-control pixels); pixel
    games must equal OpenGL ES exactly;
    smooth art vs OpenGL ES only reported (up to ~1% of pixels differ,
    some by 150 steps, between the two interfaces). **The iOS simulator
    cannot run SDL_GPU** (Metal family 2 < 3): `tools/ios/picture_check.sh`
    checks the fallback there. Studio: Test > Compare / Play > Compare
    Renderers... (`apps/studio/RendererCompare.cpp`: runs px-player twice,
    checks pictures and log lines, not exit codes; in the smoke test).
    Android checks wrap every adb call in `timeout` (a frozen emulator
    hung the low-end job for 25 minutes once).
  - **36 GPU renderer: the core** (ADR 0061, docs/gpu-renderer.md):
    `GpuRenderer2D` (engine/platform_sdl) is a second `IRenderer2D` on
    SDL_gpu; both renderers are `WindowRenderer`s (render targets,
    `readPixels()`, `sdlTexture()` for ImGui, `flush()`, `name()`, `gpu()`).
    It draws into its own window-sized frame texture using the SDL
    renderer's scale/viewport; an SDL renderer made by
    `SDL_CreateGPURenderer` on the same device presents it, so input,
    presentation, the launcher's and Studio's ImGui are unchanged.
    `SdlPlatform`: `WindowSettings::renderer` (`RendererChoice`
    Automatic/Gpu/Classic), `windowRenderer()`, `gpuRenderer()`,
    `gpuUnavailable()`, `saveWindowScreenshot()` (what ImGui drew; the
    launcher uses it). Log line "Renderer: GPU (vulkan, ...)" or
    "Renderer: classic (...); the GPU renderer cannot run here: ...".
    Player: menu row RENDERER (computers only, next start),
    `renderer=` in settings.txt, `--renderer`, passed by the launcher.
    Studio: View > Renderer, `--renderer`, `renderer=` in studio-settings.
    **Exactness**: it copies SDL's arithmetic (viewport floor/ceil, mvp as
    two rounded steps with `precise`, triangles 0-1-2/0-2-3, SDL's
    rotation, float colours c/255, max_lod 1000, debug font atlas drawn
    by SDL's software renderer). **The reference is SDL's classic renderer
    on the same API** (`SDL_RENDER_DRIVER=vulkan`), never the software
    renderer (thousands of pixels differ). Shaders: GLSL in
    `engine/platform_sdl/shaders/`, `python3 tools/build_shaders.py`
    (glslang-tools, spirv-cross installed here) writes `GpuShaders.inc`
    (SPIR-V, MSL, source hash checked by `tests/test_gpu_shaders.cpp`) and
    HLSL; MSVC builds compile HLSL with fxc (found in Windows Kits,
    PX_GPU_DXBC); MinGW has Vulkan only. ctest now **40**:
    `gpu_pictures_<game>` (tests/gpu_pictures.cmake: start, route frame
    900, iPhone 14 Pro; exact, except smooth art at a phone's in-between
    scale: <= 1 step in <= 30 pixels; writes `tests/gpu_pictures/<game>.txt`,
    printed by CI's "GPU picture checks" step), `launcher_gpu_renderer`,
    `studio_gpu_renderer`. Linux: `SDL_VIDEO_DRIVER=offscreen` + lavapipe
    (`mesa-vulkan-drivers`, installed in CI with `PX_GPU_TESTS=required`)
    gives a real GPU swap chain; the dummy driver has no Vulkan. macOS and
    Windows run them with real windows (offscreen needs EGL there).
    `px-headless --compare-pictures A B [--max-difference N]
    [--max-differing P] [--output where.png]`. The isometric test game has
    dusk lighting now (Atmosphere Lighting, lights on hero, gems, portal).
  - **35 Test games 2** (ADR 0060, docs/test-games.md): `testgames/physics-puzzle`
    ("Crate Lab", 48-px tiles: crate onto a pressure plate opens a gate, a
    button drops crates to stack, a piston's `applyImpulse` kicks a mass-4
    steel block into an acid pit, a bouncing ball into a 2-cell slot; scripts
    plate/gate/dispenser/blaster/lab_rules; lit pictures are hidden child
    sprites) and `testgames/isometric` ("Isle of Lights": 18 x 14 cells of
    128 x 64, the `Iso` ModuleScript in Shared is written by the generator
    from `ISLE_ROWS` (map, projection, `Iso.layer` = (x+y)*100+50, raised
    cells (i+j+1)*100); `iso_walker.luau` moves the Player with no
    controller (two arrows = one map axis, 20 ticks a cell), hop on jump;
    crystals/portal read `Iso.walkers`). ctest now 32: `_multiplayer` for
    shooter, physics-puzzle and isometric. `art.Canvas(..., blend=True)`
    lays see-through colours over (plain Canvas replaces pixels: M34 art
    unchanged). Gaps: "From the test games (M35)" under 40, 50, 52, 53, 55,
    56, 86, 103, 104. Lessons: a child's Transform is relative to its
    parent (child sprites at [0, 0]); a rolling ball skips a one-cell slot;
    `px-headless` has no entity trace: print from a script in a copy of
    the game (`print` goes to the log). Re-record a route after changing
    its level (`tools/testgames/inputs/`).
  - **34 Test games 1** (ADR 0059, docs/test-games.md): `testgames/hd-platformer`
    (1280 x 720 smooth art, linear filtering, smooth Inter font baked with
    `px-headless --bake-font --smooth`, slopes, planks, library scripts)
    and `testgames/shooter` (rotation: tank body + turret children, bullets
    and drones from prefabs, waves, particles, per-player screen Text).
    Generated by `tools/generate_test_games.py` (+ `tools/testgames/`: `art.py`
    Pillow at 4x, `scripts/*.luau`, `inputs/<game>-full_run.input` copied to
    `testgames/<game>/tests/`); deterministic. Both landscape, fit expand,
    HUD in the top centre (the engine's objective + phone Chat button are
    top left, pause top right). ctest: `testgame_*_playthrough` (with
    sound), `_budgets`, `testgame_shooter_multiplayer`, `_on_a_phone`
    (android-small). Phones: both `online_check.sh` scripts serve each test
    game from px-server and join with `--open lan:0`. In the Windows zip
    as `test games/`. The platformer's route is exact (tick-timed moving
    platform ride): **re-record it after changing that level**; it is not
    run in multiplayer (moving platforms/springs aren't predicted: ~70
    corrections). Gaps are "From the test games (M34)" notes under
    milestones 38, 39, 40, 41, 47, 50, 55, 58, 69, 92, 93, 117.
    Also fixed: on the Android emulator a LAN answer from 10.0.2.3 is kept
    as 10.0.2.2 (`LanSearch::m_onEmulator`); the iOS check waits up to 40 s
    for a turn.
  - **33 The launcher on phones** (ADR 0058, docs/launcher.md#on-a-phone):
    sizes in points (`m_pointScale`; 44-point buttons when `m_touch`:
    handheld or `--touch`; desktop unchanged), bottom tabs when `narrow()`
    (safe width < 600 points), everything inside `safeWindowArea()`,
    `alignRightWrap` (buttons go to the next line if they don't fit), fling
    scrolling, the keyboard per field (`field(Field::...)` after each
    InputText; SDL text input properties via a wrapped
    `Platform_SetImeDataFn`), orientation Any. **`--check-layout`** reads
    every item through Dear ImGui's test-engine hooks
    (`IMGUI_ENABLE_TEST_ENGINE`, our `third_party/imgui_hooks`) and logs
    "Launcher layout on the X page: ... no problems" (or ERROR lines: small
    buttons, words that don't fit, cut off, under the notch); a test run
    with problems fails. `px-player --launcher --device NAME --held
    upright|sideways`. `tools/launcher/launcher_check.sh` runs 80 phone
    page runs (`LAUNCHER_PHONES_ONLY=1` for only those); the Android and
    iOS checks run `--check-layout` too. **Run the phone part after any
    launcher change.** New `--open` pages: `person:NAME`, `report:NAME`,
    `delete`, `forgot`.
    Lessons: the CI emulator is **320 points across** (`--device
    android-small`), narrower than any other screen; the 15% larger text
    is only for phones >= 360 points. On iOS, allowing every orientation
    while the app opens made iOS ignore a game's later "upright" request:
    the launcher allows it after 10 frames, and "Any" sends no geometry
    request (`IosHaptics.mm` logs "iOS screen: ..." 2 s after each turn).
    `--open lan:N` waits 1.5 s so the emulator does not join 10.0.2.3.
  - **32 The website on phones** (ADR 0057, docs/website.md#on-a-phone):
    touch sizes (44 px targets, 16 px fields) only inside
    `@media (pointer: coarse)` in play.css, so desktop is unchanged;
    `env(safe-area-inset-*)` padding; rows scroll sideways; `enterkeyhint`
    etc. in play.html; `keepFieldInView()` and `keepMenuOnScreen()` in
    play.js. **`tools/browser/phone_test.sh build/dev OUT`** audits every
    page on 4 phones (run it after any website change; `PHONE_TEST_ONLY=
    iphone-se` for one phone; locally `NODE_PATH=$(npm root -g)`). In CI it
    uses its own Playwright 1.63 (`PX_PLAYWRIGHT`) because 1.49's Chromium
    cannot emulate safe areas. The accounts SMTP test needs `pip install
    aiosmtpd==1.4.6` locally.
  - **31 Fast on cheap phones** (ADR 0056, docs/performance.md): the player
    draws through `render::FrameRecorder` (`PlayerApp::gfx()`; draw calls
    recorded, replayed only when different from the last frame shown;
    forced once a second and after expose/resize/foreground events;
    always in the browser); skipped frames sleep with `FrameLimiter`, 30
    frames a second after 2 s without change or input; `FramePacer`
    (refresh rate from `SdlPlatform::refreshRate`); **Battery saver**
    setting (auto/on/off, 30 fps, auto at <= 20% via `SdlPlatform::onBattery`);
    `px-player --performance` (a "Performance: ..." line every 5 s) and
    `--battery-level N`; `FrameStats`, `processMemory()`,
    `TextureCache::bytes()`; budgets (`project::checkBudgets`: download
    50 MiB, textures 96 MiB, side 4096) in `px-headless --budgets`, Studio
    Project Settings and ctest; CI: APK <= 30 MiB, browser player <= 6 MiB,
    and the job "Android app (low-end phone)" (`tools/android/perf_check.sh`).
    The launcher slows to 20 fps 2 s after the last input.
  - **25 Phones join online games** (ADR 0050): LAN discovery on the game
    port ("PXLQ"/"PXLA", answers only to local addresses, 50/s), the
    server gives its game package to players who don't have it (protocol
    9), the launcher's "On your network" list, `--open lan:N` and
    `server:ID:N`, platform server numbers and join routes.
  - **26 Phones stay connected** (ADR 0051): protocol 10 resume keys, a
    lost player's place kept 60 s, Away status, reconnect with backoff,
    phone keyboard chat; `--test-tools` (F4 away, F6 drop connection).
  - **27 Touch controls built in** (ADR 0052): floating joystick (fixed and
    D-pad are settings), round buttons sized in millimetres, analog
    movement in every input frame (protocol 11, `InputFrame::moveX/moveY`),
    `Input.moveVector`, `Input.vibrate` (Android vibrator via SDL haptic,
    iPhone Core Haptics in `engine/platform_sdl/src/IosHaptics.mm`, gamepad
    rumble), gamepads on phones.
  - **28 Touch layouts** (ADR 0053): creators place controls in Studio
    (File > Touch Controls, `settings.touchControls` in project.json);
    players move/resize them in the menu ("Move touch controls...", kept
    per game in `touch-layouts/<game id>.json` in the prefs folder).
  - **30 Screens that scale** (ADR 0055): the player's HUD, menu, chat,
    store, notices draw through `render::ScaledRenderer` in "UI pixels"
    (`PlayerApp::ui()`, `uiScreen()`, `toUi()`), sized by
    `render::computeUiScale` (16 points a letter, whole screen pixels,
    never below the game's pixels, menu at least 200x112); Text size
    setting; `IRenderer2D::drawDebugTextScaled` (SDL glyph atlas);
    `settings.display.screenScale {phones, tablets}` for screen items;
    `render::deviceScreens` (iPhone 14 Pro, iPhone SE, Android phone, iPad,
    Android tablet, computer, laptop); Studio's game view previews them
    (combo next to Game camera); `px-player --device NAME`; log line
    "Player text at N screen pixels ... a phone screen" (checked on the
    Android emulator and iOS simulator).
  - **29 Every screen shape** (ADR 0054): our own presentation
    (`render::computePresentation`, applied in `SdlPlatform::applyPresentation`
    with SDL render scale + viewport) draws the game inside the safe area;
    `settings.display.fit: "expand"` grows the game's screen on the longer
    side (top-down example uses it); `settings.display.orientation` per
    game (Android `setRequestedOrientation` via JNI, iOS hint +
    `requestGeometryUpdate`); `px-player --window-size WxH --safe-area L,T,R,B`.
- **Pointers for Milestone 51 "Physics queries and scripts"** (v0.51.0):
  rays (`Physics.raycast`), overlaps (`Physics.overlap(position, size)`, a
  box only) and triggers already go by the true shapes (M50,
  `ScenePhysics`). Missing: **shape casts** (`physics::sweep` and
  `CollisionWorld` have the maths for solids; characters are not among the
  solids), overlap with other shapes, **contact events** (what hit what,
  where, how hard; `RigidWorld` gets Box2D's contacts only inside; characters
  meet things in `pushWhatItMet`), and in **client scripts** `raycast` and
  `findPath` give nothing (`ClientScripts` has no `ScenePhysics`; the client
  has a `SceneSolids`). New API entries: `kBindings` in `Api.cpp`, regenerate
  docs/scripting-api.md; events need `ScriptSystem` lifecycle names (like
  `TriggerEnter`), visual script nodes come from the API reference.
- **Known open issues** (keep honest about them):
  - Nothing has been tried on a **real phone**, gamepad or Mac yet (see the
    "Blockers and open items" table at the top of ROADMAP.md).
  - Physics (M50): its speed on real phones is unmeasured; online, bodies are
    not predicted (pushing one is corrected: puzzle ~40, shooter ~80 times
    over their routes; M56); something pressed hard by a much heavier thing can
    go through a floor one tile thick; a very fast rolling ball sits up to a
    pixel deep; stacks of eight sink about 0.4 px; characters do not climb
    steps, and bodies stop at characters instead of shoving them (M55); the
    level has no friction or bounce of its own (M52).
  - The GPU renderer is proven equal on lavapipe (Linux CI) and on the
    macOS (Metal) and Windows (Direct3D 12) CI runners, never on a real
    graphics chip; its speed is unmeasured. Studio keeps an unused
    window-sized frame texture with it. On phones it is proven only on the
    Android emulator (SwiftShader Vulkan); it has never run on an iPhone,
    real or simulated. The Android 10 line and the start file are guesses
    for real old phones; a player closing the app in its first half second
    looks like a GPU crash (classic until an update or a setting change).
  - The website's phone check flakes sometimes (M36 branch run and M40
    main run: "iPhone 14 Pro upright: #login did not open"); each passed
    on the re-run. Watch it; fix it if it happens again.
  - The Android emulator check once failed at its first start (M46 run
    48629322878): the emulated phone turned while the app started and
    Android destroyed the activity ("Could not create a renderer: Android
    activity has been destroyed"); the re-run passed. Watch it.
  - The two-finger **pinch** to resize touch controls was never driven with
    real input (Xvfb and `adb shell input` have one pointer).
  - `net_reconnect_localhost` flaked once on macOS CI (M43 main run): the
    server never noticed the bot's 20 s silence. ENet checks a timeout only
    when a resend's waiting time runs out, and that time doubles each try,
    so on a slow runner the first check can come after 20 s. Re-run passed.
    If it happens again: a game-level "silent for N s" check in GameServer
    (clients send input every tick) would make it exact.
  - The iOS check failed twice (M47b branch run 49312809874, M48a branch
    run 49983777333) on the launcher's account page held upright: SDL had
    the upright window size but still the sideways safe area insets (iOS
    tells them separately), so the page was 233 points wide. Since 0.48.0
    a test launcher frame counts only once the screen has kept its size and
    safe area for a second (log "Launcher: the screen is now ...; the check
    waits for it to settle"). If it fails again with that line, the insets
    never came: read UIKit's safeAreaInsets directly.
  - Studio's own text boxes take letters from the computer's fonts
    (47d) but Dear ImGui does not shape: Arabic and Indic show unjoined,
    in typing order; on a computer without such fonts they stay "?".
  - Once, a full ASan run reported `unit_tests` failed (output lost); two
    reruns passed. Watch for a flaky test under load.
  - The touch pause button (top right) can overlap a game's own top-right
    HUD text (the Studio phone previews show it; the top-down example's
    score moved to the top centre).
  - On iPad, apps allowed to multitask may ignore orientation locks.
  - The website on phones is checked in emulated Chromium only (no real
    Safari or Android Chrome, no real keyboard).
  - Performance and memory are measured only on emulators (no real cheap
    phone); the browser still draws every frame (skipping there untried).
  - Auto-placed touch buttons with a larger creator size keep the default
    centre (only clamped to the screen).
  - The Smooth look, detail and mipmaps are proven equal in both renderers
    on lavapipe and emulated screens only (no real phone or 4K monitor);
    a copy is chosen per drawing (no blending between copies), so a slowly
    shrinking picture switches copy at a point; tiles drawn below 1/8 can
    show a faint line again.
  - Cameras 2.0 is untried on a real phone; a pixel game at an
    in-between zoom (like 1.5) can differ by a texel between the two
    renderers at exact ties; SDL's software renderer (no GPU, no Vulkan)
    leaves thin gaps between turned tiles; split screen for two players
    on one device is not there (cameras can follow anyone, but input for
    two local players is Milestone 110's).
  - Layers are untried on a real phone; collisions, clicks and scripts
    use placed positions, not where a parallax layer draws things; the
    darkness covers every layer (a per-layer unlit setting is M45's).
  - Posts 2.0 is checked in emulated Chromium only; picking photos on a
    real iPhone (HEIC turned into JPEG by Safari) is untried; pictures
    are files on the platform's own disk (a CDN or cache waits for
    launch); notifications arrive with the 15-second poll only.
  - Shaders are proven equal in both renderers on lavapipe, the macOS
    and Windows CI runners and the Android emulator only, never on a real
    graphics chip (a real chip's sin/exp/division may differ in the last
    digit: a colour step, or a threshold flipping for a pixel); their
    speed on real phones is unmeasured; shaders with `time` and params
    changed smoothly every tick re-bake every frame; only sprites take
    shaders (not tilemaps, texts, particles); `time` is a 32-bit float.
  - Screen effects are proven equal in both renderers on lavapipe, the
    Windows runner and the Android emulator only (on the macOS runner
    Metal's fast maths differs by one colour step in at most 150 pixels:
    `METAL_STEPS`); their speed on real phones is unmeasured; on the
    classic renderer each drawn frame with effects reads the screen back
    and works on the processor (moving effects redraw every frame); they
    cover the whole picture (not one layer or camera); the effects
    picture check is the slowest test (~3 min alone; the ASan job runs it
    too: TIMEOUT 600).
  - Soft light and shadows are proven equal in both renderers on
    lavapipe, the macOS and Windows runners and the Android emulator
    (there OpenGL ES may be 2 steps off: each light rounded before they
    are added; Android category 5); untried
    on a real phone; shadows are flat (no heights), black, and cost a
    light-sized picture per light with shadows each drawn frame; a light
    inside a caster is fully hidden; on parallax layers lights and
    casters meet only on the same view.
  - Normal maps are proven equal in both renderers on lavapipe, the macOS
    and Windows runners and the Android emulator, never on a real
    graphics chip or phone;
    their cost on real phones is unmeasured (a second drawing of lit
    layers, a light-map-sized picture, and per light a shaded cell; the
    classic renderer reads the normal picture back and shades on the
    processor); no shine (specular), bumps cast no shadows, particles and
    texts take no normal map; turned sprites use normal colours turned on
    the processor.
  - Outline fonts are proven equal in both renderers on lavapipe and
    emulated screens only, never on a real phone; letters are drawn on
    the processor the first time each is needed at a size (an atlas
    restart redraws them all: a stall the frame it happens); Thai, Lao,
    Khmer, Burmese lines break only at spaces (need a dictionary); no
    vertical writing; fallback fonts follow list order, not language; the
    chat's fallback letters were never tried with real typing; `align`
    does not follow the direction. Shaping is proven against HarfBuzz 8.3
    on Arabic, Hebrew, Latin and 15 Indic/South-East Asian scripts with
    Noto fonts only (no Nastaliq/cursive font, no old-spec Indic font, no
    Tibetan/Mongolian font tried).
  - Rich text is proven equal in both renderers on lavapipe and emulated
    screens only, never on a real phone; bold and slanted letters are made
    from one weight (not the font's own bold/italic files); one text cannot
    switch fonts; pictures in texts do not animate; the chat, the
    objective line and Buttons do not read tags; Studio's tag buttons were
    never clicked with real input in CI (the smoke test uses their logic).
  - Groups (49a, 49b) are checked in emulated Chromium on four phones and
    the desktop only (no real Safari or Android Chrome); notifications and
    shouts arrive with the 15-second poll; a group has no wall of its own
    (a community does that) and no funds (a group's earnings go to its
    owner); scripts read a player's groups once, when they join (a role
    changed during a game counts from the next join); Studio's Publish as
    was clicked against a local platform once, its Edit window's Group
    choice was not.
  - Text effects are proven equal in both renderers on lavapipe and
    emulated screens only, never on a real phone; letters only move up,
    down and sideways (no turning, growing, colour cycling); one typing
    sound per text (no voice pitch); a waving, shaking or typing text is
    drawn every frame (battery while it moves); the typing sound was
    heard only through the dummy audio driver here.
  - Smooth movement is untried on a real phone or a 120 Hz screen;
    pictures are drawn up to one tick behind; pixel-art sampling can mix
    in a pixel of the next frame at a sprite sheet frame's edge when
    turned; only Transforms and the camera blend between ticks (not
    animation frames, particles, colours).

## 6. How a milestone is done (the workflow)

1. **Read** the milestone in ROADMAP.md, the code it touches, the relevant
   ADRs and docs. Make a **task list** (TaskCreate) with the stages; the
   last tasks are verification and the report.
2. **Implement** in small steps, building as you go (`cmake --build build/dev`).
   Engine logic in `engine/`, testable without UI; Studio editing logic in
   `engine/editor`, drawing in `apps/studio`.
3. **Studio tools, docs, an example** (rule 3): a Studio window or setting
   for the feature, the guide in `docs/` (plain language, with a screenshot
   when visual), the format in `docs/project-format.md` when project.json
   changes, scripting API entries regenerate `docs/scripting-api.md`, and
   an example (the examples in `examples/` or a template) that uses it.
4. **Tests**: unit tests (doctest) in `tests/`; SDL-level tests in
   `tests/test_sdl_platform.cpp` (ctest `sdl_platform_devices`, real SDL
   with the dummy video driver, virtual gamepads); Studio's smoke test
   (`StudioApp::runSmokeTest`, frame-numbered steps) when Studio changes;
   CI scripts for phones (`tools/android/emulator_check.sh`,
   `tools/android/online_check.sh`, `tools/ios/online_check.sh`) when
   phones are involved: they read the player's log lines, so log a clear
   line for anything a phone check must see.
5. **ADR**: a new `docs/adr/00NN-name.md` (copy the style of the last one:
   Context, Decision, Consequences) and a line in `docs/adr/README.md`.
   The last one is **0080**.
6. **Version**: the minor version is the milestone number (Milestone 30 =
   `0.30.0`). Change it in:
   - `CMakeLists.txt` (`project(... VERSION x.y.z)`),
   - `platforms/android/app/build.gradle` (`versionCode` = minor*100 +
     patch, e.g. 3000; `versionName '0.30.0'`),
   - `README.md` ("Current status (version x.y.z)" and the sentence listing
     done milestones),
   - `ARCHITECTURE.md` (the "(vx.y.z)" mention; module rows if boundaries
     moved),
   - `docs/start-here.md` (the zip name `ProjectPixel-x.y.z-windows`),
   - then reconfigure (`cmake -S . -B build/dev`), rebuild and **resave the
     examples**: `build/dev/apps/headless/px-headless examples/platformer --resave`
     and the same for `examples/topdown` (writes engineVersion).
7. **ROADMAP.md**: update "Current focus"; add a section
   `## Milestone NN: Title (**Done**)` just before "## Next milestones..."
   with a short intro (ADR and guide links), a `- [x]` checklist of what
   was built, and a **"Verified:"** paragraph (what ran where, what was
   seen in real-input runs, then the CI run id and result); mark the item
   in the list `NN. (**Done**) ...`.
8. **Verify** (section 7), **commit, push, watch CI**, fix what CI finds
   (a fix after the release was made = patch version, section 8), record
   the CI run(s) in the roadmap's "Verified" paragraph in a follow-up
   commit `Roadmap: Milestone NN verified in CI (vx.y.z)`, update section 5
   of this file, then the **short report**.

## 7. Verification, every milestone

All of these, every time:

1. **All tests**: `cd build/dev && ctest -j4` (49 tests; `unit_tests` is
   `build/dev/tests/px_tests`, run a subset with `-tc="Name*"`).
2. **ASan+UBSan**: `cmake --preset asan` once, then
   `timeout 590 cmake --build build/asan -j2` (repeat until "no work to
   do"; it is slow and **gets OOM-killed if built with more jobs or while
   other heavy work runs**), then
   `cd build/asan && SDL_AUDIO_DRIVER=dummy ctest -j2` (the dummy audio
   driver avoids ALSA leak noise). **Run it without `DISPLAY` set**: with
   it, libdbus autolaunches through X11 and LeakSanitizer fails every SDL
   test on a 1 KiB leak in `SDL_DBus_Init`.
3. **Windows build with MinGW** (compile only: **Wine is broken in this
   container**, don't try to run the .exe):
   `cmake -S . -B build/mingw -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-x86_64.cmake`
   then `timeout 590 cmake --build build/mingw -j2` until done (needs
   `g++-mingw-w64-x86-64-posix`; install with apt if missing).
4. **Real input under Xvfb, with screenshots you actually look at**:
   ```sh
   Xvfb :99 -screen 0 1280x800x24 >/dev/null 2>&1 &   # once
   export DISPLAY=:99 SDL_AUDIO_DRIVER=dummy
   ./build/dev/apps/player/px-player examples/platformer --touch --verbose > /tmp/p.log 2>&1 &
   click(){ xdotool mousemove $1 $2 mousedown 1; sleep 0.12; xdotool mouseup 1; }
   xdotool key Escape            # keys
   import -window root /tmp/s.png; convert /tmp/s.png -crop 960x540+160+130 /tmp/s_c.png
   ```
   then view the PNG with the Read tool. A 960x540 window sits at (160,130)
   on that screen. `--touch` makes the mouse a finger (drag with
   `mousedown`, several `mousemove`, `mouseup`). Studio:
   `./build/dev/apps/studio/px-studio <copy of a project>` (use a copy in
   /tmp so nothing is saved into `examples/`). **Afterwards delete**
   `~/.local/share/ProjectPixel/player/settings.txt` and
   `~/.local/share/ProjectPixel/player/touch-layouts/` so manual runs don't
   change later runs. Runs with `--frames N` use default settings
   (deterministic) and can save `--screenshot path`.
5. **Commit and push**, then **CI with all 15 jobs green** (section 8).
6. **Record the CI run ids** in ROADMAP.md, then the report.

## 8. Git, CI and releases

- Push: `git push -q origin main` (a "repository moved" notice is harmless).
  Commit straight to `main` (that is how this project works). Commit
  messages: a title line, a plain paragraph, then **the attribution lines
  the session's system reminder gives** (`Co-Authored-By: ...` and
  `Claude-Session: ...` for the current session).
- **Never push tags.** A tag push was refused (HTTP 403) by the proxy: do
  not retry it or route around it. Releases are automatic: the **Windows
  download** CI job tags `vX.Y.Z` and makes the GitHub release when
  `CMakeLists.txt`'s VERSION is new and that job passes, **even if other
  jobs fail**. Later pushes of the same version change nothing on the
  Releases page. So **a fix that must ship after a release needs a patch
  version** (as 0.25.1, 0.27.1, 0.29.1, 0.29.2 were): bump everything in
  section 6 step 6 to x.y.(z+1).
- The `gh` CLI works for runs but **GraphQL is not available** here:
  - `gh run list --limit 1 --json databaseId,status,headSha`
  - `gh run view <id> --json status,conclusion,jobs --jq '.jobs[] | "\(.name): \(.status) \(.conclusion)"'`
  - job logs: `gh api repos/KasriXD/ProjectPixel/actions/jobs/<jobId>/logs > /tmp/job.log`
    (`gh run view --log` does not work here)
  - releases: `gh api repos/KasriXD/ProjectPixel/releases --jq '.[0].tag_name'`
    (`gh release list` fails: GraphQL)
- **The 15 CI jobs** (`.github/workflows/ci.yml`): Linux GCC, Linux Clang,
  Linux ASan+UBSan, Linux headless (no SDL), Windows MSVC, macOS Apple
  Clang, Windows download, WebAssembly (experimental), Browser cross-play,
  Container image, Container image with the browser player (experimental),
  Android app, Android app (emulator), Android app (low-end phone), iOS app
  (simulator). A run takes
  about 30-35 minutes; Windows download, iOS and the Android emulator
  finish last. Wait with `sleep` in foreground commands (max 600 s each).
- The Android emulator job runs `tools/android/emulator_check.sh` (launcher,
  the game on the device, touch joystick, jump, vibration via
  `dumpsys vibrator_manager`, a moved touch button that stays moved) and
  `tools/android/online_check.sh` (LAN game from a px-server on the
  computer, chat with the phone keyboard, background and airplane mode,
  an upright game that must turn the phone, a platform game's server
  list). The emulated phone is **640 x 320 at 160 dpi**, so a 320 x 180
  game shows at 1x with borders; it reaches the computer at `10.0.2.2`.
  The low-end job runs `tools/android/perf_check.sh` on Android 11 with 2
  cores and 2 GB: it reads the player's "Performance:" lines (frame work
  p95 <= 33 ms, memory (larger of PSS and resident) <= 256 MiB, <= 5 frames drawn a second behind the
  menu, <= 30 fps with the battery saver after `dumpsys battery unplug` and
  `set level 15`).
  The iOS job runs `tools/ios/online_check.sh` on a simulated iPhone
  (1206 x 2622). The checks parse the player's log lines (for example
  "Touch controls on the screen: ...", "Screen WxH (safe area ...), the
  game WxH at Nx", "Held sideways").

## 9. The code map

Read `ARCHITECTURE.md` for the full module table. In short:

| Where | What |
|---|---|
| `engine/core` | logging, `Result`/`Status`/`makeError`, math (`Vec2`, `Vec2i`, `Rect` with `contains`), `Color`, `Guid`, file systems, `FixedStepClock`, `Key`, sandbox |
| `engine/assets` | asset ids, registry, image decoding |
| `engine/shading` | the shader language: compiler, the shader machine on the processor (docs/shaders.md) |
| `engine/scene` | entities, components (`Components.hpp`), component descriptors (`ComponentInfo.cpp`), where colliders are (`Colliders.hpp`) |
| `engine/physics` | shapes (`Shapes.hpp`), characters (`CollisionWorld`, `Mover.cpp`), rigid bodies (`RigidWorld`: Box2D), raycasts, A* |
| `engine/project` | project.json (`ProjectFormat.cpp`), scenes, prefabs, packages, touch layouts, display settings |
| `engine/scripting` | Luau VM sandbox, `ScriptSystem`, the API (`Api.cpp`, `kBindings`), visual scripts (`Graph.cpp`) |
| `engine/runtime` | `GameSession` (implements `IScriptHost`), input (`Input.hpp`: actions, `InputFrame`), movement (`Movement.cpp`), physics in the scene (`ScenePhysics`), `TouchControls`, client scripts (`ClientScripts`) |
| `engine/render` | `IRenderer2D`, cameras, text, scene rendering, particles, lighting, `ShapeTextures` (smooth circles), `Presentation` |
| `engine/platform_sdl` | `SdlPlatform` (window, input, fingers, gamepads, vibration, presentation, orientation), `SdlRenderer2D`, `SdlAudio`, `IosHaptics.mm` |
| `engine/net` | protocol (`Protocol.hpp`, `kProtocolVersion` = **22**), `GameServer`, `GameClient`, replication, encryption, LAN (`Lan.cpp`), game sharing |
| `engine/online` | the platform client, package checks, stores |
| `engine/editor` | Studio's model without UI (`EditorProject`, `SceneDocument` with undo, library) |
| `apps/player` | `PlayerApp.cpp` (the game: input, HUD, menu, touch controls), `PlayerChat.cpp`, `PlayerTouchLayout.cpp`, `PlayerSettings`, `Launcher.cpp` (ImGui launcher sharing the window), `main.cpp` |
| `apps/studio` | Studio (Dear ImGui): `StudioApp.cpp` (menus, smoke test), `Ribbon.cpp` (tabs Home/Insert/Test/View/Publish), panels (`ProjectSettingsPanel`, `TouchControlsPanel`, `ViewportPanel`, ...) |
| `apps/headless`, `apps/server` | px-headless, px-server |
| `services/platform` | px-platform and the website (`web/`) |
| `platforms/android` | the Android app (Gradle; `AndroidManifest.xml`, `PlayerActivity.java`); the iOS app is built from `apps/player` (`apps/player/ios/Info.plist.in`) |
| `examples/` | `platformer`, `topdown` (generated by `tools/`, see CONTRIBUTING.md) |
| `testgames/` | the test games `hd-platformer`, `shooter`, `physics-puzzle`, `isometric` (generated by `tools/generate_test_games.py`, docs/test-games.md) |
| `templates/`, `library/` | Studio's templates and Toolbox (generated) |
| `tools/` | generators, CI scripts (android, ios, browser, launcher, net, package) |
| `docs/` | guides (start-here, studio, input-devices, multiplayer, scripting, project-format, ...), `adr/` |

Binaries after building `build/dev`: `apps/player/px-player`,
`apps/studio/px-studio`, `apps/headless/px-headless`,
`apps/server/px-server`, `services/platform/px-platform`,
`tests/px_tests`, `tests/px_sdl_tests`.

Useful px-player options: `--touch`, `--frames N`, `--screenshot FILE`,
`--verbose`, `--window-size WxH`, `--safe-area L,T,R,B`, `--scale N`,
`--window-pos X,Y`, `--test-tools`, `--connect HOST:PORT`, `--host`,
`--name NAME`, `--launcher --open local:N|lan:N|server:ID:N`. Run with
`--help` for all.

Regenerated references (tests fail when stale):
`px-headless --print-api-reference > docs/scripting-api.md` and
`px-headless --print-component-reference > docs/components.md`.

## 10. Conventions (from CONTRIBUTING.md, plus what we do)

- C++20, `.clang-format` (4 spaces, 120 columns), warnings as errors in
  `dev`/`asan`. `PascalCase` types, `camelCase` functions, `m_` members,
  `kPascalCase` constants. One module = one folder, `px_<module>` library,
  `namespace px::<module>`. Return `Result<T>`/`Status` across modules; no
  exceptions across boundaries; errors that tell a creator what and where.
- Comments explain **why**, in plain English. Docs are written for
  beginners: short sentences, everyday words ("held sideways", "game
  pixels"), examples, a screenshot for visual features.
- New script API: one `kBindings` entry in `Api.cpp` (availability,
  signature, description, and the **`pure` flag only for functions without
  side effects**: visual scripts build "data" nodes from pure functions,
  and a pure function that returns nothing crashes the graph test). Validate
  every argument. Regenerate `docs/scripting-api.md`.
- Changing a network message: raise `kProtocolVersion`, keep decoders
  strict, add malformed cases to the fuzz test in `tests/test_net.cpp`.
- project.json fields: new optional fields are written only when changed
  (old projects stay byte-identical), validated on load with clear errors,
  documented in `docs/project-format.md`, round-trip tested.
- Keep the simulation deterministic (fixed ticks, input frames, no clock
  reads in gameplay).
- Big new features get an ADR. New dependencies: `docs/dependencies.md`,
  pinned with hashes.

## 11. Environment notes and lessons learned

- Work in the repository checkout (it has been `/home/claude/projectpixel` and `/home/user/ProjectPixel`). A new container may not have the
  build folders: configure with `cmake --preset dev` (and `asan`, and the
  MinGW command above). Builds are slow: use `timeout 590` and repeat.
- Python edit scripts with `assert old in text` before replacing are a safe
  way to make many exact edits at once.
- **Apple's standard library has no `std::from_chars` for floating-point
  numbers**: use `std::strtof` (this broke the macOS and iOS builds once).
- Dear ImGui here is new: `ImDrawList::AddRect(min, max, col, rounding,
  thickness, flags)`; the old order (flags before thickness) is deleted.
- `SdlPlatform::mouse()` returns `std::optional<Vec2>`.
- SDL is 3.4: `SDL_ConvertEventToRenderCoordinates` accounts for render
  scale and viewport, which our presentation relies on. `SDL_RenderClear`
  ignores the viewport. Screenshots (`SDL_RenderReadPixels`) read the
  game's area only.
- On the Android emulator, LAN answers can also arrive "from" `10.0.2.3`
  (the emulator's own address, not joinable): the search keeps a server at
  the first address found, prefers this computer and `10.0.2.2` on Android,
  and asks `10.0.2.2` every round.
- `gh` GraphQL commands fail; use the REST forms in section 8.
- **Phone checks pass options through two filters**: the Android app only
  takes the start options listed in `PlayerActivity.getArguments()`
  (a whitelist), and a game started by the launcher only gets what
  `Launcher::gameOptions()` copies. A new option a phone test needs must
  be added to both (M31 lost a CI round to this).
- GitHub's side sometimes fails a job before it tests anything (the
  emulator's system image download "Error on ZipFile unknown archive", or
  macOS waiting 15 minutes for a runner and then "cancelled" with no
  steps): re-run only those jobs once the run ends,
  `gh api -X POST repos/KasriXD/ProjectPixel/actions/runs/<id>/rerun-failed-jobs`
  (M37's main run needed two re-runs; M50: three of the last four runs lost
  an Apple job this way, and those that were re-run passed).
- To try CI changes without making a release, push to the claude branch
  first (`git push origin HEAD:claude/...`): the release only happens on
  `main`. Then push to `main`.
- Frames are skipped when nothing changed, so anything drawn must go
  through `gfx()` (or `ui()`), never `m_platform->renderer()` directly.
- A check on ticks played in N frames must accept more than N: a slow
  runner plays extra ticks to catch up (the launcher check's "the network
  game did not play" was "Finished 243 ticks", four CI failures, fixed in
  0.46.0). Read the log a failing check prints before calling it a flake.
- Software graphics chips (lavapipe, SwiftShader on the Android emulator)
  run the general shader machine slowly: a built-in program used every
  frame gets its own path in the shader (as normal shading did).
- Background commands are stopped a few minutes after a reply ends; run
  what must finish in the foreground.
- Xvfb has no window manager: windows have no decorations and appear
  centred.
- A pointer into a list (`project.asset(id)`, a component) is gone after
  something is added to that list. Lists grow in other steps on Windows
  than here, so such a mistake can show only there (M50: the smoke test
  kept an asset entry; MSVC's list was full at 28 assets). To look for
  them all at once: a copy of the repository (`git worktree`) with
  `shrink_to_fit()` around the `push_back` in `AssetRegistry::add` and
  `ComponentPool::set`, built with the `asan` preset.
- After a button in a Studio panel did something, what was read before it
  (the selection, `tilesetFor()`, a component) may be gone: read it again.
- nlohmann's JSON throws more than `parse_error`: `out_of_range` for `1e999`
  when reading, and `type_error` from `dump()` on half a letter (a text cut
  in the middle of one). Catch `json::exception`, cut texts with
  `utf8::truncate`, write with `error_handler_t::replace` (the `written()`
  helpers). It would have ended a whole game server.
- A robot that pressed, dragged and typed at random in Studio (seeds; one
  action every few frames through `ImGui::ActivateItemByID` and mouse events
  on what `SharedIds`' hook reports; only what a person could reach; drawing
  every tenth frame; the build with moving lists above, with ASan) found
  eight mistakes in an hour that no test had, also by what Studio's log
  complained about ("was not saved because it would not load"): build it in
  with Milestone 138.
- What shows only on Windows: put a small temporary workflow on the claude
  branch (`runs-on: windows-2022`, one target, one test: 6 minutes instead
  of 35) and take it out again before `main`.

## 12. Milestone history (0-24, before the current list)

0 repository and engineering foundation, 1 engine prototype, 2 gameplay
and scripting (Luau), 3 native Studio foundation, 4 multiplayer prototype,
5 visual scripting and expanded engine (prefabs, animation clips,
tilesets), 6 platform backend and publishing, 7 cross-platform clients
(browser cross-play, HTTPS, gamepads, touch, Android and iOS apps in CI),
8 launcher and social, 9 internet readiness (encrypted game traffic,
sandboxed servers, email), 10 game audio and text, 11 easy start (the
ready-to-run Windows download, double-click start files, the tutorial in
Studio, docs/start-here.md), 12 the website, 13
avatars, catalog and Pixels, 14 website 2.0, 15 website 3.0, 16 the store
(paid games, in-game purchases), 17 engine power (particles, lighting,
game UI, physics, path-finding, tweens, bigger worlds), 18 Studio 2.0, 19 polish
pass, 20 look and feel, 21 script editor 2.0, 22 game structure (services
such as Server Scripts and Player Screen), 23 client scripts and players,
24 text chat. ROADMAP.md has each section with its checklist and how it
was verified.

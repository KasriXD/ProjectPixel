# ADR 0047: The game tree: services as fixed entities in each scene, module scripts found by name

- Status: Accepted
- Date: 2026-12-04

## Context

The founder asked for a game structure like the one creators know from other
platforms, under our own names and icons: a tree of services (a world, shared
storage, server scripts, server storage, lighting, sound, teams, chat, ...),
scripts that live in it, and module scripts that scripts share with
`require`. Until now a scene was a flat list of entities with a hierarchy;
scripts were attached to entities; there was no way to share code; nothing
was kept out of the level.

The engine draws, simulates and replicates every entity of a scene, and many
systems walk all entities. Studio's Explorer, undo, copy and paste and the
file format all work on one `scene::Scene`.

## Decision

1. **Services are entities.** Each scene has eight top-level entities with a
   `Service` component (World, Atmosphere, Shared, Server Scripts, Server
   Vault, Audio, Teams, Chat), with fixed ids, written after the other
   top-level entities. One tree, so selection, undo, saving and the Explorer
   keep working; `scene/Services.hpp` says what each may hold and checks it
   (`canHold`, `placeProblems`), the scene loader adds missing services and
   refuses broken trees, and Studio's document refuses edits that would break
   them.
2. **The World holds nothing itself**: the World's entities are the scene's
   ordinary top-level entities, as before. So every existing scene, script
   (`entity.parent` is still nil at the top), system and test is unchanged,
   and converting a project only adds the services.
3. **Storage leaves the world when a game starts.** `runtime::takeStorage`
   moves what Shared and Server Vault hold into a separate scene and puts the
   services after the World's entities. The session, the multiplayer server
   and every client do it the same way, so they start from the same world
   (the content hash still agrees). `World.spawn` copies an object from there
   (with ids derived from the spawn, so the same every run) before looking
   for a prefab. Snapshots never include what Server Scripts holds. Server
   Scripts' entities may only have scripts (validated), so they never draw
   or collide; the renderer and Studio's picking draw only the world
   (`WorldFilter`), since Studio edits the whole tree.
4. **Scripts in the tree are entities too**: a server script is an entity in
   Server Scripts with a `Scripts` component (the same behaviour model, its
   `self.entity` is its item); a module script is an entity with a
   `ModuleScript` component pointing at a Luau file.
5. **`require(name)` finds a module script by its name in the tree**, as the
   tree is the truth (deleting the item removes the module). The session
   builds the list of modules (names must be unique) before storage leaves
   the world; the `ScriptSystem` gets it as an option. A module runs once per
   VM in its own environment, inside a protected call so a failure never
   leaves it marked as loading; loops and depth are errors, and it must
   return exactly one value. Studio checks scripts with the open scene's
   modules, and checks a module by requiring it.
6. **Services are not entities to scripts** (`pushEntity` gives nil), so no
   script can destroy or move one, except the Atmosphere through
   `World.atmosphere()`, which only lets its darkness be changed.
7. Settings that were the scene's stay in the scene's settings and are shown
   on their service: background (Atmosphere), kill plane (World), and new,
   music from the start (Audio). The darkness is a `Lighting` component on
   the Atmosphere.

## Alternatives considered

- **Separate scenes per service** (the world in one `Scene`, storage in
  others): no filtering needed at run time, but Studio's document, undo,
  selection and Explorer would have to span several scenes.
- **A World entity that is the parent of the level**: true to the picture,
  but every top-level entity would get a parent, changing `entity.parent`
  for scripts, transforms and replication for every existing game.
- **`require` by asset name, project-wide**: simpler for the engine (no
  scene needed), but then the tree would show where a module lives without
  meaning it, and the client/server boundary of Milestone 23 could not follow
  the tree.

## Consequences

- Every scene file is format 4; old ones are converted when read and written
  in the new format when saved. The examples have their rules in Server
  Scripts and their music in Audio; Toolbox rules go into Server Scripts and
  the Darkness onto the Atmosphere.
- The services are per scene (per level), like separate places.
- What Server Scripts and Server Vault hold is still in the game's download;
  Milestone 23 (scripts on players' computers, with the safety boundary)
  leaves it out of the players' download. Until clients run scripts, Shared
  matters to the server only.
- Teams and Chat are places in the tree until Milestones 23 and 24.

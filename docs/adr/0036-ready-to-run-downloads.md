# ADR 0036: A ready-to-run Windows download, built by CI, and a tutorial inside Studio

- Status: Accepted
- Date: 2026-12-01

## Context

Until now, using Project Pixel meant installing a compiler and CMake,
building from source and finding the programs in build folders. The founder
reported that it was "really hard to understand" how to start the game or
Studio. Creators and players will not build software; the first minutes
decide whether they stay.

## Decision

1. **A zip file per version for Windows**, made by CI on every push (an
   artifact) and put on the GitHub Releases page for version tags (`v*`).
   It holds the programs, the examples, the starter library, the guides as
   web pages, a *Start Here* page, two helpers to play together on a
   network and the third-party notices (`tools/package/make_package.py`).
   The programs find these folders next to themselves.
2. **No installer and no runtime to install.** The Visual C++ runtime is
   linked into the programs (`CMAKE_MSVC_RUNTIME_LIBRARY`), SDL is static;
   CI checks the programs import only Windows' own DLLs. Extracting the zip
   is the installation; deleting the folder removes it.
3. **The download is tested as a person would use it**: CI unzips it into a
   new folder and runs the player (with no game named, and through the
   launcher), a playthrough and Studio's tutorial from there.
4. **Programs carry icons and version details** (Windows resources), so they
   are recognisable in Explorer and on the taskbar.
5. **Not signed yet.** Windows SmartScreen asks once per program; the guide
   says how to continue.
6. **A tutorial in Studio**: a window that says the next step of a first
   level and ticks it off when the scene shows it (a hero, ground, coins, a
   way to win) or the creator does it (plays, wins, saves). The steps are an
   editor model (`editor::Tutorial`), unit tested; a smoke test goes from the
   welcome screen through every step with the real UI.
7. **Plain guide first**: `docs/start-here.md`, linked first from the README,
   Studio's Help menu and the download.

## Alternatives considered

- **An installer (MSI, Inno Setup)**: Start-menu entries and uninstall, but
  another tool to maintain and sign, and administrator prompts. A zip is
  enough until there is a signing certificate.
- **The Microsoft Store or winget**: needs signing and accounts; later.
- **Only build scripts**: `Build.cmd` helps people who want to change the
  engine, but still needs Visual Studio's Build Tools (several GB).

## Consequences

- People can play and make games on Windows within minutes of downloading.
- Each release is a tag: bump the version in `CMakeLists.txt`, push, tag
  `vX.Y.Z`, push the tag (CONTRIBUTING.md).
- SmartScreen warnings until the programs are signed (a code-signing
  certificate costs money and identity checks).
- macOS and Linux downloads are not made yet; they build from source.

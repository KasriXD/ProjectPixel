#!/usr/bin/env python3
"""Makes the ready-to-run download (docs/start-here.md): the programs, the
examples, the starter library, the guides as web pages, a "Start Here" page,
helpers to play together and the third-party notices, in one zip file.

    python3 tools/package/make_package.py --build-dir build/windows --config Release --out dist

--config is the configuration folder of a multi-configuration build (Visual
Studio); leave it out for Ninja and Make builds (MinGW). The guides are
turned into HTML with Python-Markdown (pip install markdown). Prints the
zip's path; --check runs the packaged programs once from a copy of it.
"""
import argparse
import html
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
REPOSITORY = "https://github.com/KasriXD/ProjectPixel"

# Program, folder in the build, needed.
PROGRAMS = [
    ("px-studio", "apps/studio", True),
    ("px-player", "apps/player", True),
    ("px-server", "apps/server", True),
    ("px-headless", "apps/headless", True),
    ("px-platform", "services/platform", False),
]

# Licences of the code and the font compiled into the programs.
NOTICES = [
    ("SDL 3 (windows, input, sound, drawing)", "_deps/sdl3-src/LICENSE.txt"),
    ("nlohmann/json", "_deps/nlohmann_json-src/LICENSE.MIT"),
    ("Mbed TLS (HTTPS)", "_deps/mbedtls-src/LICENSE"),
    ("Luau (scripting)", "third_party/luau/LICENSE.txt"),
    ("Dear ImGui (Studio's interface)", "third_party/imgui/LICENSE.txt"),
    ("ENet (networking)", "third_party/enet/LICENSE"),
    ("cpp-httplib (HTTP)", "third_party/httplib/LICENSE"),
    ("Monocypher (encryption)", "third_party/monocypher/LICENCE.md"),
    ("stb libraries (images, Ogg Vorbis, fonts)", "third_party/stb/LICENSE"),
    ("qoa.h (sound)", "third_party/qoa/LICENSE"),
    ("Press Start 2P (the built-in font, as \"Pixel Default\")", "third_party/fonts/press-start-2p/OFL.txt"),
    ("Inter (Studio's interface font)", "third_party/fonts/inter/OFL.txt"),
    ("JetBrains Mono (Studio's script font)", "third_party/fonts/jetbrains-mono/OFL.txt"),
]

STYLE = """
:root { color-scheme: light dark; --fg: #1d2330; --bg: #fbfbfd; --dim: #5b6472; --line: #d9dde5; --code: #eef1f6;
        --link: #1f5fbf; --accent: #2a6fd6; }
@media (prefers-color-scheme: dark) {
  :root { --fg: #e6e9ef; --bg: #15181e; --dim: #9aa3b2; --line: #2c323d; --code: #20252e; --link: #7fb0ff; --accent: #7fb0ff; }
}
body { margin: 0; background: var(--bg); color: var(--fg); font: 16px/1.6 system-ui, "Segoe UI", sans-serif; }
main { max-width: 52rem; margin: 0 auto; padding: 1.5rem 1rem 4rem; }
nav { max-width: 52rem; margin: 0 auto; padding: .75rem 1rem 0; font-size: .9rem; color: var(--dim); }
a { color: var(--link); }
h1 { font-size: 2rem; margin: .5rem 0 1rem; } h2 { margin-top: 2.2rem; border-bottom: 1px solid var(--line); padding-bottom: .3rem; }
h3 { margin-top: 1.6rem; }
code { background: var(--code); padding: .1em .35em; border-radius: 4px; font-size: .92em; }
pre { background: var(--code); padding: .8rem 1rem; border-radius: 6px; overflow-x: auto; }
pre code { background: none; padding: 0; }
table { border-collapse: collapse; margin: 1rem 0; display: block; overflow-x: auto; }
th, td { border: 1px solid var(--line); padding: .35rem .6rem; text-align: left; vertical-align: top; }
img { max-width: 100%; border: 1px solid var(--line); border-radius: 6px; }
kbd { border: 1px solid var(--line); border-bottom-width: 2px; border-radius: 4px; padding: 0 .3em; font-size: .9em; }
"""


def version():
    text = open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8").read()
    match = re.search(r"project\(\s*\w+\s+VERSION\s+([0-9.]+)", text)
    if not match:
        sys.exit("CMakeLists.txt has no project version")
    return match.group(1)


def program_path(build, folder, name, config):
    for candidate in (os.path.join(build, folder, config or "", name + ".exe"),
                      os.path.join(build, folder, config or "", name)):
        if os.path.isfile(candidate):
            return candidate
    return None


def slug(text, separator):
    # GitHub's heading anchors: lower case, punctuation dropped, spaces to dashes.
    text = re.sub(r"<[^>]+>", "", text).strip().lower()
    text = re.sub(r"[^\w\- ]", "", text)
    return text.replace(" ", separator)


def to_html(markdown_text, title, prefix, page_dir=""):
    """One guide as a web page. `page_dir` is the guide's folder inside docs/
    ("" or "adr"); `prefix` leads from the page to docs/ ("" for docs/*.html,
    "../" for docs/adr/*.html, "docs/" for the Start Here page next to the
    programs). Links to other guides stay in the download; links to anything
    else in the repository go to its page on GitHub."""
    import markdown
    body = markdown.markdown(markdown_text, extensions=["tables", "fenced_code", "toc"],
                             extension_configs={"toc": {"slugify": slug}})

    def link(match):
        attribute, target = match.group(1), match.group(2)
        if re.match(r"^[a-z]+:|^#|^mailto:", target):
            return match.group(0)
        path, _, anchor = target.partition("#")
        anchor = "#" + anchor if anchor else ""
        inside = os.path.normpath(os.path.join(page_dir, path)).replace(os.sep, "/")
        if inside.startswith(".."):  # outside docs/: the repository's page
            outside = os.path.normpath(os.path.join("docs", page_dir, path)).replace(os.sep, "/")
            return f'{attribute}="{REPOSITORY}/blob/main/{outside}{anchor}"'
        if inside.endswith(".md"):
            return f'{attribute}="{prefix}{inside[:-3]}.html{anchor}"'
        if inside.startswith("images/"):
            return f'{attribute}="{prefix}{inside}{anchor}"'
        return f'{attribute}="{REPOSITORY}/blob/main/docs/{inside}{anchor}"'

    body = re.sub(r'(href|src)="([^"]*)"', link, body)
    nav = f'<nav><a href="{prefix}start-here.html">Start here</a> · Project Pixel {version()}</nav>'
    return (f'<!doctype html>\n<html lang="en"><head><meta charset="utf-8">'
            f'<meta name="viewport" content="width=device-width, initial-scale=1">'
            f"<title>{html.escape(title)}</title><style>{STYLE}</style></head>"
            f"<body>{nav}<main>{body}</main></body></html>\n")


def title_of(markdown_text, fallback):
    match = re.search(r"^# (.+)$", markdown_text, re.M)
    return match.group(1).strip() if match else fallback


def write_docs(target):
    """docs/*.md as web pages and as they are (for Studio's guide reader), with their
    pictures; returns the Start Here page."""
    docs = os.path.join(ROOT, "docs")
    out = os.path.join(target, "docs")
    os.makedirs(out)
    shutil.copytree(os.path.join(docs, "images"), os.path.join(out, "images"))
    for dirpath, _, files in os.walk(docs):
        rel = os.path.relpath(dirpath, docs)
        if rel.startswith("images"):
            continue
        for name in files:
            if not name.endswith(".md"):
                continue
            text = open(os.path.join(dirpath, name), encoding="utf-8").read()
            page_dir = "" if rel == "." else rel.replace(os.sep, "/")
            depth = "" if rel == "." else "../" * (rel.count(os.sep) + 1)
            page = to_html(text, title_of(text, name[:-3]), depth, page_dir)
            os.makedirs(os.path.join(out, rel), exist_ok=True)
            open(os.path.join(out, rel, name[:-3] + ".html"), "w", encoding="utf-8").write(page)
            # The guide itself too: Studio's guide reader shows it inside Studio.
            shutil.copy2(os.path.join(dirpath, name), os.path.join(out, rel, name))
    start = open(os.path.join(docs, "start-here.md"), encoding="utf-8").read()
    return to_html(start, title_of(start, "Start here"), "docs/")


def notices(build):
    parts = [f"Project Pixel {version()} contains the following third-party software and font.\n"
             "Each is used under the licence below.\n"]
    for title, relative in NOTICES:
        for base in (build, ROOT):
            path = os.path.join(base, relative)
            if os.path.isfile(path):
                text = open(path, encoding="utf-8", errors="replace").read().strip()
                parts.append(f"{'=' * 78}\n{title}\n{'=' * 78}\n\n{text}\n")
                break
        else:
            sys.exit(f"missing licence file: {relative} (build the project first)")
    parts.append(f"{'=' * 78}\nSQLite (saved data on the platform)\n{'=' * 78}\n\n"
                 "SQLite is in the public domain (https://sqlite.org/copyright.html).\n")
    return "\n".join(parts)


def crlf(text):
    return text.replace("\r\n", "\n").replace("\n", "\r\n")


WEB_PLAYER_FILES = ("px-player.js", "px-player.wasm", "px-player.data")


def make(build, config, out, name, web_player=""):
    folder_name = name or f"ProjectPixel-{version()}-windows-x64"
    staging = tempfile.mkdtemp(prefix="px-package-")
    target = os.path.join(staging, folder_name)
    os.makedirs(target)
    for program, folder, needed in PROGRAMS:
        path = program_path(build, folder, program, config)
        if path is None:
            if needed:
                sys.exit(f"{program} was not built in {os.path.join(build, folder)}")
            print(f"note: {program} was not built; the download goes without it", file=sys.stderr)
            continue
        shutil.copy2(path, target)
    # The browser player from the WebAssembly build: px-platform serves it
    # from web-player/ next to itself (playing on the website).
    if web_player:
        missing = [f for f in WEB_PLAYER_FILES if not os.path.isfile(os.path.join(web_player, f))]
        if missing:
            print(f"note: no browser player in {web_player} (missing {', '.join(missing)}); "
                  "the website plays games only in the app", file=sys.stderr)
        else:
            os.makedirs(os.path.join(target, "web-player"))
            for f in WEB_PLAYER_FILES:
                shutil.copy2(os.path.join(web_player, f), os.path.join(target, "web-player", f))
    ignore = shutil.ignore_patterns("*.pxpkg", "__pycache__", ".*")
    shutil.copytree(os.path.join(ROOT, "examples"), os.path.join(target, "examples"), ignore=ignore)
    # The test games (docs/test-games.md): open them in Studio and press Play.
    shutil.copytree(os.path.join(ROOT, "testgames"), os.path.join(target, "test games"), ignore=ignore)
    shutil.copytree(os.path.join(ROOT, "library"), os.path.join(target, "library"), ignore=ignore)
    shutil.copytree(os.path.join(ROOT, "templates"), os.path.join(target, "templates"), ignore=ignore)
    start = write_docs(target)
    open(os.path.join(target, "Start Here.html"), "w", encoding="utf-8").write(start)
    for helper, file_name in (("host.cmd", "Play together - host.cmd"), ("join.cmd", "Play together - join.cmd"),
                              ("website.cmd", "Start website.cmd")):
        text = open(os.path.join(ROOT, "tools", "package", "windows", helper), encoding="utf-8").read()
        open(os.path.join(target, file_name), "w", encoding="utf-8", newline="").write(crlf(text))
    open(os.path.join(target, "THIRD-PARTY NOTICES.txt"), "w", encoding="utf-8", newline="").write(
        crlf(notices(build)))

    os.makedirs(out, exist_ok=True)
    zip_path = os.path.abspath(os.path.join(out, folder_name + ".zip"))
    if os.path.exists(zip_path):
        os.remove(zip_path)
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for dirpath, _, files in os.walk(target):
            for file_name in sorted(files):
                full = os.path.join(dirpath, file_name)
                z.write(full, os.path.relpath(full, staging))
    shutil.rmtree(staging)
    return zip_path


def check_website(top, exe, folder, prefix, env):
    """The website as "Start website" runs it: the examples are published
    (checked by px-headless, with their pictures), the first account is the
    administrator, and a bot plays an example through a game server the
    website starts (px-server)."""
    import json
    import time
    import urllib.request
    port = 18730
    url = f"http://127.0.0.1:{port}"
    log_path = os.path.join(folder, "website.log")
    command = prefix + [os.path.join(top, "px-platform" + exe), "--data", os.path.join(folder, "website"),
                        "--port", str(port), "--server-ports", "28960:10", "--first-account-admin",
                        "--examples", os.path.join(top, "examples")]
    print("$", " ".join(command), flush=True)
    with open(log_path, "w") as log:
        website = subprocess.Popen(command, cwd=folder, env=env, stdout=log, stderr=subprocess.STDOUT)

    def get(path, body=None, token=None):
        request = urllib.request.Request(url + path, data=json.dumps(body).encode() if body is not None else None,
                                         headers={"Content-Type": "application/json",
                                                  **({"Authorization": "Bearer " + token} if token else {})})
        with urllib.request.urlopen(request, timeout=30) as answer:
            return json.loads(answer.read() or b"{}")

    def fail(why):
        website.kill()
        website.wait()
        print(open(log_path, encoding="utf-8", errors="replace").read()[-4000:])
        sys.exit("the website: " + why)

    try:
        games = []
        for _ in range(240):
            time.sleep(0.5)
            if website.poll() is not None:
                fail("px-platform stopped")
            try:
                games = get("/api/v1/games")["games"]
            except OSError:
                continue
            # Each example's picture is added just after it is published: wait for both.
            if len(games) >= 2 and all(g.get("thumbnail") for g in games):
                break
        if len(games) < 2:
            fail("the example games were not published")
        if not all(g.get("thumbnail") for g in games):
            fail("an example has no picture")
        page = urllib.request.urlopen(url + "/play", timeout=30).read().decode()
        if "/play/play.js" not in page:
            fail("no website at /play")
        web_player = os.path.isdir(os.path.join(top, "web-player"))
        if get("/api/v1/platform").get("webPlayer") != web_player:
            fail("the browser player is not served" if web_player else "a browser player that is not there")
        owner = get("/api/v1/accounts", {"username": "Owner", "password": "owner-password-1"})
        if owner["user"]["role"] != "admin":
            fail("the first account is not the administrator")
        platformer = next(g for g in games if g["gameType"] == "platformer")
        games_dir = os.path.join(top, "examples")
        bot = prefix + [os.path.join(top, "px-headless" + exe), "--platform", url, "--user", "Tester", "--password",
                        "tester-password-1", "--register", "--play", str(platformer["id"]), "--input-script",
                        os.path.join(games_dir, "platformer", "tests", "full_run.input"), "--ticks", "1200"]
        print("$", " ".join(bot), flush=True)
        played = subprocess.run(bot, cwd=folder, env=env, capture_output=True, text=True, timeout=300)
        output = played.stdout + played.stderr
        print(output[-2000:])
        if played.returncode != 0 or "levelCompleted=true" not in output:
            fail("the bot did not finish the level through a game server")
        print(f"The website works: {len(games)} examples with pictures, the first account is the administrator, "
              "a bot finished the platformer on a game server")
    finally:
        if website.poll() is None:
            website.terminate()
            try:
                website.wait(timeout=20)
            except subprocess.TimeoutExpired:
                website.kill()


def check(zip_path, runner):
    """Unzips to a new folder and runs the programs from there, as a person
    would after downloading: nothing may come from the build or source tree."""
    folder = tempfile.mkdtemp(prefix="px-package-check-")
    with zipfile.ZipFile(zip_path) as z:
        z.extractall(folder)
    top = os.path.join(folder, os.listdir(folder)[0])
    exe = ".exe" if os.path.isfile(os.path.join(top, "px-player.exe")) else ""
    for program, _, _ in PROGRAMS:  # zipfile does not restore the executable bit
        path = os.path.join(top, program + exe)
        if os.path.isfile(path):
            os.chmod(path, 0o755)
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software", SDL_AUDIO_DRIVER="dummy",
               SDL_FRAMEBUFFER_ACCELERATION="0")
    prefix = runner.split() if runner else []

    def run(*args, expect=None):
        command = prefix + [os.path.join(top, args[0] + exe)] + list(args[1:])
        print("$", " ".join(command), flush=True)
        result = subprocess.run(command, cwd=folder, env=env, capture_output=True, text=True, timeout=600)
        output = result.stdout + result.stderr
        print(output[-3000:])
        if result.returncode != 0:
            sys.exit(f"{args[0]} failed ({result.returncode})")
        if expect and expect not in output:
            sys.exit(f"{args[0]}: expected '{expect}' in its output")

    games = os.path.join(top, "examples")
    run("px-headless", os.path.join(games, "platformer"), "--input-script",
        os.path.join(games, "platformer", "tests", "full_run.input"), "--expect-level-complete",
        "--expect-no-script-errors", "--expect-sound")
    # No game named: the player starts on the examples next to it.
    run("px-player", "--launcher", "--open", "local:0", "--frames", "240", expect="Launcher finished")
    run("px-player", "--frames", "120", "--screenshot", os.path.join(folder, "player.png"), expect="Finished 120 frames")
    # Studio from the download: the welcome screen, the tutorial, the Toolbox and the examples.
    run("px-studio", "--smoke-test", "--projects-folder", os.path.join(folder, "my games"),
        "--welcome-screenshot", os.path.join(folder, "welcome.png"), "--screenshot", os.path.join(folder, "tutorial.png"),
        expect="Smoke test passed")
    # Templates from the download: one built from the Toolbox, one copied from an example.
    for template in ("dungeon", "platformer-example"):
        run("px-studio", "--new-project", os.path.join(folder, "from templates", template), "--template", template,
            expect="from the template")
    if os.path.isfile(os.path.join(top, "px-platform" + exe)):
        check_website(top, exe, folder, prefix, env)
    for page in ("Start Here.html", "Start website.cmd", os.path.join("docs", "start-here.html"),
                 os.path.join("docs", "website.html"), os.path.join("docs", "studio.md")):
        if not os.path.isfile(os.path.join(top, page)):
            sys.exit(f"the download has no {page}")
    print(f"The download works from {top}")
    return folder


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build-dir", required=True)
    parser.add_argument("--config", default="", help="Release, RelWithDebInfo, ... (Visual Studio builds)")
    parser.add_argument("--out", default="dist")
    parser.add_argument("--name", default="", help="the folder (and zip) name")
    parser.add_argument("--web-player", default="", help="px-player.js/.wasm/.data from the WebAssembly build")
    parser.add_argument("--check", action="store_true", help="run the programs from an unzipped copy")
    parser.add_argument("--runner", default="", help="with --check: run the programs through this (e.g. wine)")
    args = parser.parse_args()
    zip_path = make(os.path.abspath(args.build_dir), args.config, args.out, args.name,
                    os.path.abspath(args.web_player) if args.web_player else "")
    print(zip_path)
    if args.check:
        check(zip_path, args.runner)


if __name__ == "__main__":
    main()

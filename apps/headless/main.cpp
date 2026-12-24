// px-headless: load a project and run its start scene without graphics.
// It is the seed of the dedicated server and is used for automated tests.
//
//   px-headless <project-dir> [--ticks N] [--input-script FILE]
//               [--expect-level-complete] [--expect-no-script-errors]
//               [--log-events] [--trace-every N] [--verbose]
//   px-headless <project-dir> --resave
//   px-headless <project-dir> --budgets
//   px-headless <project-dir> --connect ADDRESS [--name NAME] [--input-script FILE] [--ticks N]
//   px-headless <project-dir> --net-test [--clients N] [--latency MS] [--jitter MS] [--loss PCT]
//               [--udp] [--port N] [--input-script FILE] [--ticks N] [--expect-...]
//   px-headless --print-api-reference
//   px-headless --compile-graph FILE.graph.json
//   px-headless --print-component-reference
//
// Exit codes: 0 success, 1 load/runtime error, 2 bad arguments,
//             3 an --expect-* condition was not met.

#include "NetTools.hpp"

#include "px/assets/Image.hpp"
#include "px/assets/NormalMaps.hpp"
#include "px/audio/GameAudio.hpp"
#include "px/audio/Mixer.hpp"
#include "px/core/Crash.hpp"
#include "px/core/FileSystem.hpp"
#include "px/core/Log.hpp"
#include "px/core/Sandbox.hpp"
#include "px/core/Utf8.hpp"
#include "px/core/Version.hpp"
#include "px/fontbake/FontBaker.hpp"
#include "px/project/Animation.hpp"
#include "px/project/Budgets.hpp"
#include "px/project/Font.hpp"
#include "px/project/Package.hpp"
#include "px/project/Prefab.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/project/Tileset.hpp"
#include "px/runtime/GameLoader.hpp"
#include "px/runtime/InputScript.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scripting/ApiReference.hpp"
#include "px/scripting/Graph.hpp"
#include "px/text/Shaper.hpp"
#if defined(PX_HAVE_PLATFORM)
#include "px/online/PackageCheck.hpp"
#include "px/online/PlatformClient.hpp"
#include "px/online/PostPicture.hpp"
#include "px/online/Thumbnail.hpp"
#endif

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using namespace px;

namespace {

struct Options {
    std::string projectDir;
    std::optional<int> ticks;
    std::string inputScriptPath;
    bool expectLevelComplete = false;
    bool expectNoScriptErrors = false;
    bool logEvents = false;
    bool verbose = false;
    bool printApiReference = false;
    std::string compileGraph; // print the Luau a visual script compiles to
    bool printComponentReference = false;
    bool resave = false;
    bool budgets = false; // --budgets: check the budgets for cheap phones
    std::string packTo;       // --pack FILE: write the project as a game package
    std::string checkPackage; // --check-package FILE: validate an uploaded package (platform)
    std::string checkOutput;  // --output FILE: the checked package, images re-encoded
    std::string playerOutput; // --player-output FILE: the players' download (no server scripts)
    std::string checkThumbnail; // --check-thumbnail FILE: make a 320x180 PNG of a picture (platform)
    std::string checkPicture;   // --check-picture FILE: a picture for a community post (platform)
    std::vector<std::string> comparePictures; // --compare-pictures A B: the renderers' picture checks
    int maxDifference = 0;                    // --max-difference N: allowed per colour (0: exactly the same)
    std::int64_t maxDiffering = -1;           // --max-differing N: pixels allowed to differ at all (-1: any)
    bool sandbox = false;       // --sandbox: checks run locked down once the files are open
    std::string thumbnail;      // --thumbnail FILE: with --publish, the game's picture
    int traceEvery = 0; // print the player state every N ticks (0 = off)
    // Multiplayer tools (NetTools.hpp).
    std::string connectAddress;
    std::string serverKey; // --server-key: the identity the server must prove
    std::string playerName;
    bool netTest = false;
    int clients = 2;
    double latencyMs = 0.0;
    double jitterMs = 0.0;
    double lossPercent = 0.0;
    bool udp = false;
    int port = 0;
    bool expectJoined = false;
    int expectPlayers = 0;
    int vanishAt = -1;
    double vanishSeconds = 0.0;
    bool expectResumed = false;
    // Platform tools (docs/platform.md#command-line-tools).
    std::string platformUrl;
    std::string user;
    std::string password;
    bool registerAccount = false;
    bool publish = false;       // --publish: publish the project
    long long game = 0;         // --game ID: an existing game (publish) / --play ID: the game to join
    std::string title;
    std::string notes;
    bool play = false;
    // Sound (docs/audio.md#checking-sound-without-a-speaker).
    std::string audioOut;  // --audio-out FILE.wav: what a player would hear
    bool expectSound = false; // --expect-sound: fail if the run made no sound
    // Fonts (docs/text.md#fonts).
    std::string bakeFont;  // --bake-font FONT.ttf: write a bitmap font (--output NAME: NAME.png, NAME.font.json)
    int fontSize = 16;     // --size N
    int lineHeight = 0;    // --line-height N (0: as the font says)
    int fontDetail = 1;    // --detail N: picture pixels per game pixel (docs/high-resolution.md#detail)
    std::string fontSource; // --source TEXT: what the font was made from (credit, licence)
    bool smooth = false;   // --smooth: anti-aliased instead of pixel
    std::string textureId; // --texture-id GUID: the texture asset the font refers to (default: a new id)
    std::string importFont; // --import-font FONT.ttf --output NAME.pxfont: an outline font (docs/text.md#outline-fonts)
    bool pixel = false;     // --pixel: an outline font drawn as pixel art
    int threshold = 128;    // --threshold N: pixel art's coverage at which a pixel is on
    std::string characters; // --characters 20-7E,A0-FF,...: the characters to keep (hex ranges)
    bool noShaping = false; // --no-shaping: leave out the font's rules (joined letters, ligatures, marks)
    bool noKerning = false; // --no-kerning
    std::string shapeText;  // --shape TEXT: print how the imported font shapes TEXT (to compare with other shapers)
    std::string direction = "auto"; // --direction auto|ltr|rtl (with --shape)
    // Normal maps (docs/lighting.md#normal-maps).
    std::string makeNormalMap;           // --make-normal-map PICTURE.png --output MAP.png
    assets::NormalMapSettings normalMap; // --strength X --bevel X --bumps X --invert --smoothing N --tiles WxH
};

void printUsage() {
    std::fprintf(
        stderr,
        "%s headless runner %s\n"
        "usage: px-headless <project-dir> [--ticks N] [--input-script FILE]\n"
        "                   [--expect-level-complete] [--expect-no-script-errors]\n"
        "                   [--log-events] [--trace-every N] [--verbose]\n"
        "                   [--audio-out FILE.wav] [--expect-sound]   (what a player would hear)\n"
        "       px-headless <project-dir> --resave   (rewrite project.json, scenes, prefabs,\n"
        "                                             animations, tilesets and visual scripts\n"
        "                                             as Studio saves them)\n"
        "       px-headless <project-dir> --budgets  (the download and picture memory against the\n"
        "                                             budgets for cheap phones; docs/performance.md)\n"
        "       px-headless <project-dir> --connect ADDRESS[:PORT] [--name NAME] [--server-key KEY]\n"
        "                   [--input-script FILE] [--ticks N] [--expect-joined] [--expect-players N]\n"
        "                   [--vanish-at TICK --vanish-for SECONDS [--expect-resumed]]\n"
        "                                            (join a px-server as a scripted bot)\n"
        "       px-headless <project-dir> --net-test [--clients N] [--latency MS] [--jitter MS]\n"
        "                   [--loss PCT] [--udp] [--port N] [--input-script FILE] [--ticks N]\n"
        "                   [--expect-joined] [--expect-level-complete] [--expect-no-script-errors]\n"
        "                                            (server and clients in one process; client 1\n"
        "                                             plays the input script)\n"
        "       px-headless <project-dir> --pack FILE.pxpkg   (write the game as a package)\n"
        "       px-headless --check-package FILE.pxpkg [--output FILE] [--player-output FILE] [--ticks N]\n"
        "       px-headless --check-thumbnail PICTURE --output FILE.png   (the platform's thumbnail check)\n"
        "       px-headless --check-picture PICTURE --output FILE   (the platform's check of a picture in a post)\n"
        "                                            (the platform's upload check; prints a report)\n"
        "       px-headless --compare-pictures A.png B.png [--max-difference N] [--max-differing PIXELS]\n"
        "                   [--output WHERE.png]     (the same picture? docs/gpu-renderer.md#picture-checks)\n"
        "       px-headless <project-dir or FILE.pxpkg> ...   (packages run like project folders)\n"
        "       px-headless <project-dir> --platform URL --user NAME --password TEXT [--register]\n"
        "                   --publish [--game ID | --title TEXT] [--notes TEXT] [--thumbnail PICTURE]\n"
        "                   (default picture: thumbnail.png in the project folder)\n"
        "                                            (publish the game on a platform)\n"
        "       px-headless --platform URL --user NAME --password TEXT [--register] --play ID\n"
        "                   [--input-script FILE] [--ticks N] [--expect-...]\n"
        "                                            (join a published game as a scripted bot)\n"
        "       px-headless --print-api-reference\n"
        "       px-headless --compile-graph FILE.graph.json   (print the Luau a visual script runs as)\n"
        "       px-headless --print-component-reference\n"
        "       px-headless --bake-font FONT.ttf --output NAME [--size N] [--smooth] [--line-height N]\n"
        "                   [--detail N] [--texture-id GUID] [--source TEXT]\n"
        "                                            (a bitmap font: NAME.png and NAME.font.json)\n"
        "       px-headless --import-font FONT.ttf --output NAME.pxfont [--size N] [--pixel] [--threshold N]\n"
        "                   [--characters 20-7E,A0-FF,...|all] [--source TEXT] [--no-shaping] [--no-kerning]\n"
        "                   [--shape TEXT [--direction auto|ltr|rtl]]\n"
        "                                            (an outline font, drawn at any size)\n"
        "       px-headless --make-normal-map PICTURE.png --output MAP.png [--strength X] [--bevel X]\n"
        "                   [--bumps X] [--invert] [--smoothing N] [--tiles WxH]\n"
        "                                            (a normal map guessed from a picture)\n",
        version::productName, version::string);
}

bool parseInt(const char* v, int& out) {
    if (v == nullptr) return false;
    const std::string_view s(v);
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc() && ptr == s.data() + s.size() && out >= 0;
}

bool parseDouble(const char* v, double& out) {
    if (v == nullptr) return false;
    try {
        std::size_t used = 0;
        out = std::stod(v, &used);
        return used == std::string_view(v).size() && out >= 0.0;
    } catch (...) {
        return false;
    }
}

std::optional<Options> parseArgs(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const auto needValue = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        const auto take = [&](std::string& out) {
            const char* v = needValue();
            if (v == nullptr) return false;
            out = v;
            return true;
        };
        if (arg == "--ticks") {
            int n = 0;
            if (!parseInt(needValue(), n)) return std::nullopt;
            o.ticks = n;
        } else if (arg == "--input-script") {
            const char* v = needValue();
            if (v == nullptr) return std::nullopt;
            o.inputScriptPath = v;
        } else if (arg == "--trace-every") {
            if (!parseInt(needValue(), o.traceEvery)) return std::nullopt;
        } else if (arg == "--expect-level-complete") {
            o.expectLevelComplete = true;
        } else if (arg == "--expect-no-script-errors") {
            o.expectNoScriptErrors = true;
        } else if (arg == "--log-events") {
            o.logEvents = true;
        } else if (arg == "--resave") {
            o.resave = true;
        } else if (arg == "--budgets") {
            o.budgets = true;
        } else if (arg == "--connect") {
            const char* v = needValue();
            if (v == nullptr) return std::nullopt;
            o.connectAddress = v;
        } else if (arg == "--server-key") {
            const char* v = needValue();
            if (v == nullptr) return std::nullopt;
            o.serverKey = v;
        } else if (arg == "--name") {
            const char* v = needValue();
            if (v == nullptr) return std::nullopt;
            o.playerName = v;
        } else if (arg == "--net-test") {
            o.netTest = true;
        } else if (arg == "--clients") {
            if (!parseInt(needValue(), o.clients) || o.clients < 1 || o.clients > 64) return std::nullopt;
        } else if (arg == "--latency") {
            if (!parseDouble(needValue(), o.latencyMs)) return std::nullopt;
        } else if (arg == "--jitter") {
            if (!parseDouble(needValue(), o.jitterMs)) return std::nullopt;
        } else if (arg == "--loss") {
            if (!parseDouble(needValue(), o.lossPercent) || o.lossPercent > 100.0) return std::nullopt;
        } else if (arg == "--udp") {
            o.udp = true;
        } else if (arg == "--port") {
            if (!parseInt(needValue(), o.port) || o.port < 1 || o.port > 65535) return std::nullopt;
        } else if (arg == "--expect-joined") {
            o.expectJoined = true;
        } else if (arg == "--expect-players") {
            if (!parseInt(needValue(), o.expectPlayers) || o.expectPlayers < 1) return std::nullopt;
        } else if (arg == "--vanish-at") {
            if (!parseInt(needValue(), o.vanishAt) || o.vanishAt < 0) return std::nullopt;
        } else if (arg == "--vanish-for") {
            if (!parseDouble(needValue(), o.vanishSeconds) || o.vanishSeconds < 0.0 || o.vanishSeconds > 600.0) {
                return std::nullopt;
            }
        } else if (arg == "--expect-resumed") {
            o.expectResumed = true;
        } else if (arg == "--verbose") {
            o.verbose = true;
        } else if (arg == "--print-api-reference") {
            o.printApiReference = true;
        } else if (arg == "--print-component-reference") {
            o.printComponentReference = true;
        } else if (arg == "--compile-graph") {
            if (!take(o.compileGraph)) return std::nullopt;
        } else if (arg == "--platform") {
            if (!take(o.platformUrl)) return std::nullopt;
        } else if (arg == "--user") {
            if (!take(o.user)) return std::nullopt;
        } else if (arg == "--password") {
            if (!take(o.password)) return std::nullopt;
        } else if (arg == "--register") {
            o.registerAccount = true;
        } else if (arg == "--publish") {
            o.publish = true;
        } else if (arg == "--title") {
            if (!take(o.title)) return std::nullopt;
        } else if (arg == "--notes") {
            if (!take(o.notes)) return std::nullopt;
        } else if (arg == "--game" || arg == "--play") {
            o.play = o.play || arg == "--play";
            try {
                std::string id;
                if (!take(id)) return std::nullopt;
                o.game = std::stoll(id);
            } catch (...) {
                return std::nullopt;
            }
        } else if (arg == "--pack") {
            if (!take(o.packTo)) return std::nullopt;
        } else if (arg == "--check-package") {
            if (!take(o.checkPackage)) return std::nullopt;
        } else if (arg == "--output") {
            if (!take(o.checkOutput)) return std::nullopt;
        } else if (arg == "--player-output") {
            if (!take(o.playerOutput)) return std::nullopt;
        } else if (arg == "--check-thumbnail") {
            if (!take(o.checkThumbnail)) return std::nullopt;
        } else if (arg == "--check-picture") {
            if (!take(o.checkPicture)) return std::nullopt;
        } else if (arg == "--compare-pictures") {
            std::string a;
            std::string b;
            if (!take(a) || !take(b)) return std::nullopt;
            o.comparePictures = {a, b};
        } else if (arg == "--max-difference") {
            if (!parseInt(needValue(), o.maxDifference) || o.maxDifference > 255) return std::nullopt;
        } else if (arg == "--max-differing") {
            int pixels = 0;
            if (!parseInt(needValue(), pixels)) return std::nullopt;
            o.maxDiffering = pixels;
        } else if (arg == "--audio-out") {
            if (!take(o.audioOut)) return std::nullopt;
        } else if (arg == "--expect-sound") {
            o.expectSound = true;
        } else if (arg == "--bake-font") {
            if (!take(o.bakeFont)) return std::nullopt;
        } else if (arg == "--import-font") {
            if (!take(o.importFont)) return std::nullopt;
        } else if (arg == "--pixel") {
            o.pixel = true;
        } else if (arg == "--threshold") {
            if (!parseInt(needValue(), o.threshold)) return std::nullopt;
        } else if (arg == "--characters") {
            if (!take(o.characters)) return std::nullopt;
        } else if (arg == "--no-shaping") {
            o.noShaping = true;
        } else if (arg == "--no-kerning") {
            o.noKerning = true;
        } else if (arg == "--shape") {
            if (!take(o.shapeText)) return std::nullopt;
        } else if (arg == "--direction") {
            if (!take(o.direction) || (o.direction != "auto" && o.direction != "ltr" && o.direction != "rtl")) {
                return std::nullopt;
            }
        } else if (arg == "--make-normal-map") {
            if (!take(o.makeNormalMap)) return std::nullopt;
        } else if (arg == "--strength" || arg == "--bevel" || arg == "--bumps") {
            std::string value;
            if (!take(value)) return std::nullopt;
            char* end = nullptr;
            const float v = std::strtof(value.c_str(), &end);
            if (value.empty() || end != value.c_str() + value.size() || !std::isfinite(v)) return std::nullopt;
            if (arg == "--strength") o.normalMap.strength = v;
            if (arg == "--bevel") o.normalMap.bevel = v;
            if (arg == "--bumps") o.normalMap.bumps = v;
        } else if (arg == "--invert") {
            o.normalMap.invert = true;
        } else if (arg == "--smoothing") {
            if (!parseInt(needValue(), o.normalMap.smoothing) || o.normalMap.smoothing > 4) return std::nullopt;
        } else if (arg == "--tiles") {
            std::string value;
            if (!take(value)) return std::nullopt;
            const auto x = value.find('x');
            if (x == std::string::npos || !parseInt(value.substr(0, x).c_str(), o.normalMap.tileWidth) ||
                !parseInt(value.substr(x + 1).c_str(), o.normalMap.tileHeight) || o.normalMap.tileWidth < 1 ||
                o.normalMap.tileHeight < 1) {
                return std::nullopt;
            }
        } else if (arg == "--size") {
            if (!parseInt(needValue(), o.fontSize)) return std::nullopt;
        } else if (arg == "--line-height") {
            if (!parseInt(needValue(), o.lineHeight)) return std::nullopt;
        } else if (arg == "--detail") {
            if (!parseInt(needValue(), o.fontDetail)) return std::nullopt;
        } else if (arg == "--source") {
            if (!take(o.fontSource)) return std::nullopt;
        } else if (arg == "--smooth") {
            o.smooth = true;
        } else if (arg == "--texture-id") {
            if (!take(o.textureId)) return std::nullopt;
        } else if (arg == "--sandbox") {
            o.sandbox = true;
        } else if (arg == "--thumbnail") {
            if (!take(o.thumbnail)) return std::nullopt;
        } else if (arg == "--help" || arg == "-h") {
            return std::nullopt;
        } else if (!arg.starts_with("--") && o.projectDir.empty()) {
            o.projectDir = arg;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return std::nullopt;
        }
    }
    if (o.projectDir.empty() && !o.printApiReference && !o.printComponentReference && o.compileGraph.empty() &&
        o.checkPackage.empty() && o.checkThumbnail.empty() && o.checkPicture.empty() && o.bakeFont.empty() &&
        o.importFont.empty() && o.makeNormalMap.empty() && o.comparePictures.empty() &&
        !(o.play && !o.platformUrl.empty())) {
        return std::nullopt;
    }
    return o;
}

// Checks look at untrusted uploads: with --sandbox the input is read and the
// output opened first, then the process is locked down (no files, no
// network, no other processes; docs/security.md).
bool enterCheckSandbox(const Options& o) {
    if (!o.sandbox) return true;
    sandbox::Rules rules;
    rules.readable = sandbox::systemReadablePaths();
    auto entered = sandbox::enter(rules);
    if (!entered) {
        std::fprintf(stderr, "sandbox: %s\n", entered.error().message.c_str());
        return false;
    }
    return true;
}

bool writeAll(std::FILE* out, std::span<const std::uint8_t> bytes) {
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size();
    return std::fclose(out) == 0 && ok;
}

// Whether two pictures are the same (the GPU renderer's picture checks,
// docs/gpu-renderer.md#picture-checks); with --output, where they differ.
int comparePicturesCommand(const Options& o) {
    assets::Image pictures[2];
    for (int i = 0; i < 2; ++i) {
        const std::string& file = o.comparePictures[static_cast<std::size_t>(i)];
        auto bytes = readLocalFile(file);
        if (!bytes) {
            std::fprintf(stderr, "%s\n", bytes.error().message.c_str());
            return 1;
        }
        auto image = assets::decodeImage(bytes.value(), file);
        if (!image) {
            std::fprintf(stderr, "%s\n", image.error().message.c_str());
            return 1;
        }
        pictures[i] = std::move(image.value());
    }
    assets::Image where;
    const assets::PictureDifference d =
        assets::comparePictures(pictures[0], pictures[1], o.checkOutput.empty() ? nullptr : &where);
    if (!d.sameSize) {
        std::printf("The pictures differ in size: %dx%d and %dx%d\n", pictures[0].width, pictures[0].height,
                    pictures[1].width, pictures[1].height);
        return 1;
    }
    if (d.same()) {
        std::printf("The pictures are the same (%dx%d, every pixel)\n", pictures[0].width, pictures[0].height);
    } else {
        std::printf("The pictures differ: %lld of %lld pixels, by up to %d of 255 in a colour\n",
                    static_cast<long long>(d.differing), static_cast<long long>(d.pixels), d.largest);
        // Where, in words, for checks whose pictures cannot be looked at (a
        // phone in CI): the 16-pixel squares with the most differing pixels.
        struct Square {
            int x = 0;
            int y = 0;
            int count = 0;
            int largest = 0;
        };
        const int across = (pictures[0].width + 15) / 16;
        std::vector<Square> squares(static_cast<std::size_t>(across * ((pictures[0].height + 15) / 16)));
        for (int y = 0; y < pictures[0].height; ++y) {
            for (int x = 0; x < pictures[0].width; ++x) {
                const std::size_t at = (static_cast<std::size_t>(y) * pictures[0].width + x) * 4;
                int most = 0;
                for (std::size_t c = 0; c < 4; ++c) {
                    most = std::max(most, std::abs(int{pictures[0].pixels[at + c]} - int{pictures[1].pixels[at + c]}));
                }
                if (most == 0) continue;
                Square& s = squares[static_cast<std::size_t>((y / 16) * across + x / 16)];
                s = {x / 16 * 16, y / 16 * 16, s.count + 1, std::max(s.largest, most)};
            }
        }
        std::erase_if(squares, [](const Square& s) { return s.count == 0; });
        std::sort(squares.begin(), squares.end(), [](const Square& a, const Square& b) { return a.count > b.count; });
        std::string list;
        for (std::size_t i = 0; i < squares.size() && i < 12; ++i) {
            list += std::format("{}({},{}) {} by up to {}", i == 0 ? "" : "; ", squares[i].x, squares[i].y,
                                squares[i].count, squares[i].largest);
        }
        std::printf("Where (16-pixel squares by their top left: pixels, largest difference): %s%s\n", list.c_str(),
                    squares.size() > 12 ? "; ..." : "");
        if (!o.checkOutput.empty()) {
            auto png = assets::encodePng(where);
            std::FILE* out = png ? std::fopen(o.checkOutput.c_str(), "wb") : nullptr;
            if (out == nullptr || !writeAll(out, png.value())) {
                std::fprintf(stderr, "cannot write %s\n", o.checkOutput.c_str());
            } else {
                std::printf("Where they differ (red): %s\n", o.checkOutput.c_str());
            }
        }
    }
    if (d.largest > o.maxDifference) return 1;
    return o.maxDiffering < 0 || d.differing <= o.maxDiffering ? 0 : 1;
}

// The platform's check of a picture in a community post (PostPicture.hpp): the
// picture, turned upright and at most 1600 pixels on its longer side, goes to
// --output as PNG or JPEG; stdout says "Picture: WxH png|jpeg".
int checkPictureCommand(const Options& o) {
#if defined(PX_HAVE_PLATFORM)
    auto bytes = readLocalFile(o.checkPicture);
    if (!bytes) {
        std::fprintf(stderr, "%s\n", bytes.error().message.c_str());
        return 1;
    }
    if (o.checkOutput.empty()) {
        std::fprintf(stderr, "--check-picture needs --output FILE\n");
        return 2;
    }
    std::FILE* out = std::fopen(o.checkOutput.c_str(), "wb");
    if (out == nullptr) {
        std::fprintf(stderr, "cannot write %s\n", o.checkOutput.c_str());
        return 1;
    }
    if (!enterCheckSandbox(o)) return 1;
    auto picture = online::makePostPicture(bytes.value());
    if (!picture) {
        std::fprintf(stderr, "%s\n", picture.error().message.c_str());
        std::fclose(out);
        return 1;
    }
    if (!writeAll(out, picture->bytes)) {
        std::fprintf(stderr, "cannot write %s\n", o.checkOutput.c_str());
        return 1;
    }
    std::printf("Picture: %dx%d %s\n", picture->width, picture->height, picture->format.c_str());
    return 0;
#else
    (void)o;
    std::fprintf(stderr, "this build has no platform support\n");
    return 1;
#endif
}

// The platform's thumbnail check: the picture becomes a 320x180 PNG in --output.
int checkThumbnailCommand(const Options& o) {
#if defined(PX_HAVE_PLATFORM)
    auto bytes = readLocalFile(o.checkThumbnail);
    if (!bytes) {
        std::fprintf(stderr, "%s\n", bytes.error().message.c_str());
        return 1;
    }
    if (o.checkOutput.empty()) {
        std::fprintf(stderr, "--check-thumbnail needs --output FILE\n");
        return 2;
    }
    std::FILE* out = std::fopen(o.checkOutput.c_str(), "wb");
    if (out == nullptr) {
        std::fprintf(stderr, "cannot write %s\n", o.checkOutput.c_str());
        return 1;
    }
    if (!enterCheckSandbox(o)) return 1;
    auto png = online::makeThumbnail(bytes.value());
    if (!png) {
        std::fprintf(stderr, "%s\n", png.error().message.c_str());
        std::fclose(out);
        return 1;
    }
    if (!writeAll(out, png.value())) {
        std::fprintf(stderr, "cannot write %s\n", o.checkOutput.c_str());
        return 1;
    }
    return 0;
#else
    (void)o;
    std::fprintf(stderr, "this build has no platform support\n");
    return 1;
#endif
}

// The platform's upload check (docs/platform.md#publishing): run in its own
// process with resource limits. Prints a JSON report on success; the error
// on stderr and exit code 1 if the game cannot be accepted.
int checkPackageCommand(const Options& o) {
#if defined(PX_HAVE_PLATFORM)
    log::setMinLevel(log::Level::Error); // stdout is the report; keep game logs out of it
    auto bytes = readLocalFile(o.checkPackage);
    if (!bytes) {
        std::fprintf(stderr, "%s\n", bytes.error().message.c_str());
        return 1;
    }
    std::FILE* out = nullptr;
    if (!o.checkOutput.empty()) {
        out = std::fopen(o.checkOutput.c_str(), "wb");
        if (out == nullptr) {
            std::fprintf(stderr, "cannot write %s\n", o.checkOutput.c_str());
            return 1;
        }
    }
    // Opened before the sandbox closes the file system, like --output.
    std::FILE* playerOut = nullptr;
    if (!o.playerOutput.empty()) {
        playerOut = std::fopen(o.playerOutput.c_str(), "wb");
        if (playerOut == nullptr) {
            std::fprintf(stderr, "cannot write %s\n", o.playerOutput.c_str());
            if (out != nullptr) std::fclose(out);
            return 1;
        }
    }
    if (!enterCheckSandbox(o)) return 1;
    auto package = project::decodePackage(bytes.value());
    if (!package) {
        std::fprintf(stderr, "%s\n", package.error().message.c_str());
        if (out != nullptr) std::fclose(out);
        return 1;
    }
    online::PackageCheckOptions check;
    if (o.ticks) check.ticks = *o.ticks;
    auto report = online::checkPackage(package.value(), check);
    if (!report) {
        std::fprintf(stderr, "%s\n", report.error().message.c_str());
        if (out != nullptr) std::fclose(out);
        return 1;
    }
    if (out != nullptr && !writeAll(out, project::encodePackage(package.value()))) {
        std::fprintf(stderr, "cannot write %s\n", o.checkOutput.c_str());
        return 1;
    }
    if (playerOut != nullptr) {
        auto player = online::makePlayerPackage(package.value());
        if (!player) {
            std::fprintf(stderr, "%s\n", player.error().message.c_str());
            std::fclose(playerOut);
            return 1;
        }
        if (!writeAll(playerOut, project::encodePackage(player.value()))) {
            std::fprintf(stderr, "cannot write %s\n", o.playerOutput.c_str());
            return 1;
        }
    }
    const std::string json = online::reportToJson(report.value());
    std::printf("%s\n", json.c_str());
    return 0;
#else
    (void)o;
    std::fprintf(stderr, "this build has no platform support\n");
    return 1;
#endif
}

#if defined(PX_HAVE_PLATFORM)
// Logs in (or creates the account) for the platform tools.
Result<online::PlatformClient> platformLogin(const Options& o) {
    online::PlatformClient client(o.platformUrl);
    if (o.user.empty() || o.password.empty()) {
        return makeError(ErrorCode::InvalidArgument, "--platform needs --user NAME --password TEXT");
    }
    auto auth = o.registerAccount ? client.registerAccount(o.user, o.password) : client.login(o.user, o.password);
    if (!auth) return auth.error();
    return client;
}

// --publish: packages the project, creates the game if needed, uploads a version.
int publishCommand(const Options& o) {
    auto client = platformLogin(o);
    if (!client) {
        log::error("{}", client.error().message);
        return 1;
    }
    auto package = project::collectPackage(std::filesystem::path(o.projectDir));
    if (!package) {
        log::error("{}", package.error().message);
        return 1;
    }
    long long gameId = o.game;
    if (gameId == 0) {
        auto manifest = project::loadProjectManifest(*package->toFileSystem());
        const std::string title = o.title.empty() ? (manifest ? manifest->name : std::string("My Game")) : o.title;
        auto game = client->createGame(title, manifest ? manifest->description : std::string(), online::Visibility::Public);
        if (!game) {
            log::error("{}", game.error().message);
            return 1;
        }
        gameId = game->id;
        log::info("Created game {} '{}'", gameId, game->title);
    }
    auto version = client->publish(gameId, project::encodePackage(package.value()), o.notes);
    if (!version) {
        log::error("{}", version.error().message);
        return 1;
    }
    std::printf("published game=%lld version=%d bytes=%llu package=%s\n", gameId, version->number,
                static_cast<unsigned long long>(version->bytes), version->packageHash.c_str());
    // The picture: --thumbnail, else thumbnail.png in the project folder.
    std::filesystem::path thumbnail = o.thumbnail;
    std::error_code noFile;
    if (thumbnail.empty() && std::filesystem::is_regular_file(std::filesystem::path(o.projectDir) / "thumbnail.png", noFile)) {
        thumbnail = std::filesystem::path(o.projectDir) / "thumbnail.png";
    }
    if (!thumbnail.empty()) {
        auto picture = readLocalFile(thumbnail);
        if (!picture) {
            log::error("{}", picture.error().message);
            return 1;
        }
        if (auto sent = client->uploadThumbnail(gameId, picture.value()); !sent) {
            log::error("The thumbnail was not accepted: {}", sent.error().message);
            return 1;
        }
        std::printf("thumbnail uploaded\n");
    }
    return 0;
}

// --play: joins a published game through the platform as a scripted bot.
int playCommand(const Options& o, headless::NetToolOptions net) {
    auto client = platformLogin(o);
    if (!client) {
        log::error("{}", client.error().message);
        return 1;
    }
    auto ticket = client->join(o.game);
    if (!ticket) {
        log::error("{}", ticket.error().message);
        return 1;
    }
    online::PackageCache cache(online::userPlatformDir() / "packages");
    auto bytes = cache.get(client.value(), ticket->packageHash);
    if (!bytes) {
        log::error("{}", bytes.error().message);
        return 1;
    }
    auto package = project::decodePackage(bytes.value());
    if (!package) {
        log::error("{}", package.error().message);
        return 1;
    }
    auto game = runtime::loadGame(*package->toFileSystem());
    if (!game) {
        log::error("{}", game.error().message);
        return 1;
    }
    if (!o.inputScriptPath.empty()) {
        const std::filesystem::path scriptPath(o.inputScriptPath);
        DirectoryFileSystem scriptDir(scriptPath.parent_path().empty() ? "." : scriptPath.parent_path());
        auto text = scriptDir.readText(scriptPath.filename().generic_string());
        if (!text) {
            log::error("{}", text.error().message);
            return 1;
        }
        auto parsed = runtime::InputScript::parse(text.value(), runtime::ActionSet(game->manifest.input));
        if (!parsed) {
            log::error("{}: {}", o.inputScriptPath, parsed.error().message);
            return 1;
        }
        net.script = std::move(parsed.value());
    }
    net.connectAddress = std::format("{}:{}", ticket->host, ticket->port);
    net.token = ticket->token;
    net.serverKey = ticket->serverKey;
    log::info("Joining game {} version {} at {}", o.game, ticket->version, net.connectAddress);
    return headless::runBot(game.value(), net);
}
#endif

const char* eventName(runtime::GameEvent::Type type) {
    switch (type) {
        case runtime::GameEvent::Type::ScoreChanged: return "score";
        case runtime::GameEvent::Type::ObjectiveChanged: return "objective";
        case runtime::GameEvent::Type::LevelCompleted: return "level complete";
        case runtime::GameEvent::Type::PlayerRespawned: return "player respawned";
        case runtime::GameEvent::Type::ScriptError: return "script error";
        case runtime::GameEvent::Type::ScriptEvent: return "script event";
    }
    return "?";
}

// Prints the game's budgets for cheap phones (docs/performance.md#budgets);
// exit code 3 when one is over.
int checkBudgets(const IFileSystem& files) {
    auto package = project::collectPackage(files);
    if (!package) {
        log::error("{}", package.error().message);
        return 1;
    }
    auto report = project::checkBudgets(package.value());
    if (!report) {
        log::error("{}", report.error().message);
        return 1;
    }
    std::printf("Budgets for cheap phones:\n");
    for (const auto& line : report->lines) {
        const bool bytes = line.unit == "bytes";
        std::printf("  %s %s: %s of %s\n", line.ok() ? "ok  " : "OVER", line.name.c_str(),
                    bytes ? project::formatBytes(line.value).c_str() : std::format("{} {}", line.value, line.unit).c_str(),
                    bytes ? project::formatBytes(line.budget).c_str() : std::format("{} {}", line.budget, line.unit).c_str());
    }
    if (!report->largestTexture.empty()) std::printf("  The largest picture: %s\n", report->largestTexture.c_str());
    if (!report->largest.empty()) {
        std::printf("  The largest files players download:\n");
        for (const auto& [path, size] : report->largest) {
            std::printf("    %s  %s\n", project::formatBytes(size).c_str(), path.c_str());
        }
    }
    std::printf("%s\n", report->ok() ? "Within the budgets." : "Over a budget: see docs/performance.md#budgets.");
    return report->ok() ? 0 : 3;
}

// Rewrites the manifest and every scene in the current format (migrations
// applied, every field written), exactly as Studio would save them.
int resaveProject(DirectoryFileSystem& files) {
    auto manifest = project::loadProjectManifest(files);
    if (!manifest) {
        log::error("{}", manifest.error().message);
        return 1;
    }
    for (const auto& entry : manifest->assets.entries()) {
        if (entry.type == assets::AssetType::Animation || entry.type == assets::AssetType::Tileset ||
            entry.type == assets::AssetType::Graph) {
            std::string saved;
            if (entry.type == assets::AssetType::Graph) {
                auto text = files.readText(entry.path);
                auto graph = text ? scripting::parseGraph(text.value(), files.describe(entry.path))
                                  : Result<scripting::Graph>(text.error());
                if (!graph) {
                    log::error("{}", graph.error().message);
                    return 1;
                }
                saved = scripting::serializeGraph(graph.value());
            } else if (entry.type == assets::AssetType::Animation) {
                auto clip = project::loadAnimation(files, manifest.value(), entry.id);
                if (!clip) {
                    log::error("{}", clip.error().message);
                    return 1;
                }
                saved = project::serializeAnimation(clip.value());
            } else {
                auto tileset = project::loadTileset(files, manifest.value(), entry.id);
                if (!tileset) {
                    log::error("{}", tileset.error().message);
                    return 1;
                }
                saved = project::serializeTileset(tileset.value());
            }
            if (auto current = files.readText(entry.path); current && current.value() != saved) {
                if (auto written = files.writeText(entry.path, saved); !written) {
                    log::error("{}", written.error().message);
                    return 1;
                }
                log::info("Rewrote {}", entry.path);
            }
            continue;
        }
        if (entry.type != assets::AssetType::Scene && entry.type != assets::AssetType::Prefab) continue;
        auto text = files.readText(entry.path);
        if (!text) {
            log::error("{}", text.error().message);
            return 1;
        }
        std::vector<std::string> warnings;
        const bool isPrefab = entry.type == assets::AssetType::Prefab;
        auto scene = isPrefab
                         ? project::parsePrefab(text.value(), files.describe(entry.path), &manifest->assets, &warnings)
                         : project::parseScene(text.value(), files.describe(entry.path), &manifest->assets, &warnings);
        if (!scene) {
            log::error("{}", scene.error().message);
            return 1;
        }
        for (const auto& w : warnings) log::warn("{}", w);
        const std::string saved = isPrefab ? project::serializePrefab(scene.value()) : project::serializeScene(scene.value());
        if (saved != text.value()) {
            if (auto written = files.writeText(entry.path, saved); !written) {
                log::error("{}", written.error().message);
                return 1;
            }
            log::info("Rewrote {}", entry.path);
        }
    }
    const std::string manifestText = project::serializeProjectManifest(manifest.value());
    auto current = files.readText(project::kProjectFileName);
    if (!current || current.value() != manifestText) {
        if (auto written = files.writeText(project::kProjectFileName, manifestText); !written) {
            log::error("{}", written.error().message);
            return 1;
        }
        log::info("Rewrote {}", project::kProjectFileName);
    }
    return 0;
}

// Bakes a TrueType or OpenType font the developer chose into a bitmap font.
int bakeFontCommand(const Options& o) {
    if (o.checkOutput.empty()) {
        log::error("--bake-font needs --output NAME (writes NAME.png and NAME.font.json)");
        return 2;
    }
    std::ifstream in(o.bakeFont, std::ios::binary);
    if (!in) {
        log::error("Cannot read {}", o.bakeFont);
        return 1;
    }
    std::ostringstream bytes;
    bytes << in.rdbuf();
    const std::string data = bytes.str();
    fontbake::BakeOptions bake;
    bake.pixelSize = o.fontSize;
    bake.smooth = o.smooth;
    bake.lineHeight = o.lineHeight;
    bake.detail = o.fontDetail;
    auto baked = fontbake::bakeFont(std::span(reinterpret_cast<const std::uint8_t*>(data.data()), data.size()), bake);
    if (!baked) {
        log::error("{}: {}", o.bakeFont, baked.error().message);
        return 1;
    }
    baked->font.source = o.fontSource.empty() ? baked->familyName : o.fontSource;
    if (o.textureId.empty()) {
        baked->font.texture = assets::AssetId{Guid::generate()};
    } else {
        const auto id = Guid::parse(o.textureId);
        if (!id || id->isNil()) {
            log::error("--texture-id: not a GUID: {}", o.textureId);
            return 2;
        }
        baked->font.texture = assets::AssetId{*id};
    }
    auto png = assets::encodePng(baked->image);
    if (!png) {
        log::error("{}", png.error().message);
        return 1;
    }
    const std::filesystem::path base(o.checkOutput);
    const auto write = [](const std::filesystem::path& path, std::string_view content) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        return static_cast<bool>(out);
    };
    const std::filesystem::path pngPath = base.string() + ".png";
    const std::filesystem::path jsonPath = base.string() + ".font.json";
    if (!write(pngPath, std::string_view(reinterpret_cast<const char*>(png->data()), png->size())) ||
        !write(jsonPath, project::serializeFont(baked->font))) {
        log::error("Cannot write {}", base.string());
        return 1;
    }
    std::printf("%s: %zu letters (%s), %dx%d image, line height %d, texture %s\n", baked->familyName.c_str(),
                baked->font.glyphs.size(), o.smooth ? "smooth" : "pixel", baked->image.width, baked->image.height,
                baked->font.lineHeight, baked->font.texture.toString().c_str());
    if (!baked->missing.empty()) std::printf("%zu characters are not in the font\n", baked->missing.size());
    return 0;
}

// Reads "20-7E,A0-FF,4E00" (hexadecimal characters and ranges).
std::optional<std::vector<fontbake::CharRange>> parseCharacters(std::string_view text) {
    std::vector<fontbake::CharRange> ranges;
    const auto hex = [](std::string_view s) -> std::optional<char32_t> {
        if (s.starts_with("U+") || s.starts_with("u+")) s.remove_prefix(2);
        if (s.empty() || s.size() > 6) return std::nullopt;
        std::uint32_t v = 0;
        for (char c : s) {
            const int d = std::isdigit(static_cast<unsigned char>(c)) ? c - '0'
                          : (c >= 'a' && c <= 'f')                    ? c - 'a' + 10
                          : (c >= 'A' && c <= 'F')                    ? c - 'A' + 10
                                                                      : -1;
            if (d < 0) return std::nullopt;
            v = v * 16 + static_cast<std::uint32_t>(d);
        }
        if (v > 0x10FFFF) return std::nullopt;
        return static_cast<char32_t>(v);
    };
    while (!text.empty()) {
        const auto comma = text.find(',');
        const std::string_view part = text.substr(0, comma);
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        const auto dash = part.find('-');
        const auto first = hex(part.substr(0, dash));
        const auto last = dash == std::string_view::npos ? first : hex(part.substr(dash + 1));
        if (!first || !last || *last < *first) return std::nullopt;
        ranges.emplace_back(*first, *last);
    }
    if (ranges.empty()) return std::nullopt;
    return ranges;
}

// Turns a TrueType or OpenType font the developer chose into an outline font.
int importFontCommand(const Options& o) {
    if (o.checkOutput.empty()) {
        log::error("--import-font needs --output NAME.pxfont");
        return 2;
    }
    std::ifstream in(o.importFont, std::ios::binary);
    if (!in) {
        log::error("Cannot read {}", o.importFont);
        return 1;
    }
    std::ostringstream bytes;
    bytes << in.rdbuf();
    const std::string data = bytes.str();
    fontbake::ImportOptions options;
    options.size = o.fontSize;
    options.smooth = !o.pixel;
    options.threshold = o.threshold;
    options.shaping = !o.noShaping;
    options.kerning = !o.noKerning;
    if (o.characters == "all") {
        options.ranges.clear(); // every character the font has
    } else if (!o.characters.empty()) {
        auto ranges = parseCharacters(o.characters);
        if (!ranges) {
            log::error("--characters: not hexadecimal characters and ranges like 20-7E,A0-FF: {}", o.characters);
            return 2;
        }
        options.ranges = std::move(*ranges);
    }
    auto imported =
        fontbake::importFont(std::span(reinterpret_cast<const std::uint8_t*>(data.data()), data.size()), options);
    if (!imported) {
        log::error("{}: {}", o.importFont, imported.error().message);
        return 1;
    }
    if (!o.fontSource.empty()) imported->font.source = o.fontSource;
    const std::vector<std::uint8_t> file = project::encodeOutlineFont(imported->font);
    std::ofstream out(o.checkOutput, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    if (!out) {
        log::error("Cannot write {}", o.checkOutput);
        return 1;
    }
    std::printf("%s: %zu letters (%s), %zu kerning pairs, %zu bytes\n", imported->familyName.c_str(),
                imported->font.glyphs.size(), o.pixel ? "pixel art" : "smooth", imported->font.kerningPairs(),
                file.size());
    std::printf("%zu rules (%zu letter rules, %zu position rules)\n", imported->font.ruleCount(),
                imported->font.shaping.substitutions.size(), imported->font.shaping.positions.size());
    for (const std::string& w : imported->warnings)
        std::printf("Warning: %s\n", w.c_str());
    if (!imported->missing.empty()) std::printf("%zu characters are not in the font\n", imported->missing.size());
    if (!o.shapeText.empty()) {
        // Each line one run, as other shapers are given it:
        // [font's letter number=character index@x,y+advance|...].
        project::OutlineFont font = imported->font;
        std::size_t lineStart = 0;
        while (lineStart <= o.shapeText.size()) {
            std::size_t lineEnd = o.shapeText.find('\n', lineStart);
            if (lineEnd == std::string::npos) lineEnd = o.shapeText.size();
            const std::string_view piece = std::string_view(o.shapeText).substr(lineStart, lineEnd - lineStart);
            lineStart = lineEnd + 1;
            std::u32string chars;
            for (std::size_t pos = 0; pos < piece.size();)
                chars.push_back(utf8::next(piece, pos));
            font.serial = 0;
            text::Script script = text::kScriptCommon;
            for (char32_t c : chars) {
                const text::Script s = text::script(c);
                if (s != text::kScriptCommon && s != text::kScriptInherited && s != text::kScriptUnknown) {
                    script = s;
                    break;
                }
            }
            bool rtl = o.direction == "rtl";
            if (o.direction == "auto") rtl = text::resolveBidi(chars).level == 1;
            const auto glyphs = text::shapeRun(font, chars, 0, chars.size(), rtl, script);
            std::string line = "[";
            for (std::size_t i = 0; i < glyphs.size(); ++i) {
                const text::ShapedGlyph& g = glyphs[i];
                if (i > 0) line += "|";
                line += std::format("{}={}", imported->fontGlyphs[g.glyph], g.cluster);
                if (g.x != 0 || g.y != 0) line += std::format("@{},{}", g.x, g.y);
                line += std::format("+{}", g.advance);
            }
            std::printf("%s]\n", line.c_str());
        }
    }
    return 0;
}

// Guesses a normal map for a picture (what Studio's Normal Map window makes).
int makeNormalMapCommand(const Options& o) {
    if (o.checkOutput.empty()) {
        log::error("--make-normal-map needs --output MAP.png");
        return 2;
    }
    std::ifstream in(o.makeNormalMap, std::ios::binary);
    if (!in) {
        log::error("Cannot read {}", o.makeNormalMap);
        return 1;
    }
    std::ostringstream bytes;
    bytes << in.rdbuf();
    const std::string data = bytes.str();
    auto image = assets::decodeImage(std::span(reinterpret_cast<const std::uint8_t*>(data.data()), data.size()),
                                     o.makeNormalMap);
    if (!image) {
        log::error("{}", image.error().message);
        return 1;
    }
    auto png = assets::encodePng(assets::makeNormalMap(image.value(), o.normalMap));
    if (!png) {
        log::error("{}", png.error().message);
        return 1;
    }
    std::ofstream out(o.checkOutput, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(png->data()), static_cast<std::streamsize>(png->size()));
    if (!out) {
        log::error("Cannot write {}", o.checkOutput);
        return 1;
    }
    std::printf("%s: a %dx%d normal map\n", o.checkOutput.c_str(), image->width, image->height);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    reportCrashesOnConsole();
    const auto options = parseArgs(argc, argv);
    if (!options) {
        printUsage();
        return 2;
    }
    if (options->printApiReference) {
        const std::string md = scripting::generateApiReferenceMarkdown();
        std::fwrite(md.data(), 1, md.size(), stdout);
        return 0;
    }
    if (!options->compileGraph.empty()) {
        // Shows what a visual script runs as (and its problems).
        const std::filesystem::path file(options->compileGraph);
        DirectoryFileSystem here(file.has_parent_path() ? file.parent_path() : std::filesystem::path("."));
        auto text = here.readText(file.filename().string());
        if (!text) {
            log::error("{}", text.error().message);
            return 1;
        }
        auto graph = scripting::parseGraph(text.value(), options->compileGraph);
        if (!graph) {
            log::error("{}", graph.error().message);
            return 1;
        }
        const auto compiled = scripting::compileGraph(graph.value(), options->compileGraph);
        for (const auto& p : compiled.problems) log::error("{}: {}", options->compileGraph, p.message);
        std::fwrite(compiled.source.data(), 1, compiled.source.size(), stdout);
        return compiled.ok() ? 0 : 1;
    }
    if (options->printComponentReference) {
        const std::string md = scene::generateComponentReferenceMarkdown();
        std::fwrite(md.data(), 1, md.size(), stdout);
        return 0;
    }
    if (!options->bakeFont.empty()) return bakeFontCommand(*options);
    if (!options->importFont.empty()) return importFontCommand(*options);
    if (!options->makeNormalMap.empty()) return makeNormalMapCommand(*options);
    if (!options->checkPackage.empty()) return checkPackageCommand(*options);
    if (!options->checkThumbnail.empty()) return checkThumbnailCommand(*options);
    if (!options->checkPicture.empty()) return checkPictureCommand(*options);
    if (!options->comparePictures.empty()) return comparePicturesCommand(*options);
    if (!options->platformUrl.empty()) {
#if defined(PX_HAVE_PLATFORM)
        if (options->publish) return publishCommand(*options);
        if (options->play) {
            headless::NetToolOptions net;
            net.ticks = options->ticks;
            net.expectLevelComplete = options->expectLevelComplete;
            net.expectNoScriptErrors = options->expectNoScriptErrors;
            net.expectJoined = options->expectJoined;
            net.expectPlayers = options->expectPlayers;
            return playCommand(*options, std::move(net));
        }
        log::error("--platform goes with --publish or --play ID");
        return 2;
#else
        log::error("This build has no platform support");
        return 1;
#endif
    }
    if (options->verbose) log::setMinLevel(log::Level::Debug);

    // A project folder, or a game package (*.pxpkg) as the platform sends it.
    std::unique_ptr<IFileSystem> files;
    if (options->projectDir.ends_with(".pxpkg")) {
        auto package = project::readPackageFile(options->projectDir);
        if (!package) {
            log::error("{}", package.error().message);
            return 1;
        }
        files = package->toFileSystem();
    } else {
        auto dir = std::make_unique<DirectoryFileSystem>(options->projectDir);
        if (options->resave) return resaveProject(*dir);
        files = std::move(dir);
    }
    if (options->budgets) return checkBudgets(*files);
    if (!options->packTo.empty()) {
        auto package = project::collectPackage(*files);
        if (!package) {
            log::error("{}", package.error().message);
            return 1;
        }
        if (auto written = project::writePackageFile(options->packTo, package.value()); !written) {
            log::error("{}", written.error().message);
            return 1;
        }
        log::info("Wrote {} ({} files, {} bytes)", options->packTo, package->files.size(), package->totalBytes());
        return 0;
    }
    auto game = runtime::loadGame(*files);
    if (!game) {
        log::error("{}", game.error().message);
        return 1;
    }
    for (const auto& w : game->warnings) log::warn("{}", w);

    if (!options->connectAddress.empty() || options->netTest) {
        headless::NetToolOptions net;
        net.connectAddress = options->connectAddress;
        net.serverKey = options->serverKey;
        net.playerName = options->playerName;
        net.clients = options->clients;
        net.latencyMs = options->latencyMs;
        net.jitterMs = options->jitterMs;
        net.lossPercent = options->lossPercent;
        net.udp = options->udp;
        net.port = options->port;
        net.ticks = options->ticks;
        net.expectLevelComplete = options->expectLevelComplete;
        net.expectNoScriptErrors = options->expectNoScriptErrors;
        net.expectJoined = options->expectJoined;
        net.expectPlayers = options->expectPlayers;
        net.vanishAt = options->vanishAt;
        net.vanishSeconds = options->vanishSeconds;
        net.expectResumed = options->expectResumed;
        if (!options->inputScriptPath.empty()) {
            const std::filesystem::path scriptPath(options->inputScriptPath);
            DirectoryFileSystem scriptDir(scriptPath.parent_path().empty() ? "." : scriptPath.parent_path());
            auto text = scriptDir.readText(scriptPath.filename().generic_string());
            if (!text) {
                log::error("{}", text.error().message);
                return 1;
            }
            auto parsed = runtime::InputScript::parse(text.value(), runtime::ActionSet(game->manifest.input));
            if (!parsed) {
                log::error("{}: {}", options->inputScriptPath, parsed.error().message);
                return 1;
            }
            net.script = std::move(parsed.value());
        }
        return options->netTest ? headless::runNetTest(game.value(), net) : headless::runBot(game.value(), net);
    }

    auto created = runtime::startSession(game.value());
    if (!created) {
        log::error("{}", created.error().message);
        return 1;
    }
    runtime::GameSession& session = *created.value();
    log::info("Loaded '{}' (scene '{}', {} entities, {} scripts)", game->manifest.name, session.scene().name(),
              session.scene().entityCount(), game->scripts->size());

    std::optional<runtime::InputScriptPlayer> script;
    int ticks = options->ticks.value_or(600);
    if (!options->inputScriptPath.empty()) {
        // The input script path is a local tool argument, not project content.
        const std::filesystem::path scriptPath(options->inputScriptPath);
        DirectoryFileSystem scriptDir(scriptPath.parent_path().empty() ? "." : scriptPath.parent_path());
        auto text = scriptDir.readText(scriptPath.filename().generic_string());
        if (!text) {
            log::error("{}", text.error().message);
            return 1;
        }
        auto parsed = runtime::InputScript::parse(text.value(), session.actions());
        if (!parsed) {
            log::error("{}: {}", options->inputScriptPath, parsed.error().message);
            return 1;
        }
        if (!options->ticks) ticks = parsed->totalTicks();
        script.emplace(std::move(parsed.value()));
    }

    const auto describePlayer = [&session]() -> std::string {
        const auto* t = session.scene().tryGet<scene::Transform>(session.player());
        if (t == nullptr) return "none";
        const auto* body = session.scene().tryGet<scene::KinematicBody>(session.player());
        return std::format("position=({:.2f}, {:.2f}) velocity=({:.1f}, {:.1f}) onGround={}", t->position.x,
                           t->position.y, body ? body->velocity.x : 0.0f, body ? body->velocity.y : 0.0f,
                           body != nullptr && body->onGround);
    };

    // What a player would hear, mixed tick by tick (no audio device).
    std::unique_ptr<audio::Mixer> mixer;
    std::unique_ptr<audio::SoundLibrary> sounds;
    std::unique_ptr<audio::GameAudio> gameAudio;
    audio::PcmSound heard;
    std::size_t soundsStarted = 0;
    double framesDue = 0.0;
    std::vector<float> block;
    const Vec2 viewport{static_cast<float>(game->manifest.settings.display.virtualResolution.x),
                        static_cast<float>(game->manifest.settings.display.virtualResolution.y)};
    if (!options->audioOut.empty() || options->expectSound) {
        mixer = std::make_unique<audio::Mixer>(48000);
        sounds = std::make_unique<audio::SoundLibrary>(*files, game->manifest.assets);
        sounds->preload();
        gameAudio = std::make_unique<audio::GameAudio>(*mixer, *sounds);
        heard.sampleRate = mixer->sampleRate();
        heard.channels = 2;
    }

    for (int i = 0; i < ticks; ++i) {
        const runtime::InputFrame frame = script ? script->next() : runtime::InputFrame{};
        session.tick(frame);
        if (gameAudio) {
            soundsStarted += session.sounds().size();
            gameAudio->play(session.sounds(), session.scene());
            gameAudio->update(session.scene(), session.musicFor(runtime::kNoPlayer),
                              audio::listenerForScene(session.scene(), viewport));
            framesDue += static_cast<double>(mixer->sampleRate()) / game->manifest.settings.tickRate;
            const auto n = static_cast<std::size_t>(framesDue);
            framesDue -= static_cast<double>(n);
            block.resize(n * 2);
            mixer->render(block.data(), n);
            for (const float v : block) heard.samples.push_back(static_cast<std::int16_t>(std::lround(v * 32767.0f)));
        }
        if (options->traceEvery > 0 && session.tickCount() % static_cast<std::uint64_t>(options->traceEvery) == 0) {
            std::printf("tick %llu held=0x%x %s\n", static_cast<unsigned long long>(session.tickCount()), frame.held,
                        describePlayer().c_str());
        }
        if (options->logEvents) {
            for (const auto& ev : session.events()) {
                std::string detail = ev.text;
                if (ev.type == runtime::GameEvent::Type::ScoreChanged) detail = std::to_string(ev.value);
                log::info("tick {}: {}{}{}", session.tickCount(), eventName(ev.type), detail.empty() ? "" : ": ",
                          detail);
            }
        }
    }

    const auto& state = session.state();
    const auto stats = session.scripts().stats();
    std::printf("ticks=%llu seconds=%.3f score=%d levelComplete=%s respawns=%d scriptErrors=%d objective=\"%s\" "
                "scripts=%zu/%zu memory=%zuKiB player: %s\n",
                static_cast<unsigned long long>(session.tickCount()), session.elapsedSeconds(), state.score,
                state.levelComplete ? "true" : "false", state.respawns, state.scriptErrors, state.objective.c_str(),
                stats.instances - stats.disabledInstances, stats.instances, stats.memoryBytes / 1024,
                describePlayer().c_str());

    if (gameAudio) {
        int peak = 0;
        for (const std::int16_t v : heard.samples) peak = std::max(peak, std::abs(static_cast<int>(v)));
        std::printf("sound: %zu sounds started, %zu sounds loaded, peak %.3f, %.2f s\n", soundsStarted, sounds->loaded(),
                    peak / 32767.0, static_cast<double>(heard.frames()) / heard.sampleRate);
        if (!options->audioOut.empty()) {
            const auto wav = audio::encodeWav(heard);
            std::ofstream out(options->audioOut, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(wav.data()), static_cast<std::streamsize>(wav.size()));
            if (!out) {
                log::error("Cannot write {}", options->audioOut);
                return 1;
            }
        }
        if (options->expectSound && (soundsStarted == 0 || peak < 33)) {
            log::error("Expected the game to make sound");
            return 3;
        }
    }
    if (options->expectLevelComplete && !state.levelComplete) {
        log::error("Expected the level to be completed");
        return 3;
    }
    if (options->expectNoScriptErrors && state.scriptErrors > 0) {
        log::error("Expected no script errors, got {}: {}", state.scriptErrors, state.lastScriptError);
        return 3;
    }
    return 0;
}

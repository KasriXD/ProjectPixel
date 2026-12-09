// Screen effects (Milestone 44, docs/screen-effects.md): effect items in the
// Screen Effects service, the plan of passes, the passes on the processor,
// the renderers' capture order, the frame recorder, scripts, multiplayer
// and Studio's ready-made looks.
#include <doctest.h>

#include "px/core/FileSystem.hpp"
#include "px/editor/EffectLooks.hpp"
#include "px/editor/SceneDocument.hpp"
#include "px/net/Bytes.hpp"
#include "px/net/Replication.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/render/Camera2D.hpp"
#include "px/render/FrameRecorder.hpp"
#include "px/render/SceneRenderer.hpp"
#include "px/render/ScreenEffects.hpp"
#include "px/render/TextureCache.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Scene.hpp"
#include "px/scene/Services.hpp"
#include "px/scripting/ScriptLibrary.hpp"
#include "px/shading/Shader.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

using namespace px;
using namespace px::scene;

namespace {

const assets::AssetId kLookup{*Guid::parse("eeeeeeee-0000-4000-8000-000000000001")};
const assets::AssetId kBadLookup{*Guid::parse("eeeeeeee-0000-4000-8000-000000000002")};

// Keeps the order effects are begun and ended in, and what is drawn meanwhile.
class Recording final : public render::IRenderer2D {
public:
    std::vector<std::string> calls;
    std::vector<render::EffectChain> chains;
    bool effects = true;

    render::TextureHandle createTexture(const assets::Image&, assets::TextureFilter) override { return ++m_next; }
    void destroyTexture(render::TextureHandle) override {}
    Vec2i textureSize(render::TextureHandle) const override { return {16, 16}; }
    void beginFrame(Color) override {}
    void drawSprite(const render::SpriteDraw&) override { calls.emplace_back("sprite"); }
    void fillRect(const Rect&, Color) override { calls.emplace_back("rect"); }
    void drawRect(const Rect&, Color) override {}
    void drawDebugText(Vec2, std::string_view, Color) override { calls.emplace_back("text"); }
    void endFrame() override {}
    bool beginEffects(Color) override {
        if (!effects) return false;
        calls.emplace_back("begin");
        return true;
    }
    void endEffects(const render::EffectChain& chain) override {
        calls.emplace_back(std::format("end {}", chain.effects.size()));
        chains.push_back(chain);
    }
    [[nodiscard]] bool canDrawEffects() const override { return effects; }

private:
    render::TextureHandle m_next = 0;
};

Entity addEffect(Scene& scene, const char* name) {
    ensureServices(scene);
    return scene.createEntity(name, findService(scene, ServiceKind::ScreenEffects));
}

render::Camera2D camera() {
    render::Camera2D cam;
    cam.viewport = {320.0f, 180.0f};
    cam.center = {160.0f, 90.0f};
    return cam;
}

// A picture of `w` x `h` pixels of one colour.
assets::Image plain(int w, int h, Color c) {
    assets::Image image;
    image.width = w;
    image.height = h;
    image.pixels.resize(static_cast<std::size_t>(w * h * 4));
    for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
        image.pixels[i] = c.r;
        image.pixels[i + 1] = c.g;
        image.pixels[i + 2] = c.b;
        image.pixels[i + 3] = c.a;
    }
    return image;
}

const std::uint8_t* at(const assets::Image& image, int x, int y) {
    return &image.pixels[static_cast<std::size_t>((y * image.width + x) * 4)];
}

// The plan for one effect, run on `screen`.
assets::Image run(const render::ScreenEffect& effect, assets::Image screen, float pixelsPerUnit = 1.0f,
                  float time = 0.0f) {
    render::EffectChain chain;
    chain.effects.push_back(effect);
    chain.time = time;
    const auto plan = render::planEffects(chain, {screen.width, screen.height}, pixelsPerUnit);
    render::runEffectsOnProcessor(plan, screen);
    return screen;
}

// A look-up picture of N*N x N pixels: blue picks the square, red across, green down.
assets::Image lookupPicture(int n, bool identity) {
    assets::Image image;
    image.width = n * n;
    image.height = n;
    image.pixels.resize(static_cast<std::size_t>(n * n * n * 4));
    for (int b = 0; b < n; ++b) {
        for (int g = 0; g < n; ++g) {
            for (int r = 0; r < n; ++r) {
                std::uint8_t* p = &image.pixels[static_cast<std::size_t>((g * n * n + b * n + r) * 4)];
                const auto v = [n](int i) { return static_cast<std::uint8_t>(std::lround(i * 255.0 / (n - 1))); };
                p[0] = identity ? v(r) : 255;
                p[1] = identity ? v(g) : 0;
                p[2] = identity ? v(b) : 255;
                p[3] = 255;
            }
        }
    }
    return image;
}

} // namespace

TEST_CASE("Screen effects: items in the Screen Effects service, in order; off ones and screen ones apart") {
    Scene scene;
    ColorGrade night;
    night.saturation = 0.5f;
    scene.set(addEffect(scene, "Night"), night);
    Blur blur;
    blur.enabled = false;
    scene.set(addEffect(scene, "Soft"), blur);
    Glow glow;
    glow.radius = 3.0f;
    scene.set(addEffect(scene, "Glow"), glow);
    scene.set(addEffect(scene, "Old Screen"), RetroScreen{}); // covers the screen by default
    CHECK(placeProblems(scene).empty());

    Recording r;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    render::TextureCache textures(r, files, registry);
    const auto world = render::effectChain(scene, textures, false, 2.5, 3.0f);
    REQUIRE(world.effects.size() == 2); // the blur is off
    CHECK(world.effects[0].kind == render::EffectKind::ColorGrade);
    CHECK(world.effects[0].saturation == 0.5f);
    CHECK(world.effects[1].kind == render::EffectKind::Glow);
    CHECK(world.time == 2.5f);
    CHECK(world.gamePixel == 3.0f);
    const auto screen = render::effectChain(scene, textures, true);
    REQUIRE(screen.effects.size() == 1);
    CHECK(screen.effects[0].kind == render::EffectKind::Retro);

    // An effect outside its service is a problem the loader refuses; so is one with two effects.
    Scene wrong;
    ensureServices(wrong);
    wrong.set(wrong.createEntity("Loose"), Glow{});
    CHECK_FALSE(placeProblems(wrong).empty());
    Scene two;
    const Entity both = addEffect(two, "Both");
    two.set(both, Glow{});
    two.set(both, Blur{});
    CHECK_FALSE(placeProblems(two).empty());
}

TEST_CASE("Screen effects: the world's effects inside the screen's, around the right drawing") {
    Scene scene;
    scene.set(addEffect(scene, "Glow"), Glow{});
    scene.set(addEffect(scene, "Old Screen"), RetroScreen{});
    const Entity hero = scene.createEntity("Hero");
    scene.set(hero, Transform{{100, 100}});
    Sprite sprite;
    sprite.size = {16, 16};
    scene.set(hero, sprite);
    const Entity panel = scene.createEntity("Panel");
    scene.set(panel, Transform{{4, 4}});
    scene.set(panel, Panel{}); // a screen item

    Recording r;
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    render::TextureCache textures(r, files, registry);
    render::SceneRenderOptions options;
    const auto stats = render::renderScene(scene, camera(), r, textures, options);
    CHECK(stats.effects == 2);
    // begin (screen), begin (world), the sprite, end (world: 1), the panel, end (screen: 1).
    const std::vector<std::string> want{"begin", "begin", "sprite", "end 1", "rect", "end 1"};
    CHECK(r.calls == want);

    // Turned off (the player's setting), or a renderer that cannot: drawn plain.
    r.calls.clear();
    options.effects = false;
    CHECK(render::renderScene(scene, camera(), r, textures, options).effects == 0);
    CHECK(std::count(r.calls.begin(), r.calls.end(), "begin") == 0);
    r.calls.clear();
    options.effects = true;
    r.effects = false;
    CHECK(render::renderScene(scene, camera(), r, textures, options).effects == 0);
    CHECK(std::count(r.calls.begin(), r.calls.end(), "sprite") == 1);
}

TEST_CASE("Screen effects: the plan's passes, sizes and blur widths follow the game's pixels") {
    render::ScreenEffect glow;
    glow.kind = render::EffectKind::Glow;
    glow.radius = 4.0f;
    render::EffectChain chain;
    chain.effects.push_back(glow);
    const auto plan = render::planEffects(chain, {960, 540}, 3.0f);
    REQUIRE_FALSE(plan.passes.empty());
    CHECK(plan.passes.front().mode == render::EffectPassMode::Down);
    CHECK(plan.passes.back().mode == render::EffectPassMode::GlowAdd);
    CHECK(plan.pictures[static_cast<std::size_t>(plan.result)] == Vec2i{960, 540});
    for (const auto& pass : plan.passes) {
        CHECK(pass.output != pass.input); // never reads the picture it writes
        CHECK(pass.output < static_cast<int>(plan.pictures.size()));
    }
    // Larger game pixels (or a zoomed editing view): a wider blur for the same radius.
    const auto smaller = render::planEffects(chain, {960, 540}, 1.0f);
    chain.gamePixel = 3.0f;
    const auto zoomed = render::planEffects(chain, {960, 540}, 1.0f);
    REQUIRE(zoomed.passes.size() == plan.passes.size());
    for (std::size_t i = 0; i < plan.passes.size(); ++i)
        CHECK(zoomed.passes[i].params == plan.passes[i].params); // 1 x 3 is 3 x 1
    REQUIRE(smaller.passes.size() >= 2);
    CHECK(smaller.passes[1].params != plan.passes[1].params);

    // Nothing to do: no passes, the screen as it is.
    render::EffectChain none;
    const auto empty = render::planEffects(none, {960, 540}, 3.0f);
    CHECK(empty.passes.empty());
    CHECK(empty.result == 0);

    // At most kMaxEffectsInChain effects are worked out.
    render::EffectChain many;
    render::ScreenEffect grade;
    grade.kind = render::EffectKind::ColorGrade;
    for (int i = 0; i < render::kMaxEffectsInChain + 5; ++i)
        many.effects.push_back(grade);
    CHECK(render::planEffects(many, {64, 64}, 1.0f).passes.size() ==
          static_cast<std::size_t>(render::kMaxEffectsInChain));
}

TEST_CASE("Screen effects on the processor: grading, blur, glow, distortion, old screens, shaders") {
    // Black and white: every pixel grey; brightness lifts it.
    render::ScreenEffect grey;
    grey.kind = render::EffectKind::ColorGrade;
    grey.saturation = 0.0f;
    const auto g = run(grey, plain(8, 8, Color{200, 40, 20, 255}));
    CHECK(std::abs(at(g, 3, 3)[0] - at(g, 3, 3)[1]) <= 1);
    CHECK(std::abs(at(g, 3, 3)[1] - at(g, 3, 3)[2]) <= 1);
    CHECK(at(g, 3, 3)[3] == 255);
    render::ScreenEffect lighter;
    lighter.kind = render::EffectKind::ColorGrade;
    lighter.brightness = 0.25f;
    CHECK(at(run(lighter, plain(4, 4, Color{100, 100, 100, 255})), 1, 1)[0] > 100);
    // Amount 0: the picture as it was.
    render::ScreenEffect none = grey;
    none.amount = 0.0f;
    CHECK(at(run(none, plain(4, 4, Color{200, 40, 20, 255})), 1, 1)[0] == 200);

    // A blur spreads one white pixel, wider for bigger game pixels; a flat picture stays flat.
    assets::Image dot = plain(32, 32, Color{0, 0, 0, 255});
    std::uint8_t* middle = &dot.pixels[static_cast<std::size_t>((16 * 32 + 16) * 4)];
    middle[0] = middle[1] = middle[2] = 255;
    render::ScreenEffect blur;
    blur.kind = render::EffectKind::Blur;
    blur.radius = 2.0f;
    const auto soft = run(blur, dot);
    CHECK(at(soft, 16, 16)[0] < 255);
    CHECK(at(soft, 17, 16)[0] > 0);
    CHECK(at(soft, 16, 18)[0] > 0);
    CHECK(at(soft, 0, 0)[0] == 0);
    const auto wider = run(blur, dot, 3.0f);
    CHECK(at(wider, 21, 16)[0] > at(soft, 21, 16)[0]);
    CHECK(at(run(blur, plain(32, 32, Color{90, 120, 30, 255})), 9, 9)[1] == 120);

    // A glow lights up around bright pixels only.
    render::ScreenEffect glow;
    glow.kind = render::EffectKind::Glow;
    glow.radius = 3.0f;
    glow.threshold = 0.5f;
    const auto lit = run(glow, dot);
    CHECK(at(lit, 18, 16)[0] > 0);
    CHECK(at(lit, 16, 16)[0] == 255);
    assets::Image dim = dot;
    dim.pixels[static_cast<std::size_t>((16 * 32 + 16) * 4)] = 90; // below the threshold
    dim.pixels[static_cast<std::size_t>((16 * 32 + 16) * 4 + 1)] = 90;
    dim.pixels[static_cast<std::size_t>((16 * 32 + 16) * 4 + 2)] = 90;
    CHECK(at(run(glow, dim), 18, 16)[0] == 0);

    // A distortion of nothing moves nothing; one that moves keeps a flat picture flat.
    render::ScreenEffect wave;
    wave.kind = render::EffectKind::Distortion;
    wave.amount = 0.0f;
    const auto still = run(wave, dot);
    CHECK(still.pixels == dot.pixels);
    wave.amount = 3.0f;
    CHECK(at(run(wave, plain(32, 32, Color{10, 200, 30, 255}), 1.0f, 0.4f), 5, 7)[1] == 200);
    CHECK(run(wave, dot, 1.0f, 0.0f).pixels != run(wave, dot, 1.0f, 0.3f).pixels); // waves move

    // Fewer colours: two shades of each.
    render::ScreenEffect handheld;
    handheld.kind = render::EffectKind::Retro;
    handheld.colors = 2;
    const auto two = run(handheld, plain(8, 8, Color{200, 40, 140, 255}));
    for (int c = 0; c < 3; ++c)
        CHECK((at(two, 4, 4)[c] == 0 || at(two, 4, 4)[c] == 255));
    // Lines between rows: darker at the edges of each game pixel's row (4 screen pixels here).
    render::ScreenEffect lines;
    lines.kind = render::EffectKind::Retro;
    lines.scanlines = 0.5f;
    const auto lined = run(lines, plain(16, 16, Color{200, 200, 200, 255}), 4.0f);
    CHECK(at(lined, 8, 0)[0] != at(lined, 8, 1)[0]);

    // A creator's shader over the whole picture; when it would take too long, the picture as it is.
    auto compiled = shading::compile("color.rgb = vec3(1, 1, 1) - color.rgb\n");
    REQUIRE(compiled.ok());
    render::ScreenEffect invert;
    invert.kind = render::EffectKind::Shader;
    invert.program = std::make_shared<shading::Program>(*compiled.program);
    const auto inverted = run(invert, plain(4, 4, Color{200, 40, 20, 255}));
    CHECK(at(inverted, 1, 1)[0] == 55);
    CHECK(at(inverted, 1, 1)[1] == 215);
    render::EffectChain chain;
    chain.effects.push_back(invert);
    assets::Image skipped = plain(4, 4, Color{200, 40, 20, 255});
    const auto plan = render::planEffects(chain, {4, 4}, 1.0f);
    CHECK(render::processorShaderSteps(plan) > 0);
    render::runEffectsOnProcessor(plan, skipped, false);
    CHECK(at(skipped, 1, 1)[0] == 200);

    // docs/screen-effects.md's Sepia: a grey turns brown (more red than green than blue).
    auto sepia = shading::compile("param amount = 1 from 0 to 1\n"
                                  "local grey = dot(color.rgb, vec3(0.299, 0.587, 0.114))\n"
                                  "color.rgb = mix(color.rgb, vec3(grey * 1.07, grey * 0.74, grey * 0.43), amount)\n");
    REQUIRE_MESSAGE(sepia.ok(), sepia.error.describe());
    render::ScreenEffect photo;
    photo.kind = render::EffectKind::Shader;
    photo.program = std::make_shared<shading::Program>(*sepia.program);
    photo.params = shading::paramValues(*photo.program, {});
    const auto brown = run(photo, plain(4, 4, Color{160, 160, 160, 255}));
    CHECK(at(brown, 1, 1)[0] > at(brown, 1, 1)[1]);
    CHECK(at(brown, 1, 1)[1] > at(brown, 1, 1)[2]);
}

TEST_CASE("Screen effects: look-up pictures must be N*N x N; the same table keeps the colours") {
    Recording r;
    MemoryFileSystem files;
    auto good = assets::encodePng(lookupPicture(8, true));
    auto bad = assets::encodePng(plain(30, 8, colors::white));
    REQUIRE(good);
    REQUIRE(bad);
    files.addFile("table.png", good.value());
    files.addFile("bad.png", bad.value());
    assets::AssetRegistry registry;
    REQUIRE(
        registry.add({kLookup, assets::AssetType::Texture, "table", "table.png", assets::TextureFilter::Nearest}).ok());
    REQUIRE(
        registry.add({kBadLookup, assets::AssetType::Texture, "bad", "bad.png", assets::TextureFilter::Nearest}).ok());
    render::TextureCache textures(r, files, registry);
    const auto table = textures.colorLookup(kLookup);
    CHECK(table.size == 8);
    REQUIRE(table.image != nullptr);
    CHECK(textures.colorLookup(kBadLookup).size == 0); // warned once, used as no table

    render::ScreenEffect grade;
    grade.kind = render::EffectKind::ColorGrade;
    grade.lookupImage = table.image;
    grade.lookupSize = table.size;
    grade.lookup = table.texture;
    const auto same = run(grade, plain(4, 4, Color{180, 60, 120, 255}));
    CHECK(std::abs(at(same, 1, 1)[0] - 180) <= 2);
    CHECK(std::abs(at(same, 1, 1)[1] - 60) <= 2);
    CHECK(std::abs(at(same, 1, 1)[2] - 120) <= 2);
    const auto magentaTable = lookupPicture(4, false);
    grade.lookupImage = &magentaTable;
    grade.lookupSize = 4;
    const auto magenta = run(grade, plain(4, 4, Color{20, 200, 90, 255}));
    CHECK(at(magenta, 2, 2)[0] == 255);
    CHECK(at(magenta, 2, 2)[1] == 0);
}

TEST_CASE("Screen effects: the machine's sine; the processor's picture size") {
    for (float x = -40.0f; x <= 40.0f; x += 0.137f) {
        CHECK(std::abs(render::effectSin(x) - std::sin(x)) < 2e-6f);
        CHECK(render::effectSin(-x) == -render::effectSin(x));
    }
    // Small enough: the whole screen.
    CHECK(render::processorEffectSize({960, 540}, {320, 180}, 1u << 19) == Vec2i{960, 540});
    // A pixel game larger than the budget: the most whole game pixels that fit.
    CHECK(render::processorEffectSize({1920, 1080}, {320, 180}, 1u << 19) == Vec2i{960, 540});
    // Not whole: scaled down to fit.
    const Vec2i s = render::processorEffectSize({2000, 1000}, {333, 177}, 1u << 19);
    CHECK(static_cast<std::uint64_t>(s.x) * static_cast<std::uint64_t>(s.y) <= (1u << 19));
    CHECK(s.x > s.y);
    CHECK(render::processorEffectPixels() >= (1u << 19));
}

TEST_CASE("Screen effects: the frame recorder draws moving effects again; still ones once") {
    Scene scene;
    Distortion heat;
    heat.kind = "heat";
    const Entity e = addEffect(scene, "Heat");
    scene.set(e, heat);
    Recording real;
    render::FrameRecorder recorder(real);
    MemoryFileSystem files;
    assets::AssetRegistry registry;
    render::TextureCache textures(real, files, registry);
    render::SceneRenderOptions options;
    const auto frame = [&](double time) {
        options.time = time;
        recorder.beginFrame(colors::black);
        render::renderScene(scene, camera(), recorder, textures, options);
    };
    frame(0.5);
    recorder.replay();
    REQUIRE(real.chains.size() == 1);
    CHECK(real.chains[0].time == 0.5f);
    frame(0.5);
    CHECK(recorder.sameAsShown());
    frame(0.75); // heat shimmers: the picture changes with the time
    CHECK_FALSE(recorder.sameAsShown());
    recorder.replay();
    CHECK(real.chains.back().time == 0.75f);

    // A still effect (colour grading) is the same frame whatever the time; a changed setting is not.
    Scene still;
    const Entity night = addEffect(still, "Night");
    still.set(night, ColorGrade{});
    const auto stillFrame = [&](double time) {
        options.time = time;
        recorder.beginFrame(colors::black);
        render::renderScene(still, camera(), recorder, textures, options);
    };
    stillFrame(1.0);
    recorder.replay();
    stillFrame(2.0);
    CHECK(recorder.sameAsShown());
    still.get<ColorGrade>(night).saturation = 0.2f;
    stillFrame(2.0);
    CHECK_FALSE(recorder.sameAsShown());
}

TEST_CASE("Screen effects: saved with the scene; unknown kinds refused when loaded") {
    Scene scene;
    ensureServices(scene);
    Distortion lens;
    lens.kind = "lens";
    lens.amount = -0.4f;
    lens.centre = {0.25f, 0.75f};
    scene.set(addEffect(scene, "Lens"), lens);
    RetroScreen old;
    old.colors = 4;
    old.coversScreen = false;
    scene.set(addEffect(scene, "Handheld"), old);
    const std::string saved = project::serializeScene(scene);
    auto loaded = project::parseScene(saved, "effects.scene.json");
    REQUIRE_MESSAGE(loaded.ok(), (loaded.ok() ? "" : loaded.error().message));
    const Scene& back = loaded.value();
    CHECK(back.get<Distortion>(back.findByName("Lens")).kind == "lens");
    CHECK(back.get<Distortion>(back.findByName("Lens")).centre == Vec2{0.25f, 0.75f});
    CHECK(back.get<RetroScreen>(back.findByName("Handheld")).colors == 4);
    CHECK_FALSE(back.get<RetroScreen>(back.findByName("Handheld")).coversScreen);
    CHECK(project::serializeScene(back) == saved);

    // Unknown kinds are refused when loaded.
    std::string broken = saved;
    const auto where = broken.find("\"lens\"");
    REQUIRE(where != std::string::npos);
    broken.replace(where, 6, "\"swirl\"");
    CHECK_FALSE(project::parseScene(broken, "effects.scene.json").ok());
}

TEST_CASE("Screen effects: scripts find them by name, turn them on and change them") {
    Scene scene;
    ColorGrade night;
    night.enabled = false;
    scene.set(addEffect(scene, "Night"), night);
    scene.set(addEffect(scene, "Soft"), Blur{});
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId script{Guid(0xEFF, 1)};
    REQUIRE(library
                ->add(script, "scripts/rules.luau", R"(
local Rules = {}
function Rules:Start()
    local all = ScreenEffects.getAll()
    print(#all, all[1].name, all[2].name)
    ScreenEffects.get("Night"):set("ColorGrade", "enabled", true)
    ScreenEffects.get("Soft"):set("Blur", "radius", 5)
    Tween.to(ScreenEffects.get("Night"), {["ColorGrade.saturation"] = 0.25}, 0.1)
    assert(ScreenEffects.get("Nothing") == nil)
end
return Rules
)")
                .ok());
    const Entity rules = scene.createEntity("Rules");
    scene.set(rules, Scripts{{AttachedScript{script, {}}}});
    project::ProjectManifest m;
    m.name = "Effects";
    auto session = runtime::GameSession::create(m, std::move(scene), library);
    REQUIRE(session.ok());
    auto& s = *session.value();
    for (int i = 0; i < 20; ++i)
        s.tick();
    CHECK(s.state().scriptErrors == 0);
    const Scene& w = s.scene();
    CHECK(w.get<ColorGrade>(w.findByName("Night")).enabled);
    CHECK(w.get<ColorGrade>(w.findByName("Night")).saturation == doctest::Approx(0.25f));
    CHECK(w.get<Blur>(w.findByName("Soft")).radius == 5.0f);
}

TEST_CASE("Screen effects in Studio: ready-made looks go into Screen Effects as one undo step") {
    Scene scene;
    ensureServices(scene);
    editor::SceneDocument document(assets::AssetId{Guid(0xEFF, 2)}, std::move(scene));
    const auto looks = editor::effectLooks();
    REQUIRE(looks.size() >= 10);
    std::vector<std::string> names;
    for (std::size_t i = 0; i < looks.size(); ++i) {
        const Entity e = editor::addEffectLook(document, i);
        REQUIRE_FALSE(e.isNull());
        CHECK(serviceOf(document.scene(), e) == ServiceKind::ScreenEffects);
        CHECK(effectOf(document.scene(), e).size() > 0);
        names.push_back(document.scene().get<EntityInfo>(e).name);
    }
    CHECK(placeProblems(document.scene()).empty());
    const Entity night = document.scene().findByName("Night");
    REQUIRE_FALSE(night.isNull());
    CHECK(document.scene().get<ColorGrade>(night).warmth < 0.0f);
    CHECK(document.scene().get<RetroScreen>(document.scene().findByName("Handheld")).colors == 4);
    CHECK(editor::addEffectLook(document, looks.size()).isNull());
    // Each look was one step: undoing as many steps leaves no effects.
    for (std::size_t i = 0; i < looks.size(); ++i)
        document.undo();
    CHECK(document.scene().children(findService(document.scene(), ServiceKind::ScreenEffects)).empty());
}

TEST_CASE("Screen effects in Studio: Order moves an effect earlier or later in the chain") {
    Scene scene;
    ensureServices(scene);
    editor::SceneDocument document(assets::AssetId{Guid(0xEFF, 3)}, std::move(scene));
    const Entity glow = editor::addEffectLook(document, 0);
    const Entity night = editor::addEffectLook(document, 2);
    const Entity tv = editor::addEffectLook(document, 9);
    const Entity service = findService(document.scene(), ServiceKind::ScreenEffects);
    using Move = editor::SceneDocument::OrderMove;
    CHECK(document.scene().children(service) == std::vector<Entity>{glow, night, tv});
    CHECK(document.moveInDrawOrder(tv, Move::ToBack)); // Run First
    CHECK(document.scene().children(service) == std::vector<Entity>{tv, glow, night});
    CHECK(document.moveInDrawOrder(glow, Move::Forward)); // Run Later
    CHECK(document.scene().children(service) == std::vector<Entity>{tv, night, glow});
    CHECK_FALSE(document.moveInDrawOrder(glow, Move::ToFront)); // already last
    document.undo();
    CHECK(document.scene().children(service) == std::vector<Entity>{tv, glow, night});
}

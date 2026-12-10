// Fast on cheap phones (docs/performance.md): frame pacing, the frame
// limiter, frame statistics, not drawing a frame like the last, memory, and
// the budgets.
#include <doctest.h>

#include "px/core/Memory.hpp"
#include "px/core/Time.hpp"
#include "px/project/Budgets.hpp"
#include "px/render/FrameRecorder.hpp"

#include <cmath>
#include <string>
#include <vector>

using namespace px;

TEST_CASE("Performance: wobbly 60 Hz frames give one tick each, and game time keeps up") {
    FramePacer pacer;
    pacer.setRefreshRate(60.0);
    FixedStepClock clock(1.0 / 60.0);
    const double wobble[] = {0.0164, 0.0170, 0.0165, 0.0169, 0.0167, 0.0163, 0.0171};
    double real = 0.0;
    double paced = 0.0;
    int ticks = 0;
    int uneven = 0;
    for (int i = 0; i < 600; ++i) {
        const double dt = wobble[i % 7];
        real += dt;
        const double p = pacer.pace(dt);
        paced += p;
        const int steps = clock.advance(p);
        ticks += steps;
        if (steps != 1) ++uneven;
    }
    // Without pacing about a third of these frames run 0 or 2 ticks.
    CHECK(uneven <= 6);
    CHECK(std::fabs(paced - real) < 0.003); // what snapping kept is handed back
    CHECK(std::abs(ticks - static_cast<int>(std::lround(real * 60.0))) <= 1);
    // A 120 Hz screen: two frames a tick.
    pacer.setRefreshRate(120.0);
    FixedStepClock half(1.0 / 60.0);
    int t120 = 0;
    for (int i = 0; i < 120; ++i) t120 += half.advance(pacer.pace(i % 2 ? 0.0082 : 0.0085));
    CHECK(std::abs(t120 - 60) <= 1);
    // A stall is not smoothed (the clock limits catch-up instead).
    CHECK(pacer.pace(0.5) == doctest::Approx(0.5));
    CHECK(pacer.pace(-1.0) == 0.0);
}

TEST_CASE("Performance: the frame limiter keeps fixed deadlines") {
    FrameLimiter limiter;
    CHECK(limiter.wait(10.0, 30.0) == 0.0); // the first frame starts the deadlines
    // The frame took 10 ms: wait the rest of the 33 ms.
    CHECK(limiter.wait(10.010, 30.0) == doctest::Approx(1.0 / 30.0 - 0.010).epsilon(0.001));
    // Sleeping 2 ms too long does not push the next deadline back.
    const double next = 10.0 + 2.0 / 30.0;
    CHECK(limiter.wait(10.0 + 1.0 / 30.0 + 0.002 + 0.010, 30.0) == doctest::Approx(next - (10.0 + 1.0 / 30.0 + 0.012)).epsilon(0.01));
    // Far behind: start again from now, no burst of frames.
    CHECK(limiter.wait(20.0, 30.0) == 0.0);
    CHECK(limiter.wait(20.001, 30.0) > 0.03);
    CHECK(limiter.wait(21.0, 0.0) == 0.0); // no limit
}

TEST_CASE("Performance: frame statistics") {
    FrameStats stats;
    for (int i = 1; i <= 100; ++i) stats.add(i / 1000.0, i % 4 != 0);
    const auto s = stats.summary();
    CHECK(s.frames == 100);
    CHECK(s.drawn == 75);
    CHECK(s.skipped == 25);
    CHECK(s.averageMs == doctest::Approx(50.5));
    CHECK(s.p95Ms == doctest::Approx(95.0));
    CHECK(s.worstMs == doctest::Approx(100.0));
    stats.clear();
    CHECK(stats.summary().frames == 0);
}

TEST_CASE("Performance: this program's memory") {
    const ProcessMemory m = processMemory();
#if defined(__linux__) || defined(_WIN32) || defined(__APPLE__)
    CHECK(m.resident > 1024u * 1024u);
    CHECK(m.peak >= m.resident / 2);
#else
    CHECK(m.resident == 0u); // unknown here
#endif
}

namespace {
class Counting final : public render::IRenderer2D {
public:
    int frames = 0;
    int draws = 0;
    int lights = 0;
    bool light = true;
    std::vector<std::string> texts;
    render::TextureHandle createTexture(const assets::Image&, assets::TextureFilter) override { return 7; }
    void destroyTexture(render::TextureHandle) override {}
    [[nodiscard]] Vec2i textureSize(render::TextureHandle) const override { return {4, 4}; }
    void beginFrame(Color) override { ++frames; }
    void drawSprite(const render::SpriteDraw&) override { ++draws; }
    void fillRect(const Rect&, Color) override { ++draws; }
    void drawRect(const Rect&, Color) override { ++draws; }
    void drawDebugText(Vec2, std::string_view t, Color) override { texts.emplace_back(t); }
    void drawDebugTextScaled(Vec2, std::string_view t, Color, float) override { texts.emplace_back(t); }
    void endFrame() override {}
    bool beginLights(Vec2, Color, float) override { return light; }
    void drawLight(Vec2, float, Color) override { ++lights; }
    [[nodiscard]] bool canLight() const override { return light; }
};

void scene(render::IRenderer2D& r, float x, const char* hud) {
    r.beginFrame(Color{1, 2, 3, 255});
    render::SpriteDraw d;
    d.texture = 7;
    d.dest = {x, 10, 16, 16};
    r.drawSprite(d);
    r.fillRect({0, 0, 5, 5}, colors::white);
    if (r.beginLights({320, 180}, Color{0, 0, 0, 255}, 1.0f)) {
        r.drawLight({1, 1}, 5, colors::white);
        r.endLights();
    }
    r.drawDebugText({4, 4}, hud, colors::white);
    r.endFrame();
}
} // namespace

TEST_CASE("Performance: a frame like the last one shown is not drawn again") {
    Counting real;
    render::FrameRecorder rec(real);
    CHECK(rec.createTexture(assets::Image{}, assets::TextureFilter::Nearest) == 7); // made at once
    scene(rec, 10, "SCORE 0");
    CHECK(real.frames == 0); // recorded, not drawn
    CHECK_FALSE(rec.sameAsShown()); // nothing shown yet
    rec.replay();
    CHECK(real.frames == 1);
    CHECK(real.draws == 2);
    CHECK(real.lights == 1);
    REQUIRE(real.texts.size() == 1);
    CHECK(real.texts[0] == "SCORE 0");
    scene(rec, 10, "SCORE 0");
    CHECK(rec.sameAsShown());
    scene(rec, 11, "SCORE 0"); // moved one pixel
    CHECK_FALSE(rec.sameAsShown());
    scene(rec, 10, "SCORE 1"); // only the HUD changed
    CHECK_FALSE(rec.sameAsShown());
    rec.replay();
    scene(rec, 10, "SCORE 1");
    CHECK(rec.sameAsShown());
    rec.forget(); // the window was uncovered
    CHECK_FALSE(rec.sameAsShown());
    // No lighting on the real renderer: none recorded either.
    real.light = false;
    scene(rec, 10, "SCORE 1");
    rec.replay();
    CHECK(real.lights == 2);
}

TEST_CASE("Performance: the examples are within the budgets for cheap phones") {
    for (const char* name : {"platformer", "topdown"}) {
        auto pkg = project::collectPackage(std::filesystem::path(PX_EXAMPLES_DIR) / name);
        REQUIRE(pkg.ok());
        auto report = project::checkBudgets(pkg.value());
        REQUIRE(report.ok());
        CHECK(report->ok());
        REQUIRE(report->lines.size() == 3);
        CHECK(report->lines[0].value > 1000u);         // something to download
        CHECK(report->lines[0].value < (1u << 20));    // well under a megabyte
        CHECK(report->lines[1].value > 0u);            // textures
        CHECK(report->lines[2].value <= 4096u);
        CHECK_FALSE(report->largest.empty());
        CHECK(report->largest.front().second >= report->largest.back().second);
    }
    project::BudgetLine over{"Textures in memory", 100ull << 20, project::kTextureMemoryBudget, "bytes"};
    CHECK_FALSE(over.ok());
    CHECK(project::formatBytes(1536) == "2 KiB");
    CHECK(project::formatBytes(3u << 20) == "3.0 MiB");
    CHECK(project::formatBytes(12) == "12 bytes");
}

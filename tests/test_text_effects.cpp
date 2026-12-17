#include "px/project/Project.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/runtime/TextTyping.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Scene.hpp"
#include "px/scripting/ScriptLibrary.hpp"
#include "px/text/RichText.hpp"
#include "px/text/Typing.hpp"

#include <doctest.h>

#include <memory>
#include <string>

using namespace px;
using namespace px::text;

namespace {

const TextStyle& styleAt(const RichText& r, std::size_t paragraph, std::size_t i) {
    return r.styles[r.paragraphs[paragraph].styles[i]];
}

} // namespace

TEST_CASE("Text effects: wave, shake, speed and pause tags") {
    const RichText r =
        parseRichText("[wave]a[/wave][shake=2 speed=3]b[/shake][speed=0.5]c[/speed][pause=1.5]d[pause]e");
    REQUIRE(r.paragraphs.size() == 1);
    REQUIRE(r.paragraphs[0].text == U"abcde");
    CHECK(styleAt(r, 0, 0).wave);
    CHECK(styleAt(r, 0, 0).waveHeight == 0.0f); // the font's own height
    CHECK(styleAt(r, 0, 0).waveSpeed == 1.0f);
    CHECK_FALSE(styleAt(r, 0, 1).wave);
    CHECK(styleAt(r, 0, 1).shake);
    CHECK(styleAt(r, 0, 1).shakeAmount == 2.0f);
    CHECK(styleAt(r, 0, 1).shakeSpeed == 3.0f);
    CHECK(styleAt(r, 0, 2).typingSpeed == 0.5f);
    CHECK(styleAt(r, 0, 3).typingSpeed == 1.0f);
    REQUIRE(r.pauses.size() == 2);
    CHECK(r.pauses[0] == RichPause{3, 1.5f}); // before "d"
    CHECK(r.pauses[1] == RichPause{4, kDefaultPause});
    CHECK_FALSE(r.plain());
    CHECK_FALSE(parseRichText("[pause]").plain()); // a pause alone is a tag that took effect

    // The innermost wave counts; closing it brings back the one around it.
    const RichText nested = parseRichText("[wave=2][wave=5 speed=2]a[/wave]b[/wave]c");
    CHECK(styleAt(nested, 0, 0).waveHeight == 5.0f);
    CHECK(styleAt(nested, 0, 0).waveSpeed == 2.0f);
    CHECK(styleAt(nested, 0, 1).waveHeight == 2.0f);
    CHECK_FALSE(styleAt(nested, 0, 2).wave);

    // Line breaks count as one character in reading order.
    const RichText lines = parseRichText("ab\n[pause=1]c");
    REQUIRE(lines.pauses.size() == 1);
    CHECK(lines.pauses[0].before == 3);

    // Settings out of range, unknown settings and closing pauses are shown as written.
    for (const char* bad : {"[wave=0]", "[wave=65]", "[wave speed=11]", "[wave size=2]", "[shake=-1]", "[speed]",
                            "[speed=30]", "[speed=0.01]", "[speed=2 x=1]", "[pause=0]", "[pause=11]", "[/pause]",
                            "[pause x=1]", "[pause=abc]", "[/wave]", "[/speed]"}) {
        CAPTURE(bad);
        const RichText b = parseRichText(bad);
        CHECK(b.plain());
        CHECK(stripRichText(bad) == bad);
    }
}

TEST_CASE("Typing out: when each character appears, pauses and speeds") {
    TypingTimeline t = typingTimeline(parseRichText("abc"), 10.0);
    REQUIRE(t.appears.size() == 3);
    CHECK(t.appears[0] == doctest::Approx(0.0));
    CHECK(t.appears[1] == doctest::Approx(0.1));
    CHECK(t.appears[2] == doctest::Approx(0.2));
    CHECK(t.duration == doctest::Approx(0.2));

    t = typingTimeline(parseRichText("[pause=1]a[speed=2]bc[/speed]d[pause=2]"), 10.0);
    REQUIRE(t.appears.size() == 4);
    CHECK(t.appears[0] == doctest::Approx(1.0));
    CHECK(t.appears[1] == doctest::Approx(1.1));
    CHECK(t.appears[2] == doctest::Approx(1.15)); // twice as fast
    CHECK(t.appears[3] == doctest::Approx(1.2));
    CHECK(t.duration == doctest::Approx(3.2)); // the pause after the last letter

    // Paragraph breaks and pictures are characters too.
    t = typingTimeline(parseRichText("a\n[icon=coin]"), 10.0);
    CHECK(t.characters == std::u32string{U'a', U'\n', kIconCharacter});
    // Plain text read the same way as the fast layout counts it (no carriage returns).
    CHECK(typingTimeline(plainRichText("a\r\nb"), 10.0).characters == U"a\nb");

    // No typing: everything at once.
    t = typingTimeline(parseRichText("ab[pause=3]"), 0.0);
    CHECK(t.appears == std::vector<double>{0.0, 0.0});
    CHECK(t.duration == 0.0);

    const TypingTimeline abc = typingTimeline(parseRichText("abc"), 10.0);
    CHECK(typingProgress(abc, 10.0, kTypingNotStarted, 5.0).shown == 0);
    CHECK(typingProgress(abc, 10.0, kTypingNotStarted, 5.0).typing);
    CHECK(typingProgress(abc, 10.0, kTypingSkipped, 5.0).shown == 3);
    CHECK_FALSE(typingProgress(abc, 10.0, kTypingSkipped, 5.0).typing);
    CHECK(typingProgress(abc, 0.0, 4.0, 4.0).shown == 3);
    TypingProgress p = typingProgress(abc, 10.0, 2.0, 2.15);
    CHECK(p.shown == 2);
    CHECK(p.total == 3);
    CHECK(p.typing);
    p = typingProgress(abc, 10.0, 2.0, 2.5);
    CHECK(p.shown == 3);
    CHECK_FALSE(p.typing);
    // Still typing while the last pause lasts.
    const TypingTimeline paused = typingTimeline(parseRichText("a[pause=1]"), 10.0);
    CHECK(typingProgress(paused, 10.0, 0.0, 0.5).shown == 1);
    CHECK(typingProgress(paused, 10.0, 0.0, 0.5).typing);
    CHECK_FALSE(typingProgress(paused, 10.0, 0.0, 1.5).typing);

    CHECK(typingSoundFor(U'a'));
    CHECK(typingSoundFor(U'!'));
    CHECK(typingSoundFor(kIconCharacter));
    CHECK_FALSE(typingSoundFor(U' '));
    CHECK_FALSE(typingSoundFor(U'\n'));
    CHECK_FALSE(typingSoundFor(0x200D)); // a joiner draws nothing
}

TEST_CASE("Typing out in a game: starting, scripts skip and restart it, sounds on each device") {
    scene::Scene scene;
    const scene::Entity sign = scene.createEntity("Sign");
    scene.set(sign, scene::Transform{});
    scene::Text text;
    text.text = "Hello";
    text.typingSpeed = 10.0f;
    text.typingSound = assets::AssetId{Guid(0x7E57, 9)};
    scene.set(sign, text);
    const scene::Entity out = scene.createEntity("Out");
    scene.set(out, scene::Transform{});
    scene.set(out, scene::Text{});
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId script{Guid(0x7E57, 1)};
    REQUIRE(library
                ->add(script, "scripts/rules.luau", R"(
local Rules = {}
local ticks = 0
local seen = ""
function Rules:Tick()
    ticks += 1
    local sign = World.find("Sign")
    if ticks == 2 then seen ..= tostring(sign:isTyping()) .. " " end
    if ticks == 3 then sign:skipTyping() seen ..= tostring(sign:isTyping()) .. " " end
    if ticks == 4 then sign.text = "Bye" seen ..= tostring(sign:isTyping()) .. " " end
    if ticks == 5 then sign.text = "Bye" end -- the same words: typing goes on
    if ticks == 40 then seen ..= tostring(sign:isTyping()) .. " " end
    if ticks == 41 then sign:restartTyping() seen ..= tostring(sign:isTyping()) end
    World.find("Out").text = seen
end
return Rules
)")
                .ok());
    const scene::Entity rules = scene.createEntity("Rules");
    scene.set(rules, scene::Scripts{{scene::AttachedScript{script, {}}}});
    project::ProjectManifest m;
    m.name = "Typing";
    auto session = runtime::GameSession::create(m, std::move(scene), library);
    REQUIRE(session.ok());
    auto& s = *session.value();
    const scene::Scene& w = s.scene();
    const auto signText = [&]() -> const scene::Text& { return w.get<scene::Text>(w.findByName("Sign")); };
    CHECK(signText().typingStart == scene::kTypingNotStarted);
    s.tick();
    CHECK(s.state().scriptErrors == 0);
    // Texts in the scene start typing at the end of the first tick.
    CHECK(signText().typingStart == 0.0f);
    s.tick();
    s.tick();
    CHECK(signText().typingStart == scene::kTypingSkipped);
    s.tick();
    const float restarted = signText().typingStart;
    CHECK(restarted == doctest::Approx(3.0 / 60.0)); // the time of the tick that changed it
    s.tick();
    CHECK(signText().typingStart == restarted);
    for (int i = 0; i < 36; ++i)
        s.tick();
    CHECK(s.state().scriptErrors == 0);
    CHECK(w.get<scene::Text>(w.findByName("Out")).text == "true false true false true");

    // The typing sound: on letters (not spaces), at most once a frame, silent when skipped.
    runtime::TypingSounds sounds;
    scene::Scene shown;
    const scene::Entity box = shown.createEntity("Box");
    scene::Text say;
    say.text = "a b";
    say.typingSpeed = 10.0f;
    say.typingStart = 1.0f;
    say.typingSound = assets::AssetId{Guid(0x7E57, 9)};
    say.screen = true;
    shown.set(box, say);
    std::vector<runtime::SoundEvent> heard;
    sounds.update(shown, 1.05, heard); // "a" appears
    REQUIRE(heard.size() == 1);
    CHECK(heard[0].sound == say.typingSound);
    CHECK(heard[0].entity.isNil()); // a screen text is heard everywhere
    heard.clear();
    sounds.update(shown, 1.15, heard); // " ": silent
    CHECK(heard.empty());
    sounds.update(shown, 1.25, heard); // "b"
    CHECK(heard.size() == 1);
    heard.clear();
    sounds.update(shown, 5.0, heard); // all typed: nothing new
    CHECK(heard.empty());
    // Typing again sounds again; skipping is silent.
    shown.get<scene::Text>(box).typingStart = 10.0f;
    sounds.update(shown, 10.25, heard);
    CHECK(heard.size() == 1); // two letters at once, one sound
    heard.clear();
    shown.get<scene::Text>(box).typingStart = scene::kTypingSkipped;
    sounds.update(shown, 11.0, heard);
    CHECK(heard.empty());
    // Not typing (Studio's editing view): nothing.
    shown.get<scene::Text>(box).typingStart = 20.0f;
    sounds.update(shown, std::nullopt, heard);
    CHECK(heard.empty());
    // A text seen first when it has typed already makes no sound.
    runtime::TypingSounds late;
    late.update(shown, 30.0, heard);
    CHECK(heard.empty());
}

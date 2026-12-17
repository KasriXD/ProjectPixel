#pragma once

#include "px/core/Guid.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/scene/Scene.hpp"
#include "px/text/Typing.hpp"

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

// Typing out (docs/text.md#typing-out): when a Text starts typing, and the
// sound its letters make as they appear on each device.
namespace px::runtime {

// Texts that have not started typing (Text::typingStart is
// scene::kTypingNotStarted: new in the scene, spawned, or made by a script)
// start at the game's time `now`. Called at the end of each tick, and on a
// client for the texts its own scripts make.
void startTyping(scene::Scene& scene, double now);

// The typing sounds (Text::typingSound) of the letters that appeared since
// the last frame: on each player's device, from what it shows, so they are
// never sent over the network. A text sounds at most once a frame and 20
// times a second; skipping (entity:skipTyping) is silent.
class TypingSounds {
public:
    // `gameTime`: the time the picture shows (SceneRenderOptions::gameTime;
    // not set: nothing types, nothing sounds).
    void update(const scene::Scene& scene, std::optional<double> gameTime, std::vector<SoundEvent>& out);
    void clear() { m_texts.clear(); }

    static constexpr double kMinGap = 1.0 / 20.0; // seconds between two sounds of one text

private:
    struct Seen {
        std::size_t textHash = 0;
        float speed = 0.0f;
        bool rich = false;
        float start = 0.0f;
        std::uint32_t shown = 0;
        double lastSound = -1.0e9;
        std::uint32_t frame = 0;
        text::TypingTimeline timeline;
    };
    std::unordered_map<Guid, Seen> m_texts;
    std::uint32_t m_frame = 0;
};

} // namespace px::runtime

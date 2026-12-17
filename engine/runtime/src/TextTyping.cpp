#include "px/runtime/TextTyping.hpp"

#include "px/scene/Components.hpp"
#include "px/text/RichText.hpp"

#include <functional>
#include <string_view>

namespace px::runtime {

static_assert(static_cast<double>(scene::kTypingNotStarted) == text::kTypingNotStarted &&
                  static_cast<double>(scene::kTypingSkipped) == text::kTypingSkipped,
              "Text::typingStart's special values are the typing timeline's");

void startTyping(scene::Scene& scene, double now) {
    scene.registry().each<scene::Text>([&](scene::Entity, scene::Text& t) {
        if (t.typingStart == scene::kTypingNotStarted) t.typingStart = static_cast<float>(now);
    });
}

void TypingSounds::update(const scene::Scene& scene, std::optional<double> gameTime, std::vector<SoundEvent>& out) {
    const std::uint32_t frame = ++m_frame;
    if (!gameTime) {
        m_texts.clear();
        return;
    }
    const double now = *gameTime;
    for (const scene::Entity e : scene.entities()) {
        const auto* found = scene.tryGet<scene::Text>(e);
        if (found == nullptr) continue;
        const scene::Text& t = *found;
        if (t.typingSpeed <= 0.0f || t.typingSound.isNil() || !t.visible) continue;
        const auto* info = scene.tryGet<scene::EntityInfo>(e);
        if (info == nullptr) continue;
        const std::size_t hash = std::hash<std::string_view>{}(t.text);
        auto [it, fresh] = m_texts.try_emplace(info->id);
        Seen& seen = it->second;
        seen.frame = frame;
        const bool changed = fresh || seen.textHash != hash || seen.speed != t.typingSpeed || seen.rich != t.richText;
        if (changed) {
            seen.textHash = hash;
            seen.speed = t.typingSpeed;
            seen.rich = t.richText;
            seen.timeline = text::typingTimeline(t.richText ? text::parseRichText(t.text) : text::plainRichText(t.text),
                                                 t.typingSpeed);
        }
        const text::TypingProgress progress = text::typingProgress(seen.timeline, t.typingSpeed, t.typingStart, now);
        // A text seen for the first time sounds only for what it types from
        // now on; one that started again types from its first letter.
        std::uint32_t before = seen.shown;
        if (fresh) {
            before = progress.typing ? 0 : progress.total;
        } else if (seen.start != t.typingStart || changed) {
            before = 0;
        }
        seen.start = t.typingStart;
        seen.shown = progress.shown;
        if (t.typingStart == scene::kTypingSkipped || progress.shown <= before) continue;
        if (now - seen.lastSound < kMinGap && now >= seen.lastSound) continue;
        bool sounds = false;
        for (std::uint32_t i = before; i < progress.shown && i < seen.timeline.characters.size(); ++i) {
            if (text::typingSoundFor(seen.timeline.characters[i])) {
                sounds = true;
                break;
            }
        }
        if (!sounds) continue;
        seen.lastSound = now;
        SoundEvent sound;
        sound.sound = t.typingSound;
        if (!t.screen) sound.entity = info->id; // heard from where the text is
        out.push_back(sound);
    }
    std::erase_if(m_texts, [frame](const auto& entry) { return entry.second.frame != frame; });
}

} // namespace px::runtime

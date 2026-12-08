#pragma once

#include "px/assets/Image.hpp"
#include "px/core/Result.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct SDL_Process;

namespace px::studio {

struct RendererCompareOptions {
    std::filesystem::path project; // the saved project folder
    std::string device;            // a render::deviceScreens() id ("iphone-14-pro"); empty: the game's own window
    std::filesystem::path folder;  // where the pictures are saved
    int frames = 120;              // how far the game is played (its first two seconds)
};

// Test > Compare Renderers (docs/gpu-renderer.md#in-studio): plays the
// project's start in px-player with the GPU renderer, then with the classic
// renderer (what browsers and older phones use) on the same graphics
// interface, on the chosen screen, and compares the two pictures pixel by
// pixel, like the picture checks of the test games.
class RendererCompare {
public:
    enum class State { Idle, Gpu, Classic, Done, Failed };

    RendererCompare() = default;
    ~RendererCompare();
    RendererCompare(const RendererCompare&) = delete;
    RendererCompare& operator=(const RendererCompare&) = delete;

    [[nodiscard]] Status start(const RendererCompareOptions& options);
    // Once a frame: reads the player's output and moves on to the next run.
    void update();
    void cancel();

    [[nodiscard]] State state() const { return m_state; }
    [[nodiscard]] bool running() const { return m_state == State::Gpu || m_state == State::Classic; }
    // What was found, in plain words (also logged).
    [[nodiscard]] const std::string& summary() const { return m_summary; }
    // Done: both renderers drew (false when the GPU renderer cannot run here).
    [[nodiscard]] bool compared() const { return m_compared; }
    // The same, every pixel; or only smooth scaling's rounding (at most 1
    // colour step in at most 30 pixels, as the picture checks allow).
    [[nodiscard]] bool same() const { return m_compared && m_difference.same(); }
    [[nodiscard]] bool withinAllowance() const {
        return m_compared && m_difference.sameSize && m_difference.largest <= 1 && m_difference.differing <= 30;
    }
    [[nodiscard]] const std::string& driver() const { return m_driver; }
    [[nodiscard]] const assets::Image& gpuPicture() const { return m_pictures[0]; }
    [[nodiscard]] const assets::Image& classicPicture() const { return m_pictures[1]; }
    [[nodiscard]] const assets::Image& wherePicture() const { return m_where; }
    // Grows with every new result (to refresh what shows the pictures).
    [[nodiscard]] int resultNumber() const { return m_resultNumber; }

private:
    bool launch(bool gpu);
    void runEnded(int exitCode);
    void fail(std::string why);
    void finish(std::string summary);

    RendererCompareOptions m_options;
    State m_state = State::Idle;
    SDL_Process* m_process = nullptr;
    std::string m_output; // the running player's log
    std::string m_driver;
    std::string m_summary;
    bool m_compared = false;
    assets::Image m_pictures[2];
    assets::Image m_where;
    assets::PictureDifference m_difference;
    int m_resultNumber = 0;
};

} // namespace px::studio

#include "RendererCompare.hpp"

#include "MultiplayerTest.hpp"

#include "px/core/Log.hpp"

#include <SDL3/SDL.h>

#include <format>
#include <fstream>
#include <iterator>
#include <regex>

namespace px::studio {

namespace {
std::string utf8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return {s.begin(), s.end()};
}

Result<assets::Image> loadPicture(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return makeError(ErrorCode::NotFound, "no picture at {}", utf8(file));
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return assets::decodeImage(bytes, utf8(file));
}
} // namespace

RendererCompare::~RendererCompare() { cancel(); }

Status RendererCompare::start(const RendererCompareOptions& options) {
    cancel();
    m_options = options;
    m_driver.clear();
    m_summary.clear();
    m_compared = false;
    m_difference = {};
    std::error_code ec;
    std::filesystem::create_directories(options.folder, ec);
    for (const char* name : {"gpu.png", "classic.png", "where.png"}) std::filesystem::remove(options.folder / name, ec);
    if (!launch(true)) return makeError(ErrorCode::Unsupported, "{}", m_summary);
    log::info("Comparing the renderers: playing {} frames of the game with the GPU renderer{}", options.frames,
              options.device.empty() ? "" : std::format(" on {}", options.device));
    return {};
}

bool RendererCompare::launch(bool gpu) {
    const auto player = MultiplayerTest::findProgram("px-player", PX_PLAYER_PATH);
    if (player.empty()) {
        fail("px-player was not found next to Studio (build the px_player target)");
        return false;
    }
    std::vector<std::string> args{utf8(player), utf8(m_options.project), "--frames", std::to_string(m_options.frames),
                                  "--screenshot", utf8(m_options.folder / (gpu ? "gpu.png" : "classic.png"))};
    if (gpu) {
        args.insert(args.end(), {"--renderer", "gpu"});
    } else {
        // SDL's classic renderer on the interface the GPU renderer used (Vulkan, Direct3D 12, Metal).
        args.insert(args.end(), {"--renderer", "classic", "--render-driver", m_driver});
    }
    if (!m_options.device.empty()) args.insert(args.end(), {"--device", m_options.device});
    std::vector<const char*> argv;
    for (const auto& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    m_process = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (m_process == nullptr) {
        fail(std::format("could not start px-player: {}", SDL_GetError()));
        return false;
    }
    m_output.clear();
    m_state = gpu ? State::Gpu : State::Classic;
    return true;
}

void RendererCompare::update() {
    if (!running() || m_process == nullptr) return;
    char buffer[4096];
    if (SDL_IOStream* out = SDL_GetProcessOutput(m_process)) {
        for (int rounds = 0; rounds < 16; ++rounds) {
            const std::size_t n = SDL_ReadIO(out, buffer, sizeof buffer); // a pipe that does not wait
            if (n == 0) break;
            if (m_output.size() < (1u << 20)) m_output.append(buffer, n);
        }
    }
    int code = 0;
    if (!SDL_WaitProcess(m_process, false, &code)) return;
    if (SDL_IOStream* out = SDL_GetProcessOutput(m_process)) {
        for (std::size_t n = SDL_ReadIO(out, buffer, sizeof buffer); n > 0; n = SDL_ReadIO(out, buffer, sizeof buffer)) {
            if (m_output.size() < (1u << 20)) m_output.append(buffer, n);
        }
    }
    SDL_DestroyProcess(m_process);
    m_process = nullptr;
    runEnded(code);
}

void RendererCompare::runEnded(int exitCode) {
    std::smatch match;
    if (m_state == State::Gpu) {
        static const std::regex cannot("the GPU renderer (cannot run|is not used) here: ([^\r\n]*)");
        if (std::regex_search(m_output, match, cannot)) {
            finish(std::format("This computer cannot run the GPU renderer ({}), so there is nothing to compare: "
                               "it draws with the classic renderer.",
                               match[2].str()));
            return;
        }
        static const std::regex gpuLine("Renderer: GPU \\(([a-z0-9]+)");
        // The picture and the log tell; the exit code can say more than the
        // game (a leak checker's report about a graphics driver at exit).
        std::error_code ec;
        if (!std::regex_search(m_output, match, gpuLine) || !std::filesystem::exists(m_options.folder / "gpu.png", ec)) {
            fail(std::format("the game did not play with the GPU renderer (exit code {})", exitCode));
            return;
        }
        m_driver = match[1].str();
        log::info("Comparing the renderers: now SDL's classic renderer on {}", m_driver);
        launch(false);
        return;
    }
    static const std::regex classicLine("Renderer: classic \\(([a-z0-9]+)\\)");
    std::error_code ec;
    if (!std::regex_search(m_output, match, classicLine) || match[1].str() != m_driver ||
        !std::filesystem::exists(m_options.folder / "classic.png", ec)) {
        finish(std::format("SDL's classic renderer on {} cannot run here, so there is nothing to compare with.",
                           m_driver));
        return;
    }
    auto gpu = loadPicture(m_options.folder / "gpu.png");
    auto classic = loadPicture(m_options.folder / "classic.png");
    if (!gpu || !classic) {
        fail(!gpu ? gpu.error().message : classic.error().message);
        return;
    }
    m_pictures[0] = std::move(gpu.value());
    m_pictures[1] = std::move(classic.value());
    m_difference = assets::comparePictures(m_pictures[1], m_pictures[0], &m_where);
    m_compared = true;
    if (auto png = assets::encodePng(m_where)) {
        std::ofstream(m_options.folder / "where.png", std::ios::binary)
            .write(reinterpret_cast<const char*>(png->data()), static_cast<std::streamsize>(png->size()));
    }
    const auto& d = m_difference;
    if (!d.sameSize) {
        finish("The pictures are of different sizes: something is wrong. Please report it.");
    } else if (d.same()) {
        finish(std::format("The same, every pixel ({}x{}, GPU renderer on {} and the classic renderer).",
                           m_pictures[0].width, m_pictures[0].height, m_driver));
    } else if (withinAllowance()) {
        finish(std::format("The same but for {} pixels one colour step apart (of 255): smooth scaling rounds a "
                           "little differently, which the picture checks allow.",
                           d.differing));
    } else {
        finish(std::format("{} of {} pixels differ, by up to {} of 255 (in red in the right picture). Players "
                           "on older phones and in browsers see the classic picture.",
                           d.differing, d.pixels, d.largest));
    }
}

void RendererCompare::fail(std::string why) {
    m_summary = "The comparison could not finish: " + why;
    m_state = State::Failed;
    ++m_resultNumber;
    log::error("{}", m_summary);
}

void RendererCompare::finish(std::string summary) {
    m_summary = std::move(summary);
    m_state = State::Done;
    ++m_resultNumber;
    log::info("Renderer comparison: {}", m_summary);
}

void RendererCompare::cancel() {
    if (m_process != nullptr) {
        SDL_KillProcess(m_process, true);
        int code = 0;
        (void)SDL_WaitProcess(m_process, true, &code);
        SDL_DestroyProcess(m_process);
        m_process = nullptr;
    }
    if (running()) m_state = State::Idle;
}

} // namespace px::studio

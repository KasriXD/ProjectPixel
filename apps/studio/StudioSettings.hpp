#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace px::studio {

// Per-user Studio preferences, stored as simple "key=value" lines in the
// user's preference folder (SDL_GetPrefPath), next to Dear ImGui's window
// layout file.
struct StudioSettings {
    std::vector<std::filesystem::path> recentProjects; // most recent first
    float gridSize = 16.0f;
    bool snapToGrid = true;
    bool showGrid = true;
    bool showColliders = true;
    bool showLighting = true; // darkness and lights (Lighting) in the editor's view too
    bool showParallax = false; // the editor's view moves layers by their parallax (docs/layers.md#in-studio)
    bool showEffects = true;   // screen effects in the editor's view too (docs/screen-effects.md#in-studio)
    bool clearConsoleOnPlay = true;
    // Test Multiplayer's server shows up on the network and gives the game to
    // phones that join (docs/studio.md#testing-on-a-phone).
    bool phonesJoinTests = false;
    // Test Multiplayer's player windows show the touch controls; the mouse is a finger.
    bool touchTests = false;
    std::string theme = "pixel";  // "pixel", "dark" or "light" (Theme.hpp)
    bool compactRibbon = false;    // the toolbar shows only its tabs until one is clicked
    bool showHelp = false;         // the Help panel (explains what the mouse is over)
    // Panels shown (each can be closed, and opened again from View).
    bool showExplorer = true;
    bool showProperties = true;
    bool showToolbox = true;
    bool showAssets = true;
    bool showOutput = true;
    bool fieldDescriptions = false; // Properties shows each field's explanation under it
    float uiScale = 1.0f; // multiplied with the monitor's scale
    // How Studio draws scenes and games (docs/gpu-renderer.md): "auto" (the
    // GPU renderer where it runs), "gpu" or "classic". Applies at the next start.
    std::string renderer = "auto";
    // Panel arrangement: "standard" (Explorer and Properties on the right)
    // or "classic" (Explorer on the left, Properties on the right).
    std::string layout = "standard";
    // Version of the default layouts the saved panel layout was made with;
    // Studio rebuilds the layout when its defaults change.
    int layoutVersion = 0;
    // Where the last new project was created; the welcome screen starts there.
    std::filesystem::path newProjectFolder;

    static constexpr std::size_t kMaxRecent = 10;

    void addRecent(const std::filesystem::path& folder);
    void removeRecent(const std::filesystem::path& folder);

    [[nodiscard]] static StudioSettings load(const std::filesystem::path& file);
    [[nodiscard]] bool save(const std::filesystem::path& file) const;
};

} // namespace px::studio

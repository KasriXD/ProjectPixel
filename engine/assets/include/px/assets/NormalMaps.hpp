#pragma once

#include "px/assets/Image.hpp"

#include <array>
#include <cstdint>

// Normal maps (docs/lighting.md#normal-maps): pictures whose colours say
// which way each pixel of another picture faces, so lights follow the shape
// of a drawing (a rock lit from the left is bright on its left side).
//
// The colours are the usual ones (what most drawing tools make): red is how
// much a pixel faces right, green how much it faces up, blue how much it
// faces out of the screen, each from 0 (-1) to 255 (+1). A flat pixel is
// (128, 128, 255).
namespace px::assets {

// How makeNormalMap guesses the shape of a picture.
struct NormalMapSettings {
    float strength = 2.0f; // how steep the slopes are (0.1 to 10)
    float bevel = 4.0f;    // picture pixels the edges round off over (0: a sharp edge)
    float bumps = 0.5f;    // how much light parts stand out from dark ones (0 to 1)
    bool invert = false;   // dark parts stand out instead
    int smoothing = 0;     // times the guessed heights are softened (0 to 4)
    // A tileset's tile size in picture pixels (0: one picture). Each tile is
    // guessed on its own, its edges joining the opposite ones, so tiles laid
    // side by side show no seams.
    int tileWidth = 0;
    int tileHeight = 0;
};

// Guesses a normal map for a picture: its outline is rounded off (bevel) and
// its light parts stand out (bumps). The same size; see-through pixels stay
// see-through (flat). The same picture and settings always make the same map.
[[nodiscard]] Image makeNormalMap(const Image& picture, const NormalMapSettings& settings = {});

// Which way a normal map's pixel faces on the screen (x right, y down, z out
// of the screen; length 1), from its colour. A colour with no direction
// faces straight out: (0, 0, 1).
[[nodiscard]] std::array<float, 3> normalOf(std::uint8_t r, std::uint8_t g, std::uint8_t b);

} // namespace px::assets

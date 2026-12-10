#pragma once

#include "px/assets/Image.hpp"
#include "px/core/Math.hpp"
#include "px/render/Renderer2D.hpp"

#include <vector>

// Soft light and shadows (docs/lighting.md): the outlines of things that stop
// light, the shadows they cast as triangles, and the pictures lights are
// drawn with. All of it is worked out on the processor, once, and drawn by
// both renderers the same way, so their pictures stay the same.
namespace px::render {

// A closed outline: a loop of points going round clockwise on the screen
// (y down), so the outside of every edge is on its left as you walk along
// it. Holes go the other way round.
using Outline = std::vector<Vec2>;

// The light as its shadows see it, in light-map units.
struct ShadowLight {
    Vec2 position{};  // a point light: where it is
    Vec2 direction{}; // the sun: the way its light goes (unit length); zero for a point light
    // A point light: the radius of the light itself; the sun: half its width in radians.
    float size = 0.0f;
    [[nodiscard]] bool sun() const { return direction != Vec2{}; }
};

// Things that stop a light: outlines in light-map units, how much light they
// stop, and how far their shadows reach (0: past the edge of `area`).
struct ShadowShape {
    const std::vector<Outline>* outlines = nullptr;
    float opacity = 1.0f;
    float length = 0.0f;
    // The colour of the light it lets through (coloured glass); black: none.
    Color color{0, 0, 0, 255};
};

// Triangles to draw over a light's picture in black: `solid` ones in plain
// colours, `soft` ones (the edges of soft shadows) reading the penumbra
// picture (penumbraPicture). Three corners a triangle.
struct ShadowTriangles {
    std::vector<GeometryVertex> solid;
    std::vector<GeometryVertex> soft;
    // Coloured shadows (a caster with a colour other than black), laid over
    // with the multiply blend mode: corners in (opacity * colour, opacity),
    // the soft ones from the see-through-multiplied penumbra picture.
    std::vector<GeometryVertex> tintedSolid;
    std::vector<GeometryVertex> tintedSoft;
    [[nodiscard]] bool empty() const {
        return solid.empty() && soft.empty() && tintedSolid.empty() && tintedSoft.empty();
    }
    void clear() {
        solid.clear();
        soft.clear();
        tintedSolid.clear();
        tintedSoft.clear();
    }
};

// Adds the shadow `shape` casts from `light`: the part every point of the
// light is hidden from (dark, `shape.opacity`) and soft edges where only part
// of the light is (none for a light of size 0). Everything is cut to `area`.
void castShadow(const ShadowLight& light, const ShadowShape& shape, const Rect& area, ShadowTriangles& out);

// A spotlight's shape: everything outside `coneDegrees` around
// `directionDegrees` (0 right, 90 down) from `position` made dark, with sides
// fading over `softness` (0 to 1) of half the cone. Cut to `area`.
void coneShadow(Vec2 position, float directionDegrees, float coneDegrees, float softness, const Rect& area,
                ShadowTriangles& out);

// Black over the inside of a convex `outline` at `opacity`: a shape's own
// darkness (ShadowCaster::selfShadow). Cut to `area`.
void fillOutline(const Outline& outline, float opacity, const Rect& area, ShadowTriangles& out);

// The picture of a round light: white in the middle, fading to nothing at its
// edge (`softness` 0: a hard edge; 1: from the middle), in `steps` bands
// (0: smooth). kLightPictureSize square; softness 1 and no steps is the
// renderers' own light picture.
inline constexpr int kLightPictureSize = 128;
[[nodiscard]] assets::Image lightPicture(float softness, int steps);

// The soft edge of a shadow: a triangle with its point at uv (0, 0) and its
// far side from uv (1, 0) (all in shadow) to (0, 1) (none), darkness changing
// smoothly across it along lines from the point. Black, the darkness in alpha.
inline constexpr int kPenumbraSize = 256;
[[nodiscard]] assets::Image penumbraPicture();
// The same with its colours multiplied by its see-through-ness, for coloured shadows.
[[nodiscard]] assets::Image tintedPenumbraPicture();
// A shadow caster's corner colour for coloured shadows (see ShadowTriangles).
[[nodiscard]] Color tintedShadowColor(Color color, float opacity);

// The outlines of a picture's solid parts (alpha 128 or more) within `frame`
// (picture pixels; empty: all of it), from 0 to 1 across the frame: straight
// runs joined, small steps smoothed over (by up to `tolerance` pixels), at
// most `maxPoints` points in all (the largest outlines first). Specks smaller
// than 3 pixels are left out.
[[nodiscard]] std::vector<Outline> pictureOutlines(const assets::Image& image, const Rect& frame,
                                                   float tolerance = 0.75f, int maxPoints = 256);

// The outlines of solid cells in a `width` x `height` grid (`solid(x, y)`),
// in cells: neighbouring cells join into one outline.
template <typename Solid>
[[nodiscard]] std::vector<Outline> gridOutlines(int width, int height, Solid&& solid);

// Outlines from a grid of cells, row by row (`cells`: width * height, nonzero solid).
[[nodiscard]] std::vector<Outline> cellOutlines(int width, int height, const std::vector<std::uint8_t>& cells);

template <typename Solid>
std::vector<Outline> gridOutlines(int width, int height, Solid&& solid) {
    std::vector<std::uint8_t> cells(static_cast<std::size_t>(std::max(0, width)) *
                                    static_cast<std::size_t>(std::max(0, height)));
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            cells[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] =
                solid(x, y) ? 1 : 0;
        }
    }
    return cellOutlines(width, height, cells);
}

// The signed area of an outline: positive when it goes round clockwise on
// the screen (the outside of a solid shape), negative for a hole.
[[nodiscard]] float outlineArea(const Outline& outline);

} // namespace px::render

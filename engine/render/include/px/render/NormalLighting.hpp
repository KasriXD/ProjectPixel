#pragma once

#include "px/assets/Image.hpp"
#include "px/core/Math.hpp"
#include "px/render/Renderer2D.hpp"

#include <memory>

// Normal maps (docs/lighting.md#normal-maps, ADR 0071): lights that follow
// the shape of a drawing.
//
// When a dark scene shows something with a normal map, the world is drawn a
// second time into a normal picture the size of the light map: things with a
// normal map in its colours (turned with them), everything else in black,
// which means "flat, no normal map". Each light is then drawn in a light cell
// and multiplied there by how much of it each pixel gets, facing the way the
// normal picture says (shadeLightCell). That work is a shader program run on
// the normal picture: on the graphics chip by the GPU renderer, on the
// processor by the classic one, the same arithmetic in both (docs/shaders.md).
namespace px::render {

// The program shadeLightCell runs: one pixel of the light cell's shading from
// the normal picture's pixel (params `light`: x, y from the frame's corner,
// height, 1 for the sun; `sun`: the way to the sun). nullptr if it cannot be
// compiled (never: tests compile it).
[[nodiscard]] const std::shared_ptr<const shading::Program>& normalShadeProgram();
// Its settings for a light cell of the normal picture's pixels `frame`.
[[nodiscard]] shading::BakeSettings shadeSettings(const LightShade& shade, const shading::Frame& frame);

// The sun whose light goes `way` (on the screen) from `elevation` degrees
// above the horizon, as normal maps see it.
[[nodiscard]] LightShade sunShade(Vec2 way, float elevation);

// A normal map's colours turned as its picture is drawn: mirrored first
// (flipX, flipY), then turned `degrees` clockwise on the screen. Only colours
// change; see-through-ness and the pixels' places stay. The part `frame` of
// `picture` (empty: all of it).
[[nodiscard]] assets::Image turnNormals(const assets::Image& picture, const Rect& frame, int degrees, bool flipX,
                                        bool flipY);

// How a normal map is turned for a drawing turned `rotation` degrees: whole
// degrees from 0 to 359.
[[nodiscard]] int normalTurn(float rotation);

} // namespace px::render

#include "px/render/Shadows.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <unordered_map>

namespace px::render {

namespace {

using Polygon = std::vector<GeometryVertex>;

constexpr float kPi = std::numbers::pi_v<float>;

float cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }

Vec2 normalized(Vec2 v) {
    const float l = length(v);
    return l > 0.0f ? v / l : Vec2{};
}

Vec2 direction(float radians) { return {std::cos(radians), std::sin(radians)}; }

std::uint8_t alphaOf(float opacity) {
    return static_cast<std::uint8_t>(std::lround(std::clamp(opacity, 0.0f, 1.0f) * 255.0f));
}

// Keeps the part of `poly` where `side` (a straight-line function of the
// point) is 0 or more; new corners get their picture place in between.
template <typename Side>
void keep(Polygon& poly, Side&& side) {
    if (poly.empty()) return;
    Polygon out;
    out.reserve(poly.size() + 2);
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const GeometryVertex& a = poly[i];
        const GeometryVertex& b = poly[(i + 1) % poly.size()];
        const float sa = side(a.position);
        const float sb = side(b.position);
        if (sa >= 0.0f) out.push_back(a);
        if ((sa >= 0.0f) != (sb >= 0.0f)) {
            const float t = sa / (sa - sb);
            GeometryVertex m;
            m.position = a.position + (b.position - a.position) * t;
            m.uv = a.uv + (b.uv - a.uv) * t;
            m.color = a.color;
            out.push_back(m);
        }
    }
    poly = std::move(out);
}

void keepInside(Polygon& poly, const Rect& area) {
    keep(poly, [&](Vec2 p) { return p.x - area.x; });
    keep(poly, [&](Vec2 p) { return area.right() - p.x; });
    keep(poly, [&](Vec2 p) { return p.y - area.y; });
    keep(poly, [&](Vec2 p) { return area.bottom() - p.y; });
}

// A convex polygon as triangles (a fan from its first corner).
void emit(const Polygon& poly, std::vector<GeometryVertex>& out) {
    for (std::size_t i = 1; i + 1 < poly.size(); ++i) {
        // Leave out triangles with no area (they draw nothing anyway).
        if (std::fabs(cross(poly[i].position - poly[0].position, poly[i + 1].position - poly[0].position)) < 1e-6f) {
            continue;
        }
        out.push_back(poly[0]);
        out.push_back(poly[i]);
        out.push_back(poly[i + 1]);
    }
}

void emitInside(Polygon poly, const Rect& area, std::vector<GeometryVertex>& out) {
    keepInside(poly, area);
    if (poly.size() >= 3) emit(poly, out);
}

bool reaches(const Polygon& poly, const Rect& area) {
    float x0 = poly[0].position.x;
    float x1 = x0;
    float y0 = poly[0].position.y;
    float y1 = y0;
    for (const GeometryVertex& v : poly) {
        x0 = std::min(x0, v.position.x);
        x1 = std::max(x1, v.position.x);
        y0 = std::min(y0, v.position.y);
        y1 = std::max(y1, v.position.y);
    }
    return x1 >= area.x && x0 <= area.right() && y1 >= area.y && y0 <= area.bottom();
}

// How far a shadow from `p` must reach to leave `area`.
float farFrom(Vec2 p, const Rect& area) {
    const float dx = std::max(std::fabs(p.x - area.x), std::fabs(p.x - area.right()));
    const float dy = std::max(std::fabs(p.y - area.y), std::fabs(p.y - area.bottom()));
    return std::sqrt(dx * dx + dy * dy) + 2.0f;
}

// A fan of soft triangles from `apex`: from the direction at `from` (radians,
// all in shadow) to `to` (none), `reach` long, in pieces small enough that
// the darkness follows the angle.
void softFan(Vec2 apex, float from, float to, float reach, Color dark, const Rect& area,
             std::vector<GeometryVertex>& out) {
    const float sweep = to - from;
    if (std::fabs(sweep) < 1e-5f || reach <= 0.0f) return;
    constexpr float kPiece = 12.0f * kPi / 180.0f;
    const int pieces = std::max(1, static_cast<int>(std::ceil(std::fabs(sweep) / kPiece)));
    const float step = sweep / static_cast<float>(pieces);
    const float far = reach / std::cos(std::fabs(step) * 0.5f);
    for (int j = 0; j < pieces; ++j) {
        const float t0 = static_cast<float>(j) / static_cast<float>(pieces);
        const float t1 = static_cast<float>(j + 1) / static_cast<float>(pieces);
        Polygon tri(3);
        tri[0] = {apex, {0.0f, 0.0f}, dark};
        tri[1] = {apex + direction(from + step * static_cast<float>(j)) * far, {1.0f - t0, t0}, dark};
        tri[2] = {apex + direction(from + step * static_cast<float>(j + 1)) * far, {1.0f - t1, t1}, dark};
        if (reaches(tri, area)) emitInside(std::move(tri), area, out);
    }
}

// Where a chain of edges facing away from the light ends: the soft edge of
// its shadow there, and the part of its hard shadow that soft edge takes.
struct ChainEnd {
    Vec2 at{};
    Vec2 centre{};           // the hard shadow's side (from the light's middle)
    Vec2 inner{};            // the side of the part no light reaches
    Vec2 outer{};            // where the light is all seen again
    float shadowSide = 0.0f; // which side of `centre` the shadow is on (+1 or -1)
    bool soft = false;
};

ChainEnd chainEnd(const ShadowLight& light, Vec2 v, Vec2 neighbour) {
    ChainEnd end;
    end.at = v;
    end.centre = light.sun() ? light.direction : normalized(v - light.position);
    if (end.centre == Vec2{} || light.size <= 0.0f) return end;
    const float side = cross(end.centre, neighbour - v);
    if (std::fabs(side) < 1e-6f) return end;
    end.shadowSide = side > 0.0f ? 1.0f : -1.0f;
    const Vec2 perpendicular{-end.centre.y, end.centre.x};
    const Vec2 out = perpendicular * -end.shadowSide; // towards the light
    if (light.sun()) {
        const float spread = std::tan(std::min(light.size, 1.4f));
        end.inner = normalized(end.centre - out * spread);
        end.outer = normalized(end.centre + out * spread);
    } else {
        const float r = std::min(light.size, 0.9f * length(v - light.position));
        end.inner = normalized(v - (light.position + out * r));
        end.outer = normalized(v - (light.position - out * r));
    }
    // The inner side turns into the shadow; anything else (rounding at a
    // tiny distance) gets no soft edge.
    end.soft = end.inner != Vec2{} && end.outer != Vec2{} && end.shadowSide * cross(end.centre, end.inner) > 1e-7f;
    return end;
}

// The hard shadow piece `poly` without the wedge between `end.centre` and
// `end.inner` (which the soft edge darkens instead).
void withoutWedge(const Polygon& poly, const ChainEnd& end, std::vector<Polygon>& pieces) {
    const Vec2 v = end.at;
    const float s = end.shadowSide;
    Polygon lit = poly;
    keep(lit, [&](Vec2 p) { return -s * cross(end.centre, p - v); });
    Polygon beyond = poly;
    keep(beyond, [&](Vec2 p) { return s * cross(end.centre, p - v); });
    keep(beyond, [&](Vec2 p) { return s * cross(end.inner, p - v); });
    if (lit.size() >= 3) pieces.push_back(std::move(lit));
    if (beyond.size() >= 3) pieces.push_back(std::move(beyond));
}

void softEdge(const ChainEnd& end, float reach, Color dark, const Rect& area, std::vector<GeometryVertex>& out) {
    if (!end.soft) return;
    const float from = std::atan2(end.inner.y, end.inner.x);
    float sweep = std::atan2(end.outer.y, end.outer.x) - from;
    while (sweep > kPi)
        sweep -= 2.0f * kPi;
    while (sweep < -kPi)
        sweep += 2.0f * kPi;
    softFan(end.at, from, from + sweep, reach, dark, area, out);
}

} // namespace

float outlineArea(const Outline& outline) {
    double sum = 0.0;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const Vec2 a = outline[i];
        const Vec2 b = outline[(i + 1) % outline.size()];
        sum += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
    }
    return static_cast<float>(sum * 0.5);
}

void castShadow(const ShadowLight& light, const ShadowShape& shape, const Rect& area, ShadowTriangles& out) {
    if (shape.outlines == nullptr || shape.opacity <= 0.0f || area.empty()) return;
    // A coloured caster's corners and lists (ShadowTriangles).
    const bool tinted = shape.color.r != 0 || shape.color.g != 0 || shape.color.b != 0;
    const Color dark = tinted ? tintedShadowColor(shape.color, shape.opacity) : Color{0, 0, 0, alphaOf(shape.opacity)};
    std::vector<GeometryVertex>& solidOut = tinted ? out.tintedSolid : out.solid;
    std::vector<GeometryVertex>& softOut = tinted ? out.tintedSoft : out.soft;
    const auto rayOf = [&](Vec2 p) { return light.sun() ? light.direction : normalized(p - light.position); };
    const auto reachFrom = [&](Vec2 p) { return shape.length > 0.0f ? shape.length : farFrom(p, area); };
    std::vector<char> away;
    std::vector<Polygon> pieces;
    for (const Outline& outline : *shape.outlines) {
        const std::size_t n = outline.size();
        if (n < 3) continue;
        // Which edges face away from the light (the light is on their inside).
        away.assign(n, 0);
        bool any = false;
        bool all = true;
        for (std::size_t i = 0; i < n; ++i) {
            const Vec2 a = outline[i];
            const Vec2 b = outline[(i + 1) % n];
            const Vec2 e = b - a;
            const Vec2 outside{e.y, -e.x};
            const bool back = light.sun()
                                  ? dot(outside, light.direction) > 0.0f
                                  : dot(outside, light.position - a) < 0.0f && length(a - light.position) > 1e-3f &&
                                        length(b - light.position) > 1e-3f;
            away[i] = back ? 1 : 0;
            any = any || back;
            all = all && back;
        }
        if (!any) continue;
        // Chains of such edges, each from where the edges turn away to where they turn back.
        std::size_t first = 0;
        if (!all) {
            while (!(away[first] != 0 && away[(first + n - 1) % n] == 0))
                ++first;
        }
        std::size_t done = 0;
        std::size_t i = first;
        while (done < n) {
            if (away[i] == 0) {
                i = (i + 1) % n;
                ++done;
                continue;
            }
            std::size_t count = 0;
            while (count < n && away[(i + count) % n] != 0)
                ++count;
            const std::size_t last = (i + count - 1) % n;
            ChainEnd start;
            ChainEnd finish;
            if (!all) {
                start = chainEnd(light, outline[i], outline[(i + 1) % n]);
                finish = chainEnd(light, outline[(last + 1) % n], outline[last]);
            }
            for (std::size_t k = 0; k < count; ++k) {
                const std::size_t e = (i + k) % n;
                const Vec2 a = outline[e];
                const Vec2 b = outline[(e + 1) % n];
                // Both ends as far: the piece stays a convex shape.
                const float far = std::max(reachFrom(a), reachFrom(b));
                Polygon quad(4);
                quad[0] = {a, {}, dark};
                quad[1] = {b, {}, dark};
                quad[2] = {b + rayOf(b) * far, {}, dark};
                quad[3] = {a + rayOf(a) * far, {}, dark};
                if (!reaches(quad, area)) continue;
                pieces.clear();
                pieces.push_back(std::move(quad));
                for (const ChainEnd* end : {&start, &finish}) {
                    if (!end->soft) continue;
                    std::vector<Polygon> next;
                    for (const Polygon& piece : pieces)
                        withoutWedge(piece, *end, next);
                    pieces = std::move(next);
                }
                for (Polygon& piece : pieces)
                    emitInside(std::move(piece), area, solidOut);
            }
            softEdge(start, reachFrom(start.at), dark, area, softOut);
            softEdge(finish, reachFrom(finish.at), dark, area, softOut);
            i = (i + count) % n;
            done += count;
        }
    }
}

void coneShadow(Vec2 position, float directionDegrees, float coneDegrees, float softness, const Rect& area,
                ShadowTriangles& out) {
    if (coneDegrees >= 360.0f || area.empty()) return;
    const Color dark{0, 0, 0, 255};
    const float half = std::max(coneDegrees, 0.0f) * 0.5f * kPi / 180.0f;
    const float middle = directionDegrees * kPi / 180.0f;
    const float reach = farFrom(position, area);
    // The dark part, all round behind the light.
    const float sweep = 2.0f * kPi - 2.0f * half;
    constexpr float kPiece = 30.0f * kPi / 180.0f;
    const int pieces = std::max(1, static_cast<int>(std::ceil(sweep / kPiece)));
    const float step = sweep / static_cast<float>(pieces);
    const float far = reach / std::cos(step * 0.5f);
    for (int j = 0; j < pieces; ++j) {
        Polygon tri(3);
        tri[0] = {position, {}, dark};
        tri[1] = {position + direction(middle + half + step * static_cast<float>(j)) * far, {}, dark};
        tri[2] = {position + direction(middle + half + step * static_cast<float>(j + 1)) * far, {}, dark};
        if (reaches(tri, area)) emitInside(std::move(tri), area, out.solid);
    }
    // Its sides, fading from dark at the cone's edge to light inside it.
    const float soft = std::clamp(softness, 0.0f, 1.0f) * half;
    if (soft > 0.0f) {
        softFan(position, middle + half, middle + half - soft, reach, dark, area, out.soft);
        softFan(position, middle - half, middle - half + soft, reach, dark, area, out.soft);
    }
}

void fillOutline(const Outline& outline, float opacity, const Rect& area, ShadowTriangles& out) {
    if (outline.size() < 3 || opacity <= 0.0f) return;
    const Color dark{0, 0, 0, alphaOf(opacity)};
    Polygon poly;
    poly.reserve(outline.size());
    for (const Vec2 p : outline)
        poly.push_back({p, {}, dark});
    emitInside(std::move(poly), area, out.solid);
}

assets::Image lightPicture(float softness, int steps) {
    constexpr int kSize = kLightPictureSize;
    const float soft = std::clamp(softness, 0.0f, 1.0f);
    assets::Image image;
    image.width = kSize;
    image.height = kSize;
    image.pixels.resize(static_cast<std::size_t>(kSize * kSize * 4));
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            // The renderers' own light picture's arithmetic (SdlRenderer2D::beginLights).
            const float dx = (static_cast<float>(x) + 0.5f) / (kSize * 0.5f) - 1.0f;
            const float dy = (static_cast<float>(y) + 0.5f) / (kSize * 0.5f) - 1.0f;
            const float d = std::min(1.0f, std::sqrt(dx * dx + dy * dy));
            float v = 0.0f;
            if (soft >= 1.0f) {
                v = (1.0f - d) * (1.0f - d) * (1.0f + 2.0f * d); // smooth to the edge
            } else if (d < 1.0f - soft) {
                v = 1.0f;
            } else if (soft > 0.0f) {
                const float t = (d - (1.0f - soft)) / soft;
                v = (1.0f - t) * (1.0f - t) * (1.0f + 2.0f * t);
            } else {
                v = d < 1.0f ? 1.0f : 0.0f;
            }
            if (steps > 0 && v > 0.0f) {
                const auto n = static_cast<float>(std::min(steps, 64));
                v = std::ceil(v * n - 1e-4f) / n;
            }
            const auto b = static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
            std::uint8_t* p = &image.pixels[static_cast<std::size_t>((y * kSize + x) * 4)];
            p[0] = b;
            p[1] = b;
            p[2] = b;
            p[3] = 255;
        }
    }
    return image;
}

assets::Image penumbraPicture() {
    constexpr int kSize = kPenumbraSize;
    assets::Image image;
    image.width = kSize;
    image.height = kSize;
    image.pixels.resize(static_cast<std::size_t>(kSize * kSize * 4));
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / kSize;
            const float v = (static_cast<float>(y) + 0.5f) / kSize;
            // Along lines from the point (0, 0), v / (u + v) stays the same:
            // 0 on the side in shadow, 1 on the side in light.
            const float t = v / (u + v);
            const float lit = t * t * (3.0f - 2.0f * t);
            std::uint8_t* p = &image.pixels[static_cast<std::size_t>((y * kSize + x) * 4)];
            p[0] = 0;
            p[1] = 0;
            p[2] = 0;
            p[3] = static_cast<std::uint8_t>(std::lround((1.0f - lit) * 255.0f));
        }
    }
    return image;
}

assets::Image tintedPenumbraPicture() {
    assets::Image image = penumbraPicture();
    for (std::size_t i = 0; i + 3 < image.pixels.size(); i += 4) {
        const std::uint8_t a = image.pixels[i + 3];
        image.pixels[i] = a;
        image.pixels[i + 1] = a;
        image.pixels[i + 2] = a;
    }
    return image;
}

Color tintedShadowColor(Color color, float opacity) {
    // The multiply blend mode keeps (1 - alpha) of what is there and adds
    // colour * what is there: (opacity * colour, opacity) leaves light times
    // mix(white, colour, opacity), the colour the glass lets through.
    const float o = std::clamp(opacity, 0.0f, 1.0f);
    const auto part = [o](std::uint8_t c) { return static_cast<std::uint8_t>(std::lround(o * static_cast<float>(c))); };
    return {part(color.r), part(color.g), part(color.b), alphaOf(o)};
}

namespace {

// Points between two far-apart ones left out where they are within
// `tolerance` of the straight line between those (Douglas-Peucker).
void simplify(const Outline& in, std::size_t from, std::size_t to, float tolerance, std::vector<char>& keepPoint) {
    if (to <= from + 1) return;
    const Vec2 a = in[from];
    const Vec2 b = in[to % in.size()];
    const Vec2 ab = b - a;
    const float len = length(ab);
    float worst = -1.0f;
    std::size_t at = from;
    for (std::size_t i = from + 1; i < to; ++i) {
        const Vec2 p = in[i];
        const float d = len > 0.0f ? std::fabs(cross(ab, p - a)) / len : length(p - a);
        if (d > worst) {
            worst = d;
            at = i;
        }
    }
    if (worst > tolerance) {
        keepPoint[at] = 1;
        simplify(in, from, at, tolerance, keepPoint);
        simplify(in, at, to, tolerance, keepPoint);
    }
}

Outline simplified(const Outline& in, float tolerance) {
    if (in.size() <= 4 || tolerance <= 0.0f) return in;
    // From the first point to the one furthest from it, and on round back.
    std::size_t far = 0;
    float best = -1.0f;
    for (std::size_t i = 1; i < in.size(); ++i) {
        const float d = length(in[i] - in[0]);
        if (d > best) {
            best = d;
            far = i;
        }
    }
    std::vector<char> keepPoint(in.size(), 0);
    keepPoint[0] = 1;
    keepPoint[far] = 1;
    simplify(in, 0, far, tolerance, keepPoint);
    simplify(in, far, in.size(), tolerance, keepPoint);
    Outline out;
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (keepPoint[i] != 0) out.push_back(in[i]);
    }
    return out.size() >= 3 ? out : in;
}

} // namespace

std::vector<Outline> cellOutlines(int width, int height, const std::vector<std::uint8_t>& cells) {
    std::vector<Outline> loops;
    if (width <= 0 || height <= 0 ||
        cells.size() < static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) {
        return loops;
    }
    const auto solid = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < width && y < height &&
               cells[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] != 0;
    };
    // Every edge between a solid cell and an empty one, going with the solid
    // cell on its right (so outlines go round clockwise on the screen).
    struct Edge {
        int x0, y0, x1, y1;
        bool used = false;
    };
    std::vector<Edge> edges;
    const auto corner = [&](int x, int y) {
        return static_cast<std::int64_t>(y) * static_cast<std::int64_t>(width + 1) + x;
    };
    std::unordered_map<std::int64_t, std::vector<std::size_t>> from; // edges leaving each corner
    const auto add = [&](int x0, int y0, int x1, int y1) {
        from[corner(x0, y0)].push_back(edges.size());
        edges.push_back({x0, y0, x1, y1});
    };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (!solid(x, y)) continue;
            if (!solid(x, y - 1)) add(x, y, x + 1, y);
            if (!solid(x + 1, y)) add(x + 1, y, x + 1, y + 1);
            if (!solid(x, y + 1)) add(x + 1, y + 1, x, y + 1);
            if (!solid(x - 1, y)) add(x, y + 1, x, y);
        }
    }
    for (std::size_t s = 0; s < edges.size(); ++s) {
        if (edges[s].used) continue;
        Outline loop;
        std::size_t e = s;
        while (!edges[e].used) {
            Edge& edge = edges[e];
            edge.used = true;
            loop.push_back({static_cast<float>(edge.x0), static_cast<float>(edge.y0)});
            const auto& next = from[corner(edge.x1, edge.y1)];
            const int dx = edge.x1 - edge.x0;
            const int dy = edge.y1 - edge.y0;
            // Where two solid cells meet only at a corner, turn right: each stays an outline of its own.
            std::size_t pick = e;
            bool found = false;
            for (const std::size_t candidate : next) {
                if (edges[candidate].used) continue;
                const int ndx = edges[candidate].x1 - edges[candidate].x0;
                const int ndy = edges[candidate].y1 - edges[candidate].y0;
                const bool right = ndx == -dy && ndy == dx;
                if (!found || right) {
                    pick = candidate;
                    found = true;
                    if (right) break;
                }
            }
            if (!found) break;
            e = pick;
        }
        // Straight runs as one edge.
        Outline joined;
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Vec2 prev = loop[(i + loop.size() - 1) % loop.size()];
            const Vec2 here = loop[i];
            const Vec2 next = loop[(i + 1) % loop.size()];
            if (std::fabs(cross(here - prev, next - here)) > 0.0f) joined.push_back(here);
        }
        if (joined.size() >= 3) loops.push_back(std::move(joined));
    }
    return loops;
}

std::vector<Outline> pictureOutlines(const assets::Image& image, const Rect& frame, float tolerance, int maxPoints) {
    std::vector<Outline> result;
    if (image.width <= 0 || image.height <= 0) return result;
    const Rect f =
        frame.empty() ? Rect{0.0f, 0.0f, static_cast<float>(image.width), static_cast<float>(image.height)} : frame;
    const int x0 = std::clamp(static_cast<int>(std::floor(f.x)), 0, image.width);
    const int y0 = std::clamp(static_cast<int>(std::floor(f.y)), 0, image.height);
    const int x1 = std::clamp(static_cast<int>(std::ceil(f.right())), 0, image.width);
    const int y1 = std::clamp(static_cast<int>(std::ceil(f.bottom())), 0, image.height);
    if (x1 <= x0 || y1 <= y0) return result;
    // Large pictures are looked at in blocks: an outline needs no more than
    // about 256 cells across.
    const int stride = std::max(1, (std::max(x1 - x0, y1 - y0) + 255) / 256);
    const int w = (x1 - x0 + stride - 1) / stride;
    const int h = (y1 - y0 + stride - 1) / stride;
    std::vector<std::uint8_t> cells(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
    for (int cy = 0; cy < h; ++cy) {
        for (int cx = 0; cx < w; ++cx) {
            // A block is solid when its middle pixel is.
            const int px = std::min(x1 - 1, x0 + cx * stride + stride / 2);
            const int py = std::min(y1 - 1, y0 + cy * stride + stride / 2);
            const std::uint8_t alpha =
                image.pixels[(static_cast<std::size_t>(py) * static_cast<std::size_t>(image.width) +
                              static_cast<std::size_t>(px)) *
                                 4 +
                             3];
            cells[static_cast<std::size_t>(cy) * static_cast<std::size_t>(w) + static_cast<std::size_t>(cx)] =
                alpha >= 128 ? 1 : 0;
        }
    }
    std::vector<Outline> loops = cellOutlines(w, h, cells);
    std::erase_if(loops, [](const Outline& o) { return std::fabs(outlineArea(o)) < 3.0f; });
    std::stable_sort(loops.begin(), loops.end(), [](const Outline& a, const Outline& b) {
        return std::fabs(outlineArea(a)) > std::fabs(outlineArea(b));
    });
    // In 0 to 1 across the frame (the frame's own size, which may not be whole pixels).
    const float sx = static_cast<float>(stride) / f.w;
    const float sy = static_cast<float>(stride) / f.h;
    const float ox = (static_cast<float>(x0) - f.x) / f.w;
    const float oy = (static_cast<float>(y0) - f.y) / f.h;
    int points = 0;
    for (const Outline& loop : loops) {
        // Smoother until it fits (or is as simple as it gets).
        float t = tolerance;
        Outline simple = simplified(loop, t);
        while (points + static_cast<int>(simple.size()) > maxPoints && simple.size() > 4 && t < 64.0f) {
            t *= 2.0f;
            simple = simplified(loop, t);
        }
        if (points + static_cast<int>(simple.size()) > maxPoints) break;
        points += static_cast<int>(simple.size());
        for (Vec2& p : simple)
            p = {ox + p.x * sx, oy + p.y * sy};
        result.push_back(std::move(simple));
    }
    return result;
}

} // namespace px::render

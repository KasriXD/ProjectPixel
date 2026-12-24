#include "px/physics/Shapes.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace px::physics {

namespace {

// Inside, everything is worked out in doubles: the difference of two float
// positions is exact in them, so shapes far from (0, 0) lose nothing.
struct D2 {
    double x = 0.0;
    double y = 0.0;

    D2() = default;
    D2(double x_, double y_) : x(x_), y(y_) {}
    explicit D2(Vec2 v) : x(static_cast<double>(v.x)), y(static_cast<double>(v.y)) {}

    D2 operator+(D2 o) const { return {x + o.x, y + o.y}; }
    D2 operator-(D2 o) const { return {x - o.x, y - o.y}; }
    D2 operator-() const { return {0.0 - x, 0.0 - y}; }
    D2 operator*(double s) const { return {x * s, y * s}; }
    [[nodiscard]] Vec2 toVec2() const { return {static_cast<float>(x), static_cast<float>(y)}; }
};

double dot(D2 a, D2 b) { return a.x * b.x + a.y * b.y; }
double cross(D2 a, D2 b) { return a.x * b.y - a.y * b.x; }
double lengthOf(D2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

constexpr double kInf = std::numeric_limits<double>::infinity();

// One side of a convex outline: from `from` along `along` for `length`, facing `out`.
struct Side {
    D2 from;
    D2 along;
    D2 out;
    double length = 0.0;
};

// A convex outline with up to twice the corners of a Convex, its sides worked out.
struct Outline {
    std::array<D2, 2 * kMaxCorners> points{};
    int count = 0;
    std::array<Side, 2 * kMaxCorners> sides{};
    int sideCount = 0;

    void add(D2 p) { points[static_cast<std::size_t>(count++)] = p; }

    void findSides() {
        sideCount = 0;
        if (count < 2) return;
        for (int i = 0; i < count; ++i) {
            const D2 a = points[static_cast<std::size_t>(i)];
            const D2 b = points[static_cast<std::size_t>((i + 1) % count)];
            const D2 d = b - a;
            const double length = lengthOf(d);
            if (length < 1.0e-7) continue; // two corners in one place
            const D2 along = d * (1.0 / length);
            sides[static_cast<std::size_t>(sideCount++)] = Side{a, along, {along.y, 0.0 - along.x}, length};
        }
    }
    [[nodiscard]] std::span<const Side> allSides() const { return {sides.data(), static_cast<std::size_t>(sideCount)}; }
    [[nodiscard]] std::span<const D2> allPoints() const { return {points.data(), static_cast<std::size_t>(count)}; }
};

// The first corner going round from the smallest angle: the smallest y, then x.
int firstCorner(std::span<const D2> points) {
    int best = 0;
    for (int i = 1; i < static_cast<int>(points.size()); ++i) {
        const D2 a = points[static_cast<std::size_t>(i)];
        const D2 b = points[static_cast<std::size_t>(best)];
        if (a.y < b.y || (a.y == b.y && a.x < b.x)) best = i;
    }
    return best;
}

// The steps `mover` cannot take without overlapping `solid` (their Minkowski
// difference): moved by d, the two overlap exactly when d is inside it.
Outline difference(const Convex& mover, const Convex& solid) {
    std::array<D2, kMaxCorners> p{};
    std::array<D2, kMaxCorners> q{};
    // The corners, each place once (`sign` -1: turned round to the other side of (0, 0)).
    const auto corners = [](const Convex& shape, std::array<D2, kMaxCorners>& to, double sign) {
        int count = 0;
        for (const Vec2 v : shape.corners()) {
            const D2 c = D2(v) * sign;
            const auto same = [&](int i) {
                return to[static_cast<std::size_t>(i)].x == c.x && to[static_cast<std::size_t>(i)].y == c.y;
            };
            if (count > 0 && (same(count - 1) || same(0))) continue;
            to[static_cast<std::size_t>(count++)] = c;
        }
        return count;
    };
    const int n = corners(solid, p, 1.0);
    const int m = corners(mover, q, -1.0);
    Outline out;
    if (n <= 0 || m <= 0) return out;
    const int i0 = firstCorner({p.data(), static_cast<std::size_t>(n)});
    const int j0 = firstCorner({q.data(), static_cast<std::size_t>(m)});
    const auto P = [&](int i) { return p[static_cast<std::size_t>((i0 + i) % n)]; };
    const auto Q = [&](int j) { return q[static_cast<std::size_t>((j0 + j) % m)]; };
    // Both outlines' sides, taken in the order they turn: those going right or down first.
    const auto back = [](D2 e) { return !(e.y > 0.0 || (e.y == 0.0 && e.x > 0.0)); };
    const int sidesP = n > 1 ? n : 0;
    const int sidesQ = m > 1 ? m : 0;
    if (sidesP == 0 && sidesQ == 0) {
        out.add(P(0) + Q(0));
        return out;
    }
    int i = 0;
    int j = 0;
    while (i < sidesP || j < sidesQ) {
        out.add(P(i) + Q(j));
        if (i >= sidesP) {
            ++j;
        } else if (j >= sidesQ) {
            ++i;
        } else {
            const D2 e = P(i + 1) - P(i);
            const D2 f = Q(j + 1) - Q(j);
            const double c = back(e) == back(f) ? cross(e, f) : (back(f) ? 1.0 : -1.0);
            if (c >= 0.0) ++i;
            if (c <= 0.0) ++j;
        }
    }
    out.findSides();
    return out;
}

Outline outlineOf(const Convex& shape, D2 origin) {
    Outline out;
    for (const Vec2 p : shape.corners())
        out.add(D2(p) - origin);
    out.findSides();
    return out;
}

struct Nearest {
    double distance = 0.0; // negative: how deep inside
    D2 normal{0.0, -1.0};  // from the outline to (0, 0)
};

// From (0, 0) to the outline grown by `radius`.
Nearest nearestTo(const Outline& o, double radius) {
    Nearest out;
    if (o.count == 0) return {kInf, {0.0, -1.0}};
    if (o.count >= 3 && o.sideCount >= 3) {
        double most = -kInf;
        D2 normal;
        for (const Side& s : o.allSides()) {
            const double d = 0.0 - dot(s.out, s.from);
            if (d > most) {
                most = d;
                normal = s.out;
            }
        }
        // (On its edge counts, also when a corner meets a corner and rounding says "outside".)
        if (most <= 1.0e-9) return {most - radius, normal};
    }
    double best = kInf;
    for (const D2 p : o.allPoints()) {
        const double d = lengthOf(p);
        if (d < best) {
            best = d;
            out.normal = d > 1.0e-9 ? p * (-1.0 / d) : D2{0.0, -1.0};
        }
    }
    for (const Side& s : o.allSides()) {
        const double above = 0.0 - dot(s.out, s.from);
        const double u = 0.0 - dot(s.from, s.along);
        if (above < 0.0 || u <= 0.0 || u >= s.length || above > best) continue;
        best = above;
        out.normal = s.out;
    }
    out.distance = best - radius;
    return out;
}

struct Entry {
    double t = 0.0;
    D2 normal;
};

// Where the way from (0, 0) by `d` enters the outline grown by `radius`
// (negative: shrunk). (0, 0) is outside it.
std::optional<Entry> enter(const Outline& o, double radius, D2 d) {
    if (radius <= 0.0) {
        if (o.sideCount < 3) return std::nullopt; // nothing has an inside
        double in = -kInf;
        double out = kInf;
        D2 normal;
        for (const Side& s : o.allSides()) {
            const double start = 0.0 - dot(s.out, s.from) - radius; // above this side
            const double rate = dot(s.out, d);
            if (rate < 0.0) {
                const double t = start / (0.0 - rate);
                if (t > in) {
                    in = t;
                    normal = s.out;
                }
            } else if (rate > 0.0) {
                out = std::min(out, (0.0 - start) / rate);
            } else if (start > 0.0) {
                return std::nullopt;
            }
        }
        if (!(in < out) || in > 1.0 || out <= 0.0 || in == -kInf) return std::nullopt;
        return Entry{std::max(in, 0.0), normal};
    }
    std::optional<Entry> best;
    const auto consider = [&](double t, D2 normal) {
        if (t <= 1.0 && t >= 0.0 && (!best || t < best->t)) best = Entry{t, normal};
    };
    for (const Side& s : o.allSides()) {
        const double rate = dot(s.out, d);
        if (rate >= 0.0) continue;
        const double start = 0.0 - dot(s.out, s.from) - radius;
        if (start < -1.0e-9) continue; // behind this side already
        const double t = std::max(start, 0.0) / (0.0 - rate);
        const double u = dot(d * t - s.from, s.along);
        if (u >= 0.0 && u <= s.length) consider(t, s.out);
    }
    const double dd = dot(d, d);
    if (dd > 0.0) {
        for (const D2 p : o.allPoints()) {
            const double b = dot(d, p);
            if (b <= 0.0) continue; // moving away from this corner
            const double c = std::max(dot(p, p) - radius * radius, 0.0);
            const double disc = b * b - dd * c;
            if (disc < 0.0) continue;
            const double t = c / (b + std::sqrt(disc)); // the smaller root, without cancelling
            const D2 n = d * t - p;
            const double len = lengthOf(n);
            consider(t, len > 0.0 ? n * (1.0 / len) : D2{0.0, -1.0});
        }
    }
    return best;
}

} // namespace

bool Convex::operator==(const Convex& o) const {
    return count == o.count && radius == o.radius &&
           std::equal(points.begin(), points.begin() + count, o.points.begin());
}

Convex boxShape(const Rect& box) {
    Convex c;
    c.count = 4;
    c.points[0] = {box.left(), box.top()};
    c.points[1] = {box.right(), box.top()};
    c.points[2] = {box.right(), box.bottom()};
    c.points[3] = {box.left(), box.bottom()};
    return c;
}

Convex boxShape(Vec2 centre, Vec2 size, Turn turn) {
    const Vec2 half = size * 0.5f;
    Convex c;
    c.count = 4;
    c.points[0] = centre + turn.apply({-half.x, -half.y});
    c.points[1] = centre + turn.apply({half.x, -half.y});
    c.points[2] = centre + turn.apply({half.x, half.y});
    c.points[3] = centre + turn.apply({-half.x, half.y});
    return c;
}

Convex circleShape(Vec2 centre, float radius) {
    Convex c;
    c.count = 1;
    c.points[0] = centre;
    c.radius = radius;
    return c;
}

Convex capsuleShape(Vec2 centre, Vec2 size, Turn turn) {
    const float radius = std::min(size.x, size.y) * 0.5f;
    const Vec2 half{size.x * 0.5f - radius, size.y * 0.5f - radius};
    if (half.x + half.y < 0.01f) return circleShape(centre, radius);
    Convex c;
    c.count = 2;
    c.points[0] = centre - turn.apply(half);
    c.points[1] = centre + turn.apply(half);
    c.radius = radius;
    return c;
}

Convex movedBy(const Convex& shape, Vec2 delta) {
    Convex out = shape;
    for (int i = 0; i < out.count; ++i)
        out.points[static_cast<std::size_t>(i)] += delta;
    return out;
}

Convex placedAt(const Convex& shape, Vec2 position, Turn turn) {
    Convex out = shape;
    for (int i = 0; i < out.count; ++i) {
        Vec2& p = out.points[static_cast<std::size_t>(i)];
        p = position + turn.apply(p);
    }
    return out;
}

Rect boundsOf(const Convex& shape) {
    if (shape.count == 0) return {};
    Vec2 lo = shape.points[0];
    Vec2 hi = lo;
    for (const Vec2 p : shape.corners()) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
    }
    const float r = shape.radius;
    return {lo.x - r, lo.y - r, hi.x - lo.x + 2.0f * r, hi.y - lo.y + 2.0f * r};
}

std::optional<Rect> uprightBox(const Convex& shape) {
    if (shape.count != 4 || shape.radius != 0.0f) return std::nullopt;
    const auto& p = shape.points;
    const bool flat = p[0].y == p[1].y && p[1].x == p[2].x && p[2].y == p[3].y && p[3].x == p[0].x;
    const bool onEnd = p[0].x == p[1].x && p[1].y == p[2].y && p[2].x == p[3].x && p[3].y == p[0].y;
    if (!flat && !onEnd) return std::nullopt;
    return boundsOf(shape);
}

bool containsPoint(const Convex& shape, Vec2 point) {
    return nearestTo(outlineOf(shape, D2(point)), static_cast<double>(shape.radius)).distance <= 0.0;
}

Vec2 middleOf(const Convex& shape) {
    if (shape.count == 0) return {};
    D2 sum;
    for (const Vec2 p : shape.corners())
        sum = sum + D2(p);
    return (sum * (1.0 / shape.count)).toVec2();
}

Gap gapBetween(const Convex& a, const Convex& b) {
    const double radius = static_cast<double>(a.radius) + static_cast<double>(b.radius);
    const Nearest n = nearestTo(difference(a, b), radius);
    return {static_cast<float>(n.distance), n.normal.toVec2()};
}

bool overlaps(const Convex& a, const Convex& b) { return gapBetween(a, b).distance < -1.0e-4f; }

std::optional<Touch> sweep(const Convex& mover, Vec2 delta, const Convex& solid, float skin) {
    const D2 d(delta);
    const double way = lengthOf(d);
    if (!(way > 0.0)) return std::nullopt;
    const Outline o = difference(mover, solid);
    const double radius = static_cast<double>(mover.radius) + static_cast<double>(solid.radius);
    const Nearest now = nearestTo(o, radius);
    if (now.distance < -static_cast<double>(skin)) {
        const double in = 0.0 - dot(d, now.normal); // how far this goes towards it
        // Inside already: out and along are free. "Along" leaves room for a
        // direction rounded a little inwards.
        if (in <= way * 1.0e-3) return std::nullopt;
        return Touch{0.0f, now.normal.toVec2()};
    }
    const auto deep = enter(o, radius - static_cast<double>(skin), d);
    if (!deep) return std::nullopt; // goes away from it or only brushes past it
    if (now.distance <= 0.0) {
        // Touching already. Corner to corner more than one side is as near: the
        // one it goes in by is the one that stops it.
        const bool round = radius > 0.0 && dot(d, now.normal) < 0.0;
        return Touch{0.0f, (round ? now.normal : deep->normal).toVec2()};
    }
    const auto hit = enter(o, radius, d);
    const Entry& e = hit ? *hit : *deep;
    return Touch{static_cast<float>(e.t), e.normal.toVec2()};
}

std::optional<Touch> rayAgainst(Vec2 from, Vec2 delta, const Convex& shape) {
    const Outline o = outlineOf(shape, D2(from));
    const auto radius = static_cast<double>(shape.radius);
    if (nearestTo(o, radius).distance <= 0.0) return Touch{0.0f, {}};
    const auto hit = enter(o, radius, D2(delta));
    if (!hit) return std::nullopt;
    return Touch{static_cast<float>(hit->t), hit->normal.toVec2()};
}

Vec2 meetingPoint(const Convex& a, const Convex& b, Vec2 normal) {
    // The parts of each shape that face the other, as stretches along the touching line.
    const D2 n(normal);
    const D2 along{0.0 - n.y, n.x};
    constexpr double kFlat = 0.05;
    struct Stretch {
        double from = 0.0, to = 0.0, height = 0.0;
    };
    const auto facing = [&](const Convex& shape, double sign) {
        double most = -kInf;
        for (const Vec2 p : shape.corners())
            most = std::max(most, sign * dot(n, D2(p)));
        Stretch s{kInf, -kInf, sign * most + sign * static_cast<double>(shape.radius)};
        for (const Vec2 p : shape.corners()) {
            if (sign * dot(n, D2(p)) < most - kFlat) continue;
            s.from = std::min(s.from, dot(along, D2(p)));
            s.to = std::max(s.to, dot(along, D2(p)));
        }
        return s;
    };
    const Stretch s = facing(a, -1.0);
    const Stretch t = facing(b, 1.0);
    const double from = std::max(s.from, t.from);
    const double to = std::min(s.to, t.to);
    return (along * ((from + to) * 0.5) + n * t.height).toVec2();
}

// --- Polygons people draw --------------------------------------------------------------------

namespace {

double doubleArea(std::span<const Vec2> p) {
    double sum = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i)
        sum += cross(D2(p[i]), D2(p[(i + 1) % p.size()]));
    return sum;
}

// Distance of `p` from the segment a-b.
double fromSegment(D2 p, D2 a, D2 b) {
    const D2 d = b - a;
    const double dd = dot(d, d);
    const double u = dd > 0.0 ? std::clamp(dot(p - a, d) / dd, 0.0, 1.0) : 0.0;
    return lengthOf(p - (a + d * u));
}

bool sidesCross(D2 a, D2 b, D2 c, D2 d) {
    const double s1 = cross(b - a, c - a);
    const double s2 = cross(b - a, d - a);
    const double s3 = cross(d - c, a - c);
    const double s4 = cross(d - c, b - c);
    if (((s1 > 0.0) != (s2 > 0.0)) && ((s3 > 0.0) != (s4 > 0.0))) return true;
    // One's end on the other.
    constexpr double kTouch = 1.0e-3;
    return fromSegment(c, a, b) < kTouch || fromSegment(d, a, b) < kTouch || fromSegment(a, c, d) < kTouch ||
           fromSegment(b, c, d) < kTouch;
}

bool anySidesCross(std::span<const Vec2> p) {
    const std::size_t n = p.size();
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 2; j < n; ++j) {
            if (i == 0 && j == n - 1) continue; // neighbours
            if (sidesCross(D2(p[i]), D2(p[i + 1]), D2(p[j]), D2(p[(j + 1) % n]))) return true;
        }
    }
    return false;
}

// Without points in the same place as their neighbour or on the line between their neighbours.
std::vector<Vec2> cleaned(std::span<const Vec2> points) {
    constexpr double kSame = 1.0e-3;
    std::vector<Vec2> p(points.begin(), points.end());
    for (bool again = true; again && p.size() >= 3;) {
        again = false;
        for (std::size_t i = 0; i < p.size() && p.size() >= 3; ++i) {
            const D2 before(p[(i + p.size() - 1) % p.size()]);
            const D2 here(p[i]);
            const D2 after(p[(i + 1) % p.size()]);
            if (lengthOf(after - here) < kSame || fromSegment(here, before, after) < kSame) {
                p.erase(p.begin() + static_cast<std::ptrdiff_t>(i));
                again = true;
                break;
            }
        }
    }
    return p;
}

bool isConvexLoop(std::span<const Vec2> all, const std::vector<int>& loop) {
    const std::size_t n = loop.size();
    for (std::size_t i = 0; i < n; ++i) {
        const D2 a(all[static_cast<std::size_t>(loop[i])]);
        const D2 b(all[static_cast<std::size_t>(loop[(i + 1) % n])]);
        const D2 c(all[static_cast<std::size_t>(loop[(i + 2) % n])]);
        const D2 e = b - a;
        const D2 f = c - b;
        if (cross(e, f) < 1.0e-6 * lengthOf(e) * lengthOf(f)) return false;
    }
    return true;
}

Convex toConvex(std::span<const Vec2> all, const std::vector<int>& loop) {
    Convex c;
    c.count = static_cast<int>(loop.size());
    for (std::size_t i = 0; i < loop.size(); ++i)
        c.points[i] = all[static_cast<std::size_t>(loop[i])];
    return c;
}

// A convex outline as a fan of pieces that are not too big.
std::vector<Convex> fan(std::span<const Vec2> hull) {
    std::vector<Convex> out;
    for (std::size_t i = 1; i + 1 < hull.size(); i += kMaxCorners - 2) {
        Convex c;
        c.points[0] = hull[0];
        c.count = 1;
        for (std::size_t j = i; j < hull.size() && c.count < kMaxCorners; ++j) {
            c.points[static_cast<std::size_t>(c.count++)] = hull[j];
        }
        if (c.count >= 3) out.push_back(c);
    }
    return out;
}

// Triangles covering a simple polygon (its corners clockwise on the screen): ears
// cut off one by one. Empty: it could not be cut (rounding).
std::vector<std::vector<int>> triangles(std::span<const Vec2> p) {
    std::vector<int> left(p.size());
    for (std::size_t i = 0; i < p.size(); ++i)
        left[i] = static_cast<int>(i);
    std::vector<std::vector<int>> out;
    const auto at = [&](int i) { return D2(p[static_cast<std::size_t>(i)]); };
    while (left.size() > 3) {
        const std::size_t n = left.size();
        std::size_t best = n;
        double bestShape = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const int ia = left[(i + n - 1) % n];
            const int ib = left[i];
            const int ic = left[(i + 1) % n];
            const D2 a = at(ia);
            const D2 b = at(ib);
            const D2 c = at(ic);
            const double area = cross(b - a, c - b);
            if (area <= 1.0e-9) continue; // a corner that points inwards
            bool free = true;
            for (std::size_t k = 0; k < n && free; ++k) {
                const int id = left[k];
                if (id == ia || id == ib || id == ic) continue;
                const D2 q = at(id);
                free = cross(b - a, q - a) < 0.0 || cross(c - b, q - b) < 0.0 || cross(a - c, q - c) < 0.0;
            }
            if (!free) continue;
            // The fattest ear, so no needles are left over.
            const double ab = lengthOf(b - a);
            const double bc = lengthOf(c - b);
            const double ca = lengthOf(a - c);
            const double shape = area / std::max({ab * ab, bc * bc, ca * ca});
            if (shape > bestShape) {
                bestShape = shape;
                best = i;
            }
        }
        if (best == n) return {};
        out.push_back({left[(best + n - 1) % n], left[best], left[(best + 1) % n]});
        left.erase(left.begin() + static_cast<std::ptrdiff_t>(best));
    }
    out.push_back(left);
    return out;
}

// `a` and `b` as one, if they share a side and the whole is convex and not too big.
std::optional<std::vector<int>> joined(std::span<const Vec2> all, const std::vector<int>& a,
                                       const std::vector<int>& b) {
    if (a.size() + b.size() - 2 > static_cast<std::size_t>(kMaxCorners)) return std::nullopt;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const int from = a[i];
        const int to = a[(i + 1) % a.size()];
        for (std::size_t j = 0; j < b.size(); ++j) {
            if (b[j] != to || b[(j + 1) % b.size()] != from) continue;
            std::vector<int> loop;
            for (std::size_t k = 0; k < a.size(); ++k)
                loop.push_back(a[(i + 1 + k) % a.size()]); // to ... from
            for (std::size_t k = 0; k + 2 < b.size(); ++k)
                loop.push_back(b[(j + 2 + k) % b.size()]); // b's others
            if (isConvexLoop(all, loop)) return loop;
            return std::nullopt;
        }
    }
    return std::nullopt;
}

} // namespace

std::vector<Vec2> convexHull(std::span<const Vec2> points) {
    std::vector<Vec2> p(points.begin(), points.end());
    std::sort(p.begin(), p.end(), [](Vec2 a, Vec2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    p.erase(std::unique(p.begin(), p.end()), p.end());
    if (p.size() < 3) return {};
    std::vector<Vec2> hull(2 * p.size());
    std::size_t k = 0;
    const auto turnsBack = [&](Vec2 next) {
        return cross(D2(hull[k - 1]) - D2(hull[k - 2]), D2(next) - D2(hull[k - 1])) <= 1.0e-6;
    };
    for (const Vec2 q : p) {
        while (k >= 2 && turnsBack(q))
            --k;
        hull[k++] = q;
    }
    const std::size_t lower = k + 1;
    for (std::size_t i = p.size() - 1; i-- > 0;) {
        while (k >= lower && turnsBack(p[i]))
            --k;
        hull[k++] = p[i];
    }
    hull.resize(k - 1);
    if (hull.size() < 3) return {};
    return hull;
}

std::string polygonProblem(std::span<const Vec2> points) {
    if (points.size() < 3) return "a polygon needs at least 3 points";
    if (points.size() > kMaxPolygonPoints) return std::format("a polygon has at most {} points", kMaxPolygonPoints);
    for (const Vec2 p : points) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return "a point is not a number";
    }
    const std::vector<Vec2> p = cleaned(points);
    if (p.size() < 3 || convexHull(p).empty()) return "all its points are on one line";
    if (anySidesCross(p)) return "two of its sides cross or touch";
    return {};
}

std::vector<Convex> convexPieces(std::span<const Vec2> points) {
    std::vector<Vec2> p = cleaned(points.first(std::min(points.size(), kMaxPolygonPoints)));
    if (p.size() < 3) return {};
    if (anySidesCross(p)) {
        const std::vector<Vec2> hull = convexHull(p);
        return fan(hull);
    }
    const double area = doubleArea(p);
    if (std::abs(area) < 1.0e-3) return {};
    if (area < 0.0) std::reverse(p.begin(), p.end());
    std::vector<int> whole(p.size());
    for (std::size_t i = 0; i < p.size(); ++i)
        whole[i] = static_cast<int>(i);
    if (isConvexLoop(p, whole)) {
        if (p.size() <= static_cast<std::size_t>(kMaxCorners)) return {toConvex(p, whole)};
        return fan(p);
    }
    std::vector<std::vector<int>> pieces = triangles(p);
    if (pieces.empty()) return fan(convexHull(p));
    // Join pieces that are convex together: fewer, bigger ones.
    for (bool again = true; again;) {
        again = false;
        for (std::size_t i = 0; i < pieces.size() && !again; ++i) {
            for (std::size_t j = i + 1; j < pieces.size(); ++j) {
                if (auto loop = joined(p, pieces[i], pieces[j])) {
                    pieces[i] = std::move(*loop);
                    pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(j));
                    again = true;
                    break;
                }
            }
        }
    }
    std::vector<Convex> out;
    out.reserve(pieces.size());
    for (const auto& loop : pieces)
        out.push_back(toConvex(p, loop));
    return out;
}

std::vector<Vec2> simplified(std::span<const Vec2> outline, float tolerance, std::size_t most) {
    const std::vector<Vec2> all(outline.begin(), outline.end());
    std::vector<std::size_t> kept(all.size());
    for (std::size_t i = 0; i < all.size(); ++i)
        kept[i] = i;
    most = std::max<std::size_t>(most, 3);
    // How far the outline strays from the line when the kept point at `i` goes.
    const auto strayed = [&](std::size_t i) {
        const std::size_t from = kept[(i + kept.size() - 1) % kept.size()];
        const std::size_t to = kept[(i + 1) % kept.size()];
        double far = 0.0;
        for (std::size_t k = (from + 1) % all.size(); k != to; k = (k + 1) % all.size()) {
            far = std::max(far, fromSegment(D2(all[k]), D2(all[from]), D2(all[to])));
        }
        return far;
    };
    while (kept.size() > 3) {
        double least = kInf;
        std::size_t at = 0;
        for (std::size_t i = 0; i < kept.size(); ++i) {
            const double s = strayed(i);
            if (s < least) {
                least = s;
                at = i;
            }
        }
        if (least > static_cast<double>(tolerance) && kept.size() <= most) break;
        kept.erase(kept.begin() + static_cast<std::ptrdiff_t>(at));
    }
    std::vector<Vec2> out;
    out.reserve(kept.size());
    for (const std::size_t i : kept)
        out.push_back(all[i]);
    return out;
}

} // namespace px::physics

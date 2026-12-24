#include "px/core/Math.hpp"

namespace px {

namespace {

constexpr double kPi = 3.14159265358979323846;

// Sine and cosine for angles up to 45 degrees (radians in), as their power
// series: the terms left out are smaller than a double can hold.
double smallSin(double r) {
    const double q = r * r;
    double sum = -1.0 / 1307674368000.0; // 1/15!
    sum = sum * q + 1.0 / 6227020800.0;  // 1/13!
    sum = sum * q - 1.0 / 39916800.0;    // 1/11!
    sum = sum * q + 1.0 / 362880.0;      // 1/9!
    sum = sum * q - 1.0 / 5040.0;        // 1/7!
    sum = sum * q + 1.0 / 120.0;         // 1/5!
    sum = sum * q - 1.0 / 6.0;           // 1/3!
    return r + r * q * sum;
}

double smallCos(double r) {
    const double q = r * r;
    double sum = 1.0 / 20922789888000.0; // 1/16!
    sum = sum * q - 1.0 / 87178291200.0; // 1/14!
    sum = sum * q + 1.0 / 479001600.0;   // 1/12!
    sum = sum * q - 1.0 / 3628800.0;     // 1/10!
    sum = sum * q + 1.0 / 40320.0;       // 1/8!
    sum = sum * q - 1.0 / 720.0;         // 1/6!
    sum = sum * q + 1.0 / 24.0;          // 1/4!
    sum = sum * q - 1.0 / 2.0;           // 1/2!
    return 1.0 + q * sum;
}

// The angle whose tangent is t, for |t| up to tan(11.25 degrees), radians.
double smallAtan(double t) {
    const double q = t * t;
    double sum = 0.0;
    for (int n = 21; n >= 1; n -= 2)
        sum = ((n / 2) % 2 == 0 ? 1.0 : -1.0) / n + q * sum;
    return t * sum;
}

} // namespace

Turn turnOf(double degrees) {
    if (!std::isfinite(degrees)) return {};
    const double whole = std::fmod(degrees, 360.0); // exact
    const double quarter = std::floor(whole / 90.0 + 0.5);
    const double r = (whole - quarter * 90.0) * (kPi / 180.0);
    const double s = smallSin(r);
    const double c = smallCos(r);
    switch ((static_cast<int>(quarter) % 4 + 4) % 4) {
    case 0: return {static_cast<float>(c), static_cast<float>(s)};
    case 1: return {static_cast<float>(0.0 - s), static_cast<float>(c)};
    case 2: return {static_cast<float>(0.0 - c), static_cast<float>(0.0 - s)};
    default: return {static_cast<float>(s), static_cast<float>(0.0 - c)};
    }
}

float angleOf(double x, double y) {
    const double ax = std::abs(x);
    const double ay = std::abs(y);
    const double most = std::max(ax, ay);
    if (!(most > 0.0) || !std::isfinite(most)) return 0.0f;
    // An angle of 0 to 45 degrees between the longer axis and the direction,
    // first turned back by 22.5 degrees and then by 11.25 so the series is short.
    double t = std::min(ax, ay) / most;
    double degrees = 0.0;
    constexpr double kTan22 = 0.41421356237309504880; // tan(22.5 degrees)
    constexpr double kTan11 = 0.19891236737965800691; // tan(11.25 degrees)
    if (t == 0.0) {
        degrees = 0.0;
    } else if (t == 1.0) {
        degrees = 45.0;
    } else {
        if (t > kTan22) {
            t = (t - kTan22) / (1.0 + t * kTan22);
            degrees += 22.5;
        }
        if (t > kTan11) {
            t = (t - kTan11) / (1.0 + t * kTan11);
            degrees += 11.25;
        }
        degrees += smallAtan(t) * (180.0 / kPi);
    }
    if (ay > ax) degrees = 90.0 - degrees;
    if (x < 0.0) degrees = 180.0 - degrees;
    if (y < 0.0) degrees = -degrees;
    const auto out = static_cast<float>(degrees);
    return out <= -180.0f ? 180.0f : out;
}

float wrapAngle(float degrees) {
    if (!std::isfinite(degrees)) return 0.0f;
    if (degrees > -180.0f && degrees <= 180.0f) return degrees;
    const float d = std::fmod(degrees, 360.0f);
    if (d > 180.0f) return d - 360.0f;
    if (d <= -180.0f) return d + 360.0f;
    return d;
}

} // namespace px

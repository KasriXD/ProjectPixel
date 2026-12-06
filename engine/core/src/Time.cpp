#include "px/core/Time.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace px {

FixedStepClock::FixedStepClock(double stepSeconds, int maxStepsPerAdvance)
    : m_step(stepSeconds > 0.0 ? stepSeconds : 1.0 / 60.0), m_maxSteps(std::max(1, maxStepsPerAdvance)) {}

int FixedStepClock::advance(double elapsedSeconds) {
    if (elapsedSeconds > 0.0) {
        m_accumulator += elapsedSeconds;
    }
    int steps = 0;
    // A hair under a whole step counts (floating-point sums of 1/60 s
    // drift), so a frame of exactly one step always runs one tick.
    const double slack = m_step * 1e-6;
    while (m_accumulator + slack >= m_step && steps < m_maxSteps) {
        m_accumulator -= m_step;
        ++steps;
    }
    if (m_accumulator < 0.0) m_accumulator = 0.0;
    if (steps == m_maxSteps && m_accumulator >= m_step) {
        // Too far behind: drop the backlog rather than spiralling.
        m_accumulator = 0.0;
    }
    return steps;
}

double FramePacer::pace(double elapsed) {
    if (!(elapsed > 0.0)) return 0.0;
    if (elapsed > 0.25) {
        // A stall (loading, the app in the background): no smoothing.
        m_debt = 0.0;
        return elapsed;
    }
    constexpr double kTolerance = 0.0005;
    static constexpr std::array<double, 7> kCommon{60.0, 120.0, 90.0, 144.0, 30.0, 75.0, 50.0};
    double snapped = elapsed;
    bool found = false;
    const auto tryRate = [&](double hz) {
        for (int k = 1; k <= 4 && !found; ++k) {
            const double t = static_cast<double>(k) / hz;
            if (std::fabs(elapsed - t) < kTolerance) {
                snapped = t;
                found = true;
            }
        }
    };
    if (m_refresh > 0.0) tryRate(m_refresh);
    for (const double hz : kCommon) {
        if (!found) tryRate(hz);
    }
    m_debt += elapsed - snapped;
    // Hand back what snapping kept once it is worth a refresh's tolerance.
    if (std::fabs(m_debt) > kTolerance * 4.0) {
        snapped += m_debt;
        m_debt = 0.0;
    }
    return std::max(snapped, 0.0);
}

double FrameLimiter::wait(double now, double rate) {
    if (!(rate > 0.0)) {
        m_next = -1.0;
        return 0.0;
    }
    const double frame = 1.0 / rate;
    if (m_next < 0.0 || now - m_next > frame) {
        // First frame, or far behind (a slow frame): start the deadlines again from now.
        m_next = now + frame;
        return 0.0;
    }
    const double wait = std::max(0.0, m_next - now);
    m_next += frame;
    return wait;
}

void FrameStats::add(double workSeconds, bool drawn) {
    m_work.push_back(std::max(0.0, workSeconds));
    (drawn ? m_drawn : m_skipped) += 1;
}

FrameStats::Summary FrameStats::summary() const {
    Summary s;
    s.frames = static_cast<int>(m_work.size());
    s.drawn = m_drawn;
    s.skipped = m_skipped;
    if (m_work.empty()) return s;
    std::vector<double> sorted = m_work;
    std::sort(sorted.begin(), sorted.end());
    double total = 0.0;
    for (const double w : sorted) total += w;
    s.averageMs = total / static_cast<double>(sorted.size()) * 1000.0;
    const std::size_t at = std::min(sorted.size() - 1, static_cast<std::size_t>(std::ceil(0.95 * static_cast<double>(sorted.size()))) - 1);
    s.p95Ms = sorted[at] * 1000.0;
    s.worstMs = sorted.back() * 1000.0;
    return s;
}

void FrameStats::clear() {
    m_work.clear();
    m_drawn = 0;
    m_skipped = 0;
}

} // namespace px

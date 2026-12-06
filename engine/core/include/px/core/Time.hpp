#pragma once

#include <cstddef>
#include <vector>

namespace px {

// Converts variable real frame time into a whole number of fixed simulation
// steps. Gameplay always advances in fixed steps so that simulation is
// deterministic and identical on client and server.
class FixedStepClock {
public:
    // stepSeconds > 0. maxStepsPerAdvance bounds catch-up work after a stall;
    // time beyond that is dropped (the game slows down instead of freezing).
    explicit FixedStepClock(double stepSeconds, int maxStepsPerAdvance = 8);

    // Adds elapsed real time and returns how many fixed steps to run now.
    [[nodiscard]] int advance(double elapsedSeconds);

    // Fraction (0..1) of a step left in the accumulator, for render interpolation.
    [[nodiscard]] double alpha() const { return m_accumulator / m_step; }
    [[nodiscard]] double step() const { return m_step; }
    void reset() { m_accumulator = 0.0; }

private:
    double m_step;
    double m_accumulator = 0.0;
    int m_maxSteps;
};

// Smooths the time between frames for steady motion (docs/performance.md#frame-pacing).
// Timers wobble: on a 60 Hz screen frames come 16.4 or 17.0 ms apart, and
// a game ticking 60 times a second then runs 0 ticks one frame and 2 the
// next, which looks like stutter. Times within half a millisecond of a
// whole number of screen refreshes are snapped to it; what snapping took
// or gave is kept and handed back once it grows, so game time never drifts
// from real time.
class FramePacer {
public:
    // The screen's refresh rate (0: unknown; common rates are tried).
    void setRefreshRate(double hz) { m_refresh = hz > 0.0 ? hz : 0.0; }
    [[nodiscard]] double refreshRate() const { return m_refresh; }
    [[nodiscard]] double pace(double elapsedSeconds);
    void reset() { m_debt = 0.0; }

private:
    double m_refresh = 0.0;
    double m_debt = 0.0; // real time not yet handed out (or handed out early, < 0)
};

// Holds a loop to a frame rate with fixed deadlines (no drift from sleeping
// a little too long): wait() says how long to sleep before the next frame.
class FrameLimiter {
public:
    // `now` in seconds, `rate` frames per second (<= 0: no limit, 0 s).
    [[nodiscard]] double wait(double now, double rate);
    void reset() { m_next = -1.0; }

private:
    double m_next = -1.0;
};

// Frame times and drawn or skipped frames over a stretch of play, for the
// performance report (px-player --performance, docs/performance.md).
class FrameStats {
public:
    // `workSeconds`: the frame's own work (not the wait for the screen).
    void add(double workSeconds, bool drawn);
    struct Summary {
        int frames = 0;
        int drawn = 0;
        int skipped = 0;
        double averageMs = 0.0;
        double p95Ms = 0.0;
        double worstMs = 0.0;
    };
    [[nodiscard]] Summary summary() const;
    void clear();

private:
    std::vector<double> m_work;
    int m_drawn = 0;
    int m_skipped = 0;
};

} // namespace px

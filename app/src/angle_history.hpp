// Where the Control thread pointed the camera during the last ~0.6 s (D-050).
// One entry per 20 ms tick, in a fixed-size ring buffer: the oldest entry is overwritten,
// nothing is ever allocated, so it is safe inside the real-time loop.
//
// Why: a face offset describes the moment its frame was CAPTURED (~43 ms before Control
// uses it). To know how much of that offset the camera has already corrected since then,
// Control needs its own angles at the capture time.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

class AngleHistory {
public:
    static constexpr std::size_t kSize = 32;  // 32 ticks x 20 ms = 640 ms (latency is ~55 ms max)

    // Store the commanded angles of one tick (call once per tick, times increasing).
    void record(std::int64_t time_ns, double pan_deg, double tilt_deg) {
        entries_[next_] = Entry{time_ns, pan_deg, tilt_deg};
        next_ = (next_ + 1) % kSize;  // wrap around: overwrite the oldest
        if (count_ < kSize) {
            ++count_;
        }
    }

    // The angles that were commanded at time_ns: the newest entry recorded at or before it.
    // false if time_ns is older than everything stored (or nothing is stored yet).
    bool anglesAt(std::int64_t time_ns, double& pan_deg, double& tilt_deg) const {
        // Walk from the newest entry back in time.
        for (std::size_t age = 0; age < count_; ++age) {
            const Entry& entry = entries_[(next_ + kSize - 1 - age) % kSize];
            if (entry.time_ns <= time_ns) {
                pan_deg = entry.pan_deg;
                tilt_deg = entry.tilt_deg;
                return true;
            }
        }
        return false;
    }

private:
    struct Entry {
        std::int64_t time_ns = 0;
        double pan_deg = 0.0;
        double tilt_deg = 0.0;
    };

    std::array<Entry, kSize> entries_{};  // like a C array, but with a size the compiler knows
    std::size_t next_ = 0;                // where the next record() writes
    std::size_t count_ = 0;               // how many entries are valid (up to kSize)
};

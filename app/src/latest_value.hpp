// A "newest value only" hand-off slot between two threads (D-006, D-046).
//   Capture -> Vision: the newest camera frame
//   Vision  -> Control: the newest face offset
// The writer overwrites; the reader gets only the newest value. Old values are dropped,
// never queued. A sequence number tells the reader whether the value is new to it, so the
// same face offset is never corrected twice (D-007).
//
// A template: the compiler makes one version per type (LatestValue<Frame>,
// LatestValue<Target>, ...). Templates live completely in the header, because the compiler
// needs the code at the place where the type is chosen.
#pragma once

#include "pi_mutex.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>

template <typename T>
class LatestValue {
public:
    // Writer: overwrite the value and wake a waiting reader.
    void publish(const T& value) {
        {
            std::lock_guard<PiMutex> lock(mutex_);
            value_ = value;
            ++seq_;
        }  // unlock before notify: the woken reader can take the lock at once
        changed_.notify_all();
    }

    // Reader that may sleep (Vision): wait until a value newer than last_seq arrives.
    // true  -> out = the newest value, last_seq = its sequence number
    // false -> timeout, or close() was called (shutdown)
    bool waitNewer(std::uint64_t& last_seq, T& out, std::chrono::milliseconds timeout) {
        std::unique_lock<PiMutex> lock(mutex_);
        // wait_for unlocks while sleeping and checks the condition again after every
        // wake-up (wake-ups can be spurious, so the condition is what counts).
        changed_.wait_for(lock, timeout, [&] { return closed_ || seq_ > last_seq; });
        if (closed_ || seq_ <= last_seq) {
            return false;
        }
        out = value_;
        last_seq = seq_;
        return true;
    }

    // Reader that must not sleep (Control, every 20 ms tick): never waits for new data.
    // It locks only for the copy; with priority inheritance that wait is bounded.
    // true -> out / last_seq updated; false -> nothing new since last_seq.
    bool takeNewer(std::uint64_t& last_seq, T& out) {
        std::lock_guard<PiMutex> lock(mutex_);
        if (seq_ <= last_seq) {
            return false;
        }
        out = value_;
        last_seq = seq_;
        return true;
    }

    // Shutdown: wake every waiting reader; waitNewer returns false from now on.
    void close() {
        {
            std::lock_guard<PiMutex> lock(mutex_);
            closed_ = true;
        }
        changed_.notify_all();
    }

private:
    PiMutex mutex_;
    // condition_variable_any instead of condition_variable: the plain one only works with
    // std::mutex. Only waitNewer() sleeps on it; Control never does.
    std::condition_variable_any changed_;
    T value_{};
    std::uint64_t seq_ = 0;  // 0 = nothing published yet; readers start with last_seq = 0
    bool closed_ = false;
};

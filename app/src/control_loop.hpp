// The Control thread's loop (FR-12, D-007, D-047): every 20 ms, move the servos one
// rate-limited step toward the current target angles.
//
//   Vision ──[ControlCommand slot]──► Control ──► PWM (sysfs) ──► servos
//   Vision ◄──[ControlStatus slot]── Control      (timestamps, arrival; Vision logs, D-013)
//
// Runs with SCHED_FIFO. Inside the loop there is no blocking call except the planned
// sleep: no syslog(), no memory allocation, no file opening. The slots use a
// priority-inheritance mutex (D-046), so taking/publishing a value is bounded.
#pragma once

#include "control_command.hpp"
#include "controller.hpp"
#include "latest_value.hpp"
#include "pwm_channel.hpp"
#include "servo_mapping.hpp"

#include <atomic>
#include <cstdint>
#include <vector>

struct ControlLoopSettings {
    ServoCalibration pan;
    ServoCalibration tilt;
    ControlSettings control;
    int image_width = 640;
    int image_height = 480;
    int priority = 80;                     // SCHED_FIFO priority (D-047)
    std::int64_t period_ns = 20'000'000;   // 20 ms (FR-12)
};

// One sample per tick, for measuring FR-12 (control_test). Optional.
struct TickTiming {
    std::int64_t period_ns;     // time since the previous wake-up (ideal: 20 ms)
    std::int64_t wake_late_ns;  // how long after the planned moment we woke up
};

// Current CLOCK_MONOTONIC time in nanoseconds (the same clock as the V4L2 timestamps).
std::int64_t monotonicNowNs();

// mlockall(MCL_CURRENT | MCL_FUTURE): keep all of the program's memory in RAM, so a
// page fault can never stall the Control thread. Call once at startup, as root.
// Throws std::system_error if it fails (D-047: no silent fallback).
void lockAllMemory();

// Runs the loop in the calling thread until `running` becomes false.
// First switches the calling thread to SCHED_FIFO (throws std::system_error if that fails).
// Starts at 0 deg on both axes. If `timings` is given, one sample per tick is stored
// while there is reserved room (reserve() it beforehand: the loop never allocates).
void runControlLoop(const ControlLoopSettings& settings, PwmChannel& pan, PwmChannel& tilt,
                    LatestValue<ControlCommand>& commands, LatestValue<ControlStatus>& status,
                    const std::atomic<bool>& running, std::vector<TickTiming>* timings = nullptr);

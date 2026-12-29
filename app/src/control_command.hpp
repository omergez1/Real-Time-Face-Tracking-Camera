// The messages between Vision and Control (D-047, D-052). Plain structs, no hardware,
// so the state machine that produces them is unit-tested on the PC.
//
//   Vision ──[ControlCommand slot]──► Control      "track this offset" / "go to this angle"
//   Vision ◄──[ControlStatus slot]─── Control      timestamps, current angles, "arrived"
#pragma once

#include "controller.hpp"  // PixelOffset

#include <cstdint>

// One command; the newest one always wins (one slot, one sequence number, D-052).
struct ControlCommand {
    enum class Kind {
        Track,  // follow a face: P-control on the offset (Track state)
        GoTo,   // move to an absolute angle, no P-control (Search state)
    };
    Kind kind = Kind::Track;

    // Track: where the chosen face is, and when its frame was captured.
    // A measurement ("the face is here"), not a command: Control decides how far to move.
    PixelOffset offset;           // face centre minus image centre, in pixels
    std::int64_t capture_ns = 0;  // V4L2 capture time of that frame (CLOCK_MONOTONIC)

    // GoTo: the angles to move to, and a number Control echoes back when it arrives.
    double pan_deg = 0.0;
    double tilt_deg = 0.0;
    std::uint64_t goto_id = 0;
};

// Control -> Vision: timestamps for the timing log (FR-08, FR-11, FR-12) and arrival.
struct ControlStatus {
    std::int64_t command_ns = 0;           // when the newest Track target was first written
    std::int64_t based_on_capture_ns = 0;  // the capture time of that target's frame
    std::int64_t period_ns = 0;            // the last tick's real period (wake to wake)
    std::uint64_t overruns = 0;            // ticks missed so far
    std::uint64_t write_errors = 0;        // failed PWM writes so far

    double pan_deg = 0.0;                  // commanded angles now
    double tilt_deg = 0.0;
    std::uint64_t arrived_goto_id = 0;     // the last GoTo whose angles were reached (0 = none)
    std::int64_t arrived_ns = 0;           // when it was reached (FR-03: settle from here)
};

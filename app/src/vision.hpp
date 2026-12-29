// The Vision thread (D-006, D-048, D-052): newest frame -> YuNet -> state machine
// (Search / Detect / Track / Lost) -> command to Control -> timing line to syslog.
// Normal priority; it may block (waiting for frames, syslog), Control never waits for it.
#pragma once

#include "captured_frame.hpp"
#include "control_command.hpp"
#include "face_detector.hpp"
#include "latest_value.hpp"
#include "state_machine.hpp"

#include <atomic>
#include <cstdint>

struct VisionSettings {
    int first_frame_timeout_ms = 3000;  // the camera needs ~2 s after STREAMON (Stage 3)
    int frame_timeout_ms = 1000;        // later: no frame for 1 s = camera fault
};

// Runs until `running` is false or the frame slot is closed.
// Throws std::runtime_error if no frame arrives in time (camera fault).
void runVision(const VisionSettings& settings, FaceDetector& detector,
               StateMachine& state_machine, LatestValue<CapturedFrame>& frames,
               LatestValue<ControlCommand>& commands, LatestValue<ControlStatus>& status_slot,
               const std::atomic<bool>& running);

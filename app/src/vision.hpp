// The Vision thread (D-006, D-041, D-048): newest frame -> YuNet -> choose the target
// -> tell Control where the face is -> write the timing line to syslog.
// Normal priority; it may block (waiting for frames, syslog), Control never waits for it.
#pragma once

#include "captured_frame.hpp"
#include "control_loop.hpp"  // TrackTarget, ControlStatus
#include "face_detector.hpp"
#include "latest_value.hpp"

#include <atomic>
#include <cstdint>

struct VisionSettings {
    int image_width = 640;
    int image_height = 480;
    std::int64_t forget_target_after_ns = 2'000'000'000;  // 2 s without the target (FR-07, D-048)
    int first_frame_timeout_ms = 3000;  // the camera needs ~2 s after STREAMON (Stage 3)
    int frame_timeout_ms = 1000;        // later: no frame for 1 s = camera fault
};

// Runs until `running` is false or the frame slot is closed.
// Throws std::runtime_error if no frame arrives in time (camera fault).
void runVision(const VisionSettings& settings, FaceDetector& detector,
               LatestValue<CapturedFrame>& frames, LatestValue<TrackTarget>& targets,
               LatestValue<ControlStatus>& status_slot, const std::atomic<bool>& running);

#include "vision.hpp"

#include "controller.hpp"
#include "event_log.hpp"

#include <opencv2/imgproc.hpp>

#include <syslog.h>

#include <chrono>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

double nsToMs(std::int64_t ns) { return ns / 1e6; }

// "12.345" or "" (an empty CSV field) when there is no value.
std::string optionalMs(bool has_value, double ms) {
    if (!has_value) {
        return "";
    }
    char text[32];
    std::snprintf(text, sizeof(text), "%.3f", ms);
    return text;
}

// One CSV line per frame (FR-08) on local1 -> /var/log/timing.csv. Columns:
// frame_seq, capture_ms, detect_ms, faces, dx, dy,
// cmd_capture_ms, cmd_ms, latency_ms, period_ms, overruns, copy_ms, target_w, missed, state
// (target_w = the target's box width in px, missed = frames without it, D-051;
//  state = the state machine's state after this frame, D-052)
// The cmd_* columns come from Control's status: its newest command and the frame
// that command was based on (usually the previous frame, D-013).
void logTiming(const CapturedFrame& frame, double detect_ms, std::size_t face_count,
               const std::optional<PixelOffset>& offset, const ControlStatus& status,
               const std::optional<Face>& current, int frames_missed, const char* state) {
    const bool has_command = status.command_ns != 0;
    const std::string dx = offset ? optionalMs(true, offset->dx) : "";
    const std::string dy = offset ? optionalMs(true, offset->dy) : "";
    syslog(LOG_LOCAL1 | LOG_INFO, "%u,%.3f,%.3f,%zu,%s,%s,%s,%s,%s,%.3f,%llu,%.3f,%s,%d,%s",
           frame.sequence, nsToMs(frame.capture_ns), detect_ms, face_count, dx.c_str(),
           dy.c_str(),
           optionalMs(has_command, nsToMs(status.based_on_capture_ns)).c_str(),
           optionalMs(has_command, nsToMs(status.command_ns)).c_str(),
           optionalMs(has_command, nsToMs(status.command_ns - status.based_on_capture_ns)).c_str(),
           nsToMs(status.period_ns), static_cast<unsigned long long>(status.overruns),
           frame.copy_ms, optionalMs(current.has_value(), current ? current->width : 0.0).c_str(),
           frames_missed, state);
}

}  // namespace

void runVision(const VisionSettings& settings, FaceDetector& detector,
               StateMachine& state_machine, LatestValue<CapturedFrame>& frames,
               LatestValue<ControlCommand>& commands, LatestValue<ControlStatus>& status_slot,
               const std::atomic<bool>& running) {
    std::uint64_t frame_seq = 0;   // last frame taken from the slot
    std::uint64_t status_seq = 0;  // last status taken from the slot
    CapturedFrame frame;           // reused: its vector keeps its memory between frames
    ControlStatus status;          // Control's newest status (kept when nothing new)
    cv::Mat bgr;                   // reused too
    std::uint64_t reported_write_errors = 0;
    bool first_frame = true;

    // Init is done (main opened everything; Control starts at 0/0): begin the sweep at the
    // search position nearest to straight ahead (D-052).
    const FrameOutput first = state_machine.start(0.0, 0.0);
    commands.publish(*first.command);
    logEvent(LOG_INFO, "%s", first.event->c_str());

    while (running) {
        // ---- 1. Wait for the newest frame (sleeps, no CPU) ----
        const int timeout_ms =
            first_frame ? settings.first_frame_timeout_ms : settings.frame_timeout_ms;
        if (!frames.waitNewer(frame_seq, frame, std::chrono::milliseconds(timeout_ms))) {
            if (!running) {
                break;  // the slot was closed for shutdown
            }
            throw std::runtime_error("no camera frame within " + std::to_string(timeout_ms) +
                                     " ms");
        }
        first_frame = false;

        // ---- 2. Detect: YUYV -> BGR (YuNet wants BGR), then YuNet ----
        const auto detect_start = std::chrono::steady_clock::now();
        const cv::Mat yuyv(frame.height, frame.width, CV_8UC2, frame.data.data(),
                           static_cast<std::size_t>(frame.bytes_per_line));
        cv::cvtColor(yuyv, bgr, cv::COLOR_YUV2BGR_YUYV);
        const std::vector<Face> faces = detector.detect(bgr);
        const double detect_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                      detect_start).count();

        // ---- 2b. Control's newest status (angles, arrival, timestamps) ----
        status_slot.takeNewer(status_seq, status);  // keeps the old status if nothing new

        // ---- 3. State machine: decide; maybe a command for Control and an event ----
        FrameInput input;
        input.capture_ns = frame.capture_ns;
        input.faces = faces;
        input.control = status;
        const FrameOutput out = state_machine.onFrame(input);
        std::optional<PixelOffset> offset;
        if (out.command) {
            commands.publish(*out.command);
            if (out.command->kind == ControlCommand::Kind::Track) {
                offset = out.command->offset;
            }
        }
        if (out.event) {
            logEvent(LOG_INFO, "%s", out.event->c_str());  // state change (FR-09)
        }
        // No command = Control holds its position, or keeps moving to its last GoTo.

        if (status.write_errors != reported_write_errors) {
            logEvent(LOG_WARNING, "PWM write errors: %llu",
                     static_cast<unsigned long long>(status.write_errors));
            reported_write_errors = status.write_errors;
        }
        // ---- 4. The timing line ----
        logTiming(frame, detect_ms, faces.size(), offset, status, state_machine.target(),
                  state_machine.framesMissed(), stateName(state_machine.state()));
    }
}

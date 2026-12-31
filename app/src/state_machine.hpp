// The tracker's state machine (CLAUDE.md §7, FR-02/03/05/07, D-052). Run by the Vision
// thread once per frame: Vision decides, Control executes.
//
//            ┌──────── target found again ◄──────────┐
//   Search ──arrived──► Detect ──face──► Track ──missing──► Lost ──2 s──► Search
//     ▲                   │ 3 frames, no face
//     └── next position ──┘
//
// Init and Fault are handled by main (open everything / log and exit). This class is pure
// logic on plain structs (faces, times, Control's status): no threads, no OpenCV, no
// hardware, so every transition is unit-tested on the PC.
#pragma once

#include "control_command.hpp"
#include "face.hpp"
#include "servo_mapping.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

enum class TrackerState { Search, Detect, Track, Lost };

const char* stateName(TrackerState state);

struct SearchPosition {
    double pan_deg;
    double tilt_deg;
};

// The camera's field of view in our 640x480 mode, measured (D-049).
constexpr double kCameraFovPanDeg = 56.0;
constexpr double kCameraFovTiltDeg = 41.0;

// The search positions in snake order (D-052): `pan_count` x `tilt_count` positions,
// spread evenly so that the camera's views cover the whole calibrated range of each axis.
// Row 1 (lowest tilt) left -> right, row 2 right -> left, and so on.
std::vector<SearchPosition> searchPositions(const ServoCalibration& pan,
                                            const ServoCalibration& tilt,
                                            int pan_count = 4, int tilt_count = 2,
                                            double fov_pan_deg = kCameraFovPanDeg,
                                            double fov_tilt_deg = kCameraFovTiltDeg);

// Index of the position nearest to the given angles (where to restart the sweep).
std::size_t nearestPosition(const std::vector<SearchPosition>& positions, double pan_deg,
                            double tilt_deg);

struct StateMachineSettings {
    int image_width = 640;
    int image_height = 480;
    std::int64_t settle_ns = 200'000'000;        // FR-03: wait 0.2 s after arriving
    int frames_per_position = 3;                 // analysed frames before moving on
    std::int64_t lost_after_ns = 200'000'000;    // Track -> Lost only after 0.2 s missing (D-053)
    std::int64_t lost_timeout_ns = 2'000'000'000;  // FR-07: Lost -> Search after 2 s
};

// What Vision gives the state machine for one frame.
struct FrameInput {
    std::int64_t capture_ns = 0;
    std::vector<Face> faces;
    ControlStatus control;  // Control's newest status (angles, arrival)
};

// What the state machine wants done after this frame.
struct FrameOutput {
    std::optional<ControlCommand> command;  // publish to Control if set
    std::optional<std::string> event;       // a state change to log (FR-09)
};

class StateMachine {
public:
    StateMachine(std::vector<SearchPosition> positions, const StateMachineSettings& settings);

    // The first command: go to the search position nearest to where the camera points.
    FrameOutput start(double pan_deg, double tilt_deg);

    // One frame: update the state, maybe return a command and an event.
    FrameOutput onFrame(const FrameInput& input);

    TrackerState state() const { return state_; }
    const std::optional<Face>& target() const { return target_; }
    int framesMissed() const { return frames_missed_; }
    std::size_t positionIndex() const { return position_index_; }

private:
    FrameOutput goToPosition(std::size_t index, const std::string& reason);
    FrameOutput onSearch(const FrameInput& input);
    FrameOutput onDetect(const FrameInput& input);
    FrameOutput onTrackOrLost(const FrameInput& input);
    ControlCommand trackCommand(const Face& face, std::int64_t capture_ns) const;

    std::vector<SearchPosition> positions_;
    StateMachineSettings settings_;
    TrackerState state_ = TrackerState::Search;

    // Search / Detect
    std::size_t position_index_ = 0;
    std::uint64_t goto_id_ = 0;          // id of the GoTo we wait for
    std::int64_t settled_after_ns_ = 0;  // analyse only frames captured after this
    int frames_analysed_ = 0;

    // Track / Lost (D-041, D-051)
    std::optional<Face> target_;
    std::int64_t target_last_seen_ns_ = 0;
    int frames_missed_ = 0;
};

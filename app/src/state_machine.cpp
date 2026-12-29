#include "state_machine.hpp"

#include "controller.hpp"
#include "target_selector.hpp"

#include <cmath>
#include <utility>

const char* stateName(TrackerState state) {
    switch (state) {
    case TrackerState::Search: return "Search";
    case TrackerState::Detect: return "Detect";
    case TrackerState::Track: return "Track";
    case TrackerState::Lost: return "Lost";
    }
    return "?";
}

namespace {

// `count` angles spread evenly over [min, max] so that views `fov` wide cover it:
// the first centre is half a view inside the lower limit, the last half a view inside
// the upper limit. If the range is narrower than one view, everything is the centre.
std::vector<double> spread(double min_deg, double max_deg, int count, double fov_deg) {
    const double first = min_deg + fov_deg / 2.0;
    const double last = max_deg - fov_deg / 2.0;
    std::vector<double> angles;
    if (count <= 1 || last <= first) {
        angles.assign(count > 0 ? count : 1, (min_deg + max_deg) / 2.0);
        return angles;
    }
    const double step = (last - first) / (count - 1);
    for (int i = 0; i < count; ++i) {
        angles.push_back(first + i * step);
    }
    return angles;
}

}  // namespace

std::vector<SearchPosition> searchPositions(const ServoCalibration& pan,
                                            const ServoCalibration& tilt, int pan_count,
                                            int tilt_count, double fov_pan_deg,
                                            double fov_tilt_deg) {
    const std::vector<double> pans = spread(pan.min_angle_deg, pan.max_angle_deg, pan_count,
                                            fov_pan_deg);
    const std::vector<double> tilts = spread(tilt.min_angle_deg, tilt.max_angle_deg,
                                             tilt_count, fov_tilt_deg);
    std::vector<SearchPosition> positions;
    for (std::size_t row = 0; row < tilts.size(); ++row) {
        const bool left_to_right = (row % 2 == 0);  // snake: every other row backwards
        for (std::size_t i = 0; i < pans.size(); ++i) {
            const double pan_deg = left_to_right ? pans[i] : pans[pans.size() - 1 - i];
            positions.push_back(SearchPosition{pan_deg, tilts[row]});
        }
    }
    return positions;
}

std::size_t nearestPosition(const std::vector<SearchPosition>& positions, double pan_deg,
                            double tilt_deg) {
    std::size_t nearest = 0;
    double nearest_distance = 0.0;
    for (std::size_t i = 0; i < positions.size(); ++i) {
        const double distance =
            std::hypot(positions[i].pan_deg - pan_deg, positions[i].tilt_deg - tilt_deg);
        if (i == 0 || distance < nearest_distance) {
            nearest = i;
            nearest_distance = distance;
        }
    }
    return nearest;
}

StateMachine::StateMachine(std::vector<SearchPosition> positions,
                           const StateMachineSettings& settings)
    : positions_(std::move(positions)), settings_(settings) {}

FrameOutput StateMachine::start(double pan_deg, double tilt_deg) {
    return goToPosition(nearestPosition(positions_, pan_deg, tilt_deg), "start");
}

FrameOutput StateMachine::onFrame(const FrameInput& input) {
    switch (state_) {
    case TrackerState::Search: return onSearch(input);
    case TrackerState::Detect: return onDetect(input);
    case TrackerState::Track:
    case TrackerState::Lost: return onTrackOrLost(input);
    }
    return {};
}

// Enter Search: send Control to position `index` and wait for it to arrive.
FrameOutput StateMachine::goToPosition(std::size_t index, const std::string& reason) {
    state_ = TrackerState::Search;
    position_index_ = index;
    ++goto_id_;
    target_.reset();
    frames_missed_ = 0;

    const SearchPosition& position = positions_[index];
    ControlCommand command;
    command.kind = ControlCommand::Kind::GoTo;
    command.pan_deg = position.pan_deg;
    command.tilt_deg = position.tilt_deg;
    command.goto_id = goto_id_;

    FrameOutput out;
    out.command = command;
    out.event = "Search: position " + std::to_string(index + 1) + "/" +
                std::to_string(positions_.size()) + " (" + reason + ")";
    return out;
}

// Search: wait until Control reports that it reached our GoTo, then settle (FR-03).
FrameOutput StateMachine::onSearch(const FrameInput& input) {
    if (input.control.arrived_goto_id != goto_id_) {
        return {};  // still moving: frames are blurred and not analysed
    }
    state_ = TrackerState::Detect;
    settled_after_ns_ = input.control.arrived_ns + settings_.settle_ns;
    frames_analysed_ = 0;
    return {};  // Search -> Detect is part of every position; not logged (too chatty)
}

// Detect: analyse up to N frames captured after the camera settled.
FrameOutput StateMachine::onDetect(const FrameInput& input) {
    if (input.capture_ns < settled_after_ns_) {
        return {};  // taken while the camera may still have been moving
    }
    const std::optional<Face> face = largestFace(input.faces);  // no target yet: largest (D-041)
    if (face) {
        state_ = TrackerState::Track;
        target_ = face;
        target_last_seen_ns_ = input.capture_ns;
        frames_missed_ = 0;
        FrameOutput out;
        out.command = trackCommand(*face, input.capture_ns);
        out.event = "Track: face found at position " + std::to_string(position_index_ + 1) +
                    " (" + std::to_string(input.faces.size()) + " visible)";
        return out;
    }
    if (++frames_analysed_ < settings_.frames_per_position) {
        return {};
    }
    return goToPosition((position_index_ + 1) % positions_.size(), "no face");
}

// Track and Lost share the selection rule (D-041, D-051); they differ only in whether the
// target was found in the last frame.
FrameOutput StateMachine::onTrackOrLost(const FrameInput& input) {
    const std::optional<Face> selected = selectTarget(input.faces, target_, frames_missed_);
    FrameOutput out;
    if (selected) {
        if (state_ == TrackerState::Lost) {
            out.event = "Track: target found again after " +
                        std::to_string((input.capture_ns - target_last_seen_ns_) / 1'000'000) +
                        " ms";
        }
        state_ = TrackerState::Track;
        target_ = selected;
        target_last_seen_ns_ = input.capture_ns;
        frames_missed_ = 0;
        out.command = trackCommand(*selected, input.capture_ns);
        return out;
    }

    // Not found: hold still (no command) and wait up to 2 s (FR-07).
    ++frames_missed_;
    if (input.capture_ns - target_last_seen_ns_ > settings_.lost_timeout_ns) {
        const std::size_t nearest =
            nearestPosition(positions_, input.control.pan_deg, input.control.tilt_deg);
        return goToPosition(nearest, "target lost for 2 s");
    }
    // A miss of a few frames is detection flicker, not a loss: stay in Track (the camera
    // holds either way, no command is sent). Only a gap of 0.2 s counts as Lost (D-053).
    if (state_ == TrackerState::Track &&
        input.capture_ns - target_last_seen_ns_ >= settings_.lost_after_ns) {
        state_ = TrackerState::Lost;
        out.event = "Lost: target missing for 0.2 s";
    }
    return out;
}

ControlCommand StateMachine::trackCommand(const Face& face, std::int64_t capture_ns) const {
    ControlCommand command;
    command.kind = ControlCommand::Kind::Track;
    command.offset = offsetFromCentre(face, settings_.image_width, settings_.image_height);
    command.capture_ns = capture_ns;
    return command;
}

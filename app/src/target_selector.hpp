// Target selection (FR-05, D-011, D-041): which face does the camera follow?
// Pure logic on plain Face structs (no OpenCV), so it is unit-tested on the PC.
//
// Rule: keep the current target: the face nearest to where it was, if it is close
// enough to be the same person. Only when there is no current target, take the largest
// face. If the current target isn't found, the result is "no target" even when other
// faces are visible: the state machine then waits (Lost, up to 2 s) instead of jumping
// to another person because of a one-frame detection miss.
#pragma once

#include "face.hpp"

#include <optional>
#include <vector>

// A face counts as the same target only if its centre moved less than this many
// times the target's width since the last frame (40 ms at 25 fps).
constexpr float kMaxTargetJumpInWidths = 1.5f;

// The face whose centre is nearest to the current target's centre, if that distance is
// below max_jump_in_widths x the current target's width; otherwise no face (std::nullopt).
std::optional<Face> findSameTarget(const std::vector<Face>& faces, const Face& current,
                                   float max_jump_in_widths = kMaxTargetJumpInWidths);

// The face with the largest box area, or std::nullopt if there are no faces.
std::optional<Face> largestFace(const std::vector<Face>& faces);

// The rule above: with a current target -> findSameTarget(); without one -> largestFace().
std::optional<Face> selectTarget(const std::vector<Face>& faces,
                                 const std::optional<Face>& current);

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

// While the target is missing (D-051), the allowed jump grows: the person keeps moving
// during the frames YuNet misses (e.g. motion blur in a fast step). +0.5 width per
// missed frame, with no cap (D-054): a short miss (a few frames) still only accepts a
// face near the old position, but after ~1 s any face in the image qualifies (the
// nearest one first). Holding on longer would only delay the same outcome: after 2 s
// Search -> Detect takes the largest face anyway.
constexpr float kJumpGrowthPerMissedFrame = 0.5f;

// The allowed jump after `frames_missed` frames without the target (0 = seen last frame).
float allowedJumpInWidths(int frames_missed);

// The face whose centre is nearest to the current target's centre, if that distance is
// below max_jump_in_widths x the current target's width; otherwise no face (std::nullopt).
std::optional<Face> findSameTarget(const std::vector<Face>& faces, const Face& current,
                                   float max_jump_in_widths = kMaxTargetJumpInWidths);

// The face with the largest box area, or std::nullopt if there are no faces.
std::optional<Face> largestFace(const std::vector<Face>& faces);

// The rule above: with a current target -> findSameTarget() with the jump allowed after
// `frames_missed` frames without it (D-051); without one -> largestFace().
std::optional<Face> selectTarget(const std::vector<Face>& faces,
                                 const std::optional<Face>& current, int frames_missed = 0);

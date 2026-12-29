#include "target_selector.hpp"

#include <algorithm>  // std::min
#include <cmath>      // std::hypot

namespace {

// Distance between the centres of two boxes, in pixels.
float centreDistance(const Face& a, const Face& b)
{
    const float ax = a.x + a.width / 2.0f;
    const float ay = a.y + a.height / 2.0f;
    const float bx = b.x + b.width / 2.0f;
    const float by = b.y + b.height / 2.0f;
    return std::hypot(ax - bx, ay - by);  // sqrt(dx*dx + dy*dy), without overflow tricks
}

}  // namespace

std::optional<Face> findSameTarget(const std::vector<Face>& faces, const Face& current,
                                   float max_jump_in_widths)
{
    // The limit grows with the face's size: a near (large) face may move more pixels
    // between two frames than a far (small) one.
    const float max_jump_px = max_jump_in_widths * current.width;

    std::optional<Face> nearest;
    float nearest_distance = 0.0f;
    for (const Face& face : faces) {
        const float distance = centreDistance(face, current);
        if (distance >= max_jump_px) {
            continue;  // too far away to be the same person
        }
        if (!nearest || distance < nearest_distance) {
            nearest = face;
            nearest_distance = distance;
        }
    }
    return nearest;  // std::nullopt if no face was close enough
}

std::optional<Face> largestFace(const std::vector<Face>& faces)
{
    std::optional<Face> largest;
    for (const Face& face : faces) {
        if (!largest || face.width * face.height > largest->width * largest->height) {
            largest = face;
        }
    }
    return largest;
}

float allowedJumpInWidths(int frames_missed)
{
    const float grown = kMaxTargetJumpInWidths + kJumpGrowthPerMissedFrame * frames_missed;
    return std::min(grown, kMaxJumpWhileMissingInWidths);
}

std::optional<Face> selectTarget(const std::vector<Face>& faces,
                                 const std::optional<Face>& current, int frames_missed)
{
    if (current) {
        // Stay loyal (D-041): no fallback to other faces. D-051: the allowed jump grows
        // while the target is missing.
        return findSameTarget(faces, *current, allowedJumpInWidths(frames_missed));
    }
    return largestFace(faces);
}

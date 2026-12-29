#include "controller.hpp"

#include <cmath>

namespace {

// One axis: no correction inside the dead zone, otherwise Kp x the full offset.
// "Hard" dead zone (D-042): the face is moved back to the centre, not only to the
// zone's edge. At exactly the edge we still don't move.
double axisCorrection(double offset_px, double dead_zone_px, double kp_deg_per_px) {
    if (std::fabs(offset_px) <= dead_zone_px) {
        return 0.0;
    }
    return kp_deg_per_px * offset_px;
}

}  // namespace

PixelOffset offsetFromCentre(const Face& face, int image_width, int image_height) {
    const double face_centre_x = face.x + face.width / 2.0;
    const double face_centre_y = face.y + face.height / 2.0;

    PixelOffset offset;
    offset.dx = face_centre_x - image_width / 2.0;
    offset.dy = face_centre_y - image_height / 2.0;
    return offset;
}

AngleCorrection correctionFor(const PixelOffset& offset, int image_width, int image_height,
                              const ControlSettings& settings) {
    const double dead_zone_x = settings.dead_zone_fraction * image_width;
    const double dead_zone_y = settings.dead_zone_fraction * image_height;

    AngleCorrection correction;
    correction.pan_deg = axisCorrection(offset.dx, dead_zone_x, settings.kp_deg_per_px);
    // Minus: a face below the centre (dy > 0) needs the camera to look DOWN (tilt < 0).
    correction.tilt_deg = -axisCorrection(offset.dy, dead_zone_y, settings.kp_deg_per_px);
    return correction;
}

PixelOffset remainingOffset(const PixelOffset& at_capture, double pan_moved_deg,
                            double tilt_moved_deg, double deg_per_px) {
    PixelOffset remaining;
    remaining.dx = at_capture.dx - pan_moved_deg / deg_per_px;
    remaining.dy = at_capture.dy + tilt_moved_deg / deg_per_px;  // + : image y points down
    return remaining;
}

double stepToward(double current_deg, double target_deg, double max_step_deg) {
    const double remaining = target_deg - current_deg;
    if (std::fabs(remaining) <= max_step_deg) {
        return target_deg;  // close enough: arrive exactly, don't overshoot
    }
    return remaining > 0.0 ? current_deg + max_step_deg : current_deg - max_step_deg;
}

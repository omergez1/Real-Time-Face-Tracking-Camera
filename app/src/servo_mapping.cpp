#include "servo_mapping.hpp"

#include <algorithm>  // std::clamp
#include <cmath>      // std::isnan, std::lround

double clampAngle(const ServoCalibration& cal, double angle_deg)
{
    // A NaN would pass through std::clamp unchanged and turn into a garbage pulse.
    // The centre is the safest position we know.
    if (std::isnan(angle_deg)) {
        angle_deg = 0.0;
    }
    return std::clamp(angle_deg, cal.min_angle_deg, cal.max_angle_deg);
}

int pulseForAngle(const ServoCalibration& cal, double angle_deg)
{
    const double angle = clampAngle(cal, angle_deg);

    // Linear map from [-90, +90] deg to [pulse_at_minus90, pulse_at_plus90] us.
    // fraction is 0.0 at -90 deg, 0.5 at 0 deg and 1.0 at +90 deg.
    const double fraction = (angle + 90.0) / 180.0;
    const double span_us = cal.pulse_at_plus90_us - cal.pulse_at_minus90_us;
    const double pulse_us = cal.pulse_at_minus90_us + fraction * span_us;

    // Round to the nearest microsecond (the servo's deadband is ~5 us anyway).
    return static_cast<int>(std::lround(pulse_us));
}

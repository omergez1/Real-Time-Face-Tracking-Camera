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

    // Straight line through the two measured points (0 deg, pulse_at_zero) and
    // (45 deg, pulse_at_plus45): start at the zero pulse and add the pulse change
    // per degree times the angle. Example, tilt: 1200 + (-30 / 45) * (700 - 1200) = 1533.
    const double us_per_degree = (cal.pulse_at_plus45_us - cal.pulse_at_zero_us) / 45.0;
    const double pulse_us = cal.pulse_at_zero_us + angle * us_per_degree;

    // Round to the nearest microsecond (the servo's deadband is ~5 us anyway).
    return static_cast<int>(std::lround(pulse_us));
}

// Servo angle -> PWM pulse width (D-027, D-034).
// Pure calculation, no hardware access, so it can be unit-tested on the PC.
#pragma once

// Calibration of one axis (pan or tilt), measured on the real servo and bracket.
struct ServoCalibration {
    // The servo is treated as a straight line (angle -> pulse), given by two real,
    // reachable positions that can be measured with servo_test (D-034):
    //   pulse_at_zero_us:   straight ahead (pan) / level (tilt)
    //   pulse_at_plus45_us: 45 deg right (pan) / 45 deg up (tilt)
    // On our servos +45 needs a smaller pulse than 0 (D-031); the formula doesn't care.
    int pulse_at_zero_us;
    int pulse_at_plus45_us;

    // Safe range for this axis (the bracket may hit something before +-90, C-05).
    // Every command is clamped into [min_angle_deg, max_angle_deg].
    double min_angle_deg;
    double max_angle_deg;
};

// Limits the angle to the calibrated safe range. NaN is treated as 0 (centre).
double clampAngle(const ServoCalibration& cal, double angle_deg);

// Returns the pulse width in microseconds for the given angle
// (0 = straight ahead / level, + = right / up).
// The angle is clamped first, so the result is always inside the calibrated range.
int pulseForAngle(const ServoCalibration& cal, double angle_deg);

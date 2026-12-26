// Servo angle -> PWM pulse width (D-027).
// Pure calculation, no hardware access, so it can be unit-tested on the PC.
#pragma once

// Calibration of one axis (pan or tilt), measured on the real servo and bracket.
struct ServoCalibration {
    // Pulse widths that point this servo to -90 deg and +90 deg.
    // Measured per servo: real servos differ from the datasheet's 500/2500 us.
    // For a servo mounted the other way round, the two values are simply swapped.
    int pulse_at_minus90_us;
    int pulse_at_plus90_us;

    // Safe range for this axis (the bracket may hit something before +-90, C-05).
    // Every command is clamped into [min_angle_deg, max_angle_deg].
    double min_angle_deg;
    double max_angle_deg;
};

// Limits the angle to the calibrated safe range. NaN is treated as 0 (centre).
double clampAngle(const ServoCalibration& cal, double angle_deg);

// Returns the pulse width in microseconds for the given angle
// (0 = straight ahead, negative/positive = the two directions).
// The angle is clamped first, so the result is always a safe pulse.
int pulseForAngle(const ServoCalibration& cal, double angle_deg);

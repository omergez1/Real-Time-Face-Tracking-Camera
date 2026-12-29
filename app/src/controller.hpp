// Control math for tracking (D-007, D-008, D-009, D-042).
// Pure functions on plain numbers and Face structs (no threads, no hardware, no OpenCV),
// so they are unit-tested on the PC. The 20 ms control loop (Stage 4, step 4) uses them:
//   - on every NEW face offset: target angle = commanded angle + correctionFor(offset left
//                                now, remainingOffset) (P-control from where the camera
//                                points now, D-049, minus what it already moved, D-050)
//   - on every 20 ms tick:      commanded angle = stepToward(commanded, target)  (rate limit)
#pragma once

#include "face.hpp"

// Tuning values. Starting points from D-042; tuned in the hardware test (step 6)
// and later moved into /etc/facetracker.conf.
struct ControlSettings {
    // Degrees of correction per pixel of offset. The camera sees ~0.094 deg/px
    // (60 deg over 640 px), so 0.04 corrects ~43% of the error per detection:
    // lower than 0.094 because of the delay from capture to movement (D-008).
    double kp_deg_per_px = 0.04;

    // Dead zone per axis, as a fraction of the image size (D-009):
    // 0.10 of 640x480 = +-64 px horizontally, +-48 px vertically.
    double dead_zone_fraction = 0.10;

    // Largest angle change per 20 ms tick: 2 deg/tick = 100 deg/s.
    double max_step_deg = 2.0;

    // The camera's scale near the image centre, measured in our 640x480 mode (D-049):
    // the same on both axes (square pixels). Used to turn "the camera has moved X deg"
    // into pixels (D-050).
    double deg_per_px = 0.09;
};

// Where the face centre is, relative to the image centre, in pixels.
// Image directions: dx > 0 = face is right of centre, dy > 0 = face is BELOW centre
// (image y grows downward).
struct PixelOffset {
    double dx = 0.0;
    double dy = 0.0;
};

// How much the target angles should change, in degrees.
// Servo directions (D-031): + pan = turn right, + tilt = look up.
struct AngleCorrection {
    double pan_deg = 0.0;
    double tilt_deg = 0.0;
};

// Offset of the face's box centre from the image centre.
PixelOffset offsetFromCentre(const Face& face, int image_width, int image_height);

// Dead zone + P-gain + signs, each axis on its own:
//   inside the dead zone -> 0 (don't move);
//   outside              -> Kp x the FULL offset, so the face is brought back to the centre.
//   pan  = +Kp x dx  (face right -> turn right)
//   tilt = -Kp x dy  (face below -> look down; minus because image y points down)
AngleCorrection correctionFor(const PixelOffset& offset, int image_width, int image_height,
                              const ControlSettings& settings);

// Latency compensation (D-050): the part of an offset that is still left NOW.
// The offset was measured when the frame was captured; since then the camera has moved
// pan_moved_deg / tilt_moved_deg (commanded now minus commanded at capture time).
//   pan right by X deg  -> the face moves LEFT in the image  -> dx shrinks by X / deg_per_px
//   tilt up by X deg    -> the face moves DOWN in the image  -> dy grows by X / deg_per_px
PixelOffset remainingOffset(const PixelOffset& at_capture, double pan_moved_deg,
                            double tilt_moved_deg, double deg_per_px);

// Rate limit: one tick's move from current toward target, at most max_step_deg.
// Returns target itself when it is within one step (no overshoot).
double stepToward(double current_deg, double target_deg, double max_step_deg);

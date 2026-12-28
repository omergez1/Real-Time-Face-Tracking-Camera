// One detected face, as plain numbers (D-038).
// No OpenCV types here on purpose: the modules that use faces (target selection,
// the PID offset) only include this header, so they can be unit-tested on the PC,
// which has no OpenCV.
#pragma once

struct Face {
    // Bounding box in full-frame pixels (640x480): top-left corner, width, height.
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float score = 0.0f;  // YuNet's confidence, 0 ... 1
};

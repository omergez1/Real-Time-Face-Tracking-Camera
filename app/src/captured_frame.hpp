// One camera frame with its own copy of the pixel bytes (D-046).
// The V4L2 Frame points into an mmap'ed buffer that the camera reuses as soon as Capture
// hands it back, so the Capture thread copies the bytes into this struct before passing
// it to Vision through a LatestValue slot.
#pragma once

#include <cstdint>
#include <vector>

struct CapturedFrame {
    std::vector<std::uint8_t> data;  // YUYV, 2 bytes per pixel
    int width = 0;
    int height = 0;
    int bytes_per_line = 0;
    std::uint32_t sequence = 0;      // the driver's frame counter
    std::int64_t capture_ns = 0;     // V4L2 timestamp, CLOCK_MONOTONIC, start of frame
    double copy_ms = 0.0;            // time Capture spent copying + publishing it (D-046)
};

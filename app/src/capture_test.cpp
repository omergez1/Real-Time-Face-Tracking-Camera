// capture_test: checks the camera capture on the Pi (Stage 3).
//
// Usage:  capture_test [device] [frames]     defaults: /dev/video0, 300 frames (~10 s)
// Grabs frames at 640x480 YUYV 30 fps (FR-01, D-035) and prints:
//   - the frame rate the camera really delivers
//   - frames the driver lost (sequence gaps not caused by our own discarding)
//   - which clock the timestamps use (FR-11 needs CLOCK_MONOTONIC)
//   - the frame age: how old a frame is when our program gets it
// and saves the last frame as frame.jpg (copy it to the PC to look at it).

#include "v4l2_capture.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <linux/videodev2.h>
#include <time.h>  // clock_gettime

#include <algorithm>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

namespace {

constexpr int kWidth = 640;
constexpr int kHeight = 480;
constexpr int kFps = 30;
constexpr int kTimeoutMs = 1000;

std::int64_t monotonicNowNs()
{
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<std::int64_t>(now.tv_sec) * 1'000'000'000 + now.tv_nsec;
}

// YUYV (2 bytes/pixel) -> BGR (OpenCV's usual colour order), then save as JPEG.
// cv::Mat here only *wraps* the driver's bytes (no copy); cvtColor writes a new image.
bool saveFrame(const Frame& frame, const std::string& path)
{
    const cv::Mat yuyv(frame.height, frame.width, CV_8UC2, const_cast<std::uint8_t*>(frame.data),
                       static_cast<std::size_t>(frame.bytes_per_line));
    cv::Mat bgr;
    cv::cvtColor(yuyv, bgr, cv::COLOR_YUV2BGR_YUYV);
    return cv::imwrite(path, bgr);
}

}  // namespace

int main(int argc, char* argv[])
{
    const std::string device = (argc > 1) ? argv[1] : "/dev/video0";
    const int frames_wanted = (argc > 2) ? std::stoi(argv[2]) : 300;

    try {
        V4L2Capture camera(device, kWidth, kHeight, V4L2_PIX_FMT_YUYV, kFps);
        std::cout << device << ": " << kWidth << "x" << kHeight << " YUYV, driver accepted "
                  << camera.fps() << " fps, " << camera.bufferCount() << " buffers\n"
                  << "grabbing " << frames_wanted << " frames...\n";

        Frame frame;
        int received = 0;
        int timeouts = 0;
        int corrupted = 0;
        std::uint32_t first_sequence = 0;
        std::uint32_t last_sequence = 0;
        std::int64_t first_timestamp_ns = 0;
        std::int64_t last_timestamp_ns = 0;
        std::int64_t max_interval_ns = 0;
        std::int64_t age_sum_ns = 0;
        std::int64_t age_max_ns = 0;

        while (received < frames_wanted) {
            if (!camera.grabNewest(frame, kTimeoutMs)) {
                ++timeouts;
                std::cout << "no frame within " << kTimeoutMs << " ms\n";
                if (timeouts >= 3) {
                    break;  // the camera has stopped delivering: give up
                }
                continue;
            }
            const std::int64_t age_ns = monotonicNowNs() - frame.timestamp_ns;
            if (received == 0) {
                first_sequence = frame.sequence;
                first_timestamp_ns = frame.timestamp_ns;
            } else {
                max_interval_ns = std::max(max_interval_ns, frame.timestamp_ns - last_timestamp_ns);
            }
            last_sequence = frame.sequence;
            last_timestamp_ns = frame.timestamp_ns;
            age_sum_ns += age_ns;
            age_max_ns = std::max(age_max_ns, age_ns);
            if (frame.corrupted) {
                ++corrupted;
            }
            ++received;
        }

        if (received < 2) {
            std::cerr << "error: received only " << received << " frame(s)\n";
            return 1;
        }

        // Frames the driver numbered but we never saw, minus the ones we dropped ourselves.
        const std::int64_t span = static_cast<std::int64_t>(last_sequence - first_sequence) + 1;
        const std::int64_t not_seen = span - received;
        const std::int64_t lost_by_driver = not_seen - static_cast<std::int64_t>(camera.discardedCount());
        const double seconds = static_cast<double>(last_timestamp_ns - first_timestamp_ns) / 1e9;

        std::cout << "\nframes received:     " << received << " (" << corrupted << " flagged corrupted)\n"
                  << "frame rate:          " << (received - 1) / seconds << " fps over " << seconds << " s\n"
                  << "longest gap:         " << max_interval_ns / 1e6 << " ms between two frames\n"
                  << "discarded by us:     " << camera.discardedCount() << " (older frames when we were late)\n"
                  << "lost by the driver:  " << lost_by_driver << "\n"
                  << "timeouts:            " << timeouts << "\n"
                  << "timestamp clock:     "
                  << (frame.timestamp_monotonic ? "CLOCK_MONOTONIC" : "NOT monotonic") << ", taken at the "
                  << (frame.timestamp_at_start ? "start" : "end") << " of the frame\n"
                  << "frame age:           average " << age_sum_ns / received / 1e6 << " ms, max "
                  << age_max_ns / 1e6 << " ms (now - frame timestamp)\n"
                  << "bytes per frame:     " << frame.size << " (expected " << kWidth * kHeight * 2 << ")\n";

        if (saveFrame(frame, "frame.jpg")) {
            std::cout << "saved the last frame as frame.jpg\n";
        } else {
            std::cout << "could not save frame.jpg\n";
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    return 0;  // the V4L2Capture destructor stopped the stream and closed the camera
}

// detect_test: live face detection on the Pi (Stage 3).
//
// Usage:  detect_test [input_width] [frames] [threshold] [model]
//   input_width: the size YuNet works at, 640 (-> 640x480) or 320 (-> 320x240). Default 640.
//   frames:      how many frames to process. Default 250 (~10 s at 25 fps).
//   threshold:   lowest score that counts as a face, 0 ... 1. Default 0.8 (D-039).
//                Run with a low value (e.g. 0.5) to see the scores of every candidate.
//   model:       default ./face_detection_yunet_2023mar.onnx
//
// For each frame: grab (newest only) -> YUYV to BGR -> YuNet. Prints a line about once a
// second, then the timing (average, p99, max) and the processed frame rate (FR-10: >= 10).
// Saves the last frame that had a face, with the boxes drawn, as detected.jpg.
// Also saves every 25th frame (about one per second), with or without faces, as
// frames/frame_NNN.jpg, so you can see what YuNet saw (including the misses).

#include "face_detector.hpp"
#include "v4l2_capture.hpp"

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <linux/videodev2.h>
#include <time.h>  // clock_gettime

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr int kWidth = 640;
constexpr int kHeight = 480;
constexpr int kFps = 30;
constexpr int kFirstFrameTimeoutMs = 3000;  // the camera needs ~2 s after STREAMON (Stage 3 test)
constexpr int kFrameTimeoutMs = 1000;
constexpr int kSaveEveryNthFrame = 25;  // about once a second at 25 fps

double monotonicNowMs()
{
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<double>(now.tv_sec) * 1000.0 + static_cast<double>(now.tv_nsec) / 1e6;
}

// Prints "name: average X ms, p99 Y ms, max Z ms" for a list of durations.
void printTimes(const std::string& name, std::vector<double> times_ms)
{
    std::sort(times_ms.begin(), times_ms.end());
    double sum = 0.0;
    for (const double t : times_ms) {
        sum += t;
    }
    // p99: the value 99 % of the samples are at or below (CLAUDE.md section 5 notes).
    const std::size_t p99_index = (times_ms.size() * 99 + 99) / 100 - 1;  // ceil(0.99 * n) - 1
    std::printf("%-16s average %6.1f ms, p99 %6.1f ms, max %6.1f ms\n", name.c_str(),
                sum / static_cast<double>(times_ms.size()), times_ms[p99_index], times_ms.back());
}

const Face* largestFace(const std::vector<Face>& faces)
{
    const Face* largest = nullptr;
    for (const Face& face : faces) {
        if (largest == nullptr || face.width * face.height > largest->width * largest->height) {
            largest = &face;
        }
    }
    return largest;
}

void drawFaces(cv::Mat& image, const std::vector<Face>& faces)
{
    for (const Face& face : faces) {
        const cv::Rect box(static_cast<int>(face.x), static_cast<int>(face.y),
                           static_cast<int>(face.width), static_cast<int>(face.height));
        cv::rectangle(image, box, cv::Scalar(0, 255, 0), 2);  // green (B, G, R), 2 px
        char label[16];
        std::snprintf(label, sizeof(label), "%.2f", face.score);
        cv::putText(image, label, cv::Point(box.x, std::max(box.y - 5, 12)),
                    cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 255, 0), 1);
    }
}

// Saves a copy of the frame with the boxes and a status line ("frame 75: 1 face, 42 ms").
// Works on a copy, so the frame itself stays untouched.
void saveAnnotated(const cv::Mat& bgr, const std::vector<Face>& faces, int frame_number,
                   double detect_ms)
{
    cv::Mat image = bgr.clone();
    drawFaces(image, faces);
    char status[64];
    std::snprintf(status, sizeof(status), "frame %d: %zu face(s), detect %.1f ms", frame_number,
                  faces.size(), detect_ms);
    cv::putText(image, status, cv::Point(10, 20), cv::FONT_HERSHEY_SIMPLEX, 0.6,
                cv::Scalar(0, 0, 255), 2);  // red, so it shows on light and dark backgrounds
    char path[64];
    std::snprintf(path, sizeof(path), "frames/frame_%03d.jpg", frame_number);
    cv::imwrite(path, image);
}

}  // namespace

int main(int argc, char* argv[])
{
    const int input_width = (argc > 1) ? std::stoi(argv[1]) : 640;
    const int frames_wanted = (argc > 2) ? std::stoi(argv[2]) : 250;
    const float threshold = (argc > 3) ? std::stof(argv[3]) : 0.8f;  // D-039
    const std::string model = (argc > 4) ? argv[4] : "face_detection_yunet_2023mar.onnx";
    const int input_height = input_width * kHeight / kWidth;  // keep 4:3

    try {
        FaceDetector detector(model, input_width, input_height, threshold);
        std::filesystem::create_directories("frames");  // like mkdir -p
        V4L2Capture camera("/dev/video0", kWidth, kHeight, V4L2_PIX_FMT_YUYV, kFps);
        std::cout << "YuNet input " << input_width << "x" << input_height << ", score threshold "
                  << threshold << ", camera " << kWidth
                  << "x" << kHeight << " YUYV at " << camera.fps() << " fps\n";

        Frame frame;
        cv::Mat bgr;
        cv::Mat last_with_face;
        std::vector<Face> last_faces;
        std::vector<double> convert_ms;
        std::vector<double> detect_ms;
        std::vector<double> total_ms;
        int frames_with_face = 0;
        double first_start_ms = 0.0;
        double last_end_ms = 0.0;

        for (int n = 0; n < frames_wanted; ++n) {
            const int timeout = (n == 0) ? kFirstFrameTimeoutMs : kFrameTimeoutMs;
            if (!camera.grabNewest(frame, timeout)) {
                std::cerr << "error: no frame within " << timeout << " ms\n";
                return 1;
            }
            const double t_start = monotonicNowMs();

            // Wrap the driver's YUYV bytes (no copy) and convert them to BGR for YuNet.
            const cv::Mat yuyv(frame.height, frame.width, CV_8UC2,
                               const_cast<std::uint8_t*>(frame.data),
                               static_cast<std::size_t>(frame.bytes_per_line));
            cv::cvtColor(yuyv, bgr, cv::COLOR_YUV2BGR_YUYV);
            const double t_converted = monotonicNowMs();

            const std::vector<Face> faces = detector.detect(bgr);
            const double t_detected = monotonicNowMs();

            if (n == 0) {
                first_start_ms = t_start;
            }
            last_end_ms = t_detected;
            convert_ms.push_back(t_converted - t_start);
            detect_ms.push_back(t_detected - t_converted);
            total_ms.push_back(t_detected - t_start);

            if (!faces.empty()) {
                ++frames_with_face;
                bgr.copyTo(last_with_face);  // keep a copy: bgr is overwritten next frame
                last_faces = faces;
            }
            if (n % kSaveEveryNthFrame == 0) {
                // Saved after the timing, so writing the JPEG (~10 ms) isn't counted as detect time.
                saveAnnotated(bgr, faces, n, t_detected - t_converted);
                const Face* largest = largestFace(faces);
                std::printf("frame %3d: %zu face(s)", n, faces.size());
                if (largest != nullptr) {
                    std::printf(", largest %3.0fx%-3.0f at (%3.0f,%3.0f) score %.2f",
                                largest->width, largest->height, largest->x, largest->y,
                                largest->score);
                }
                std::printf(", detect %.1f ms\n", t_detected - t_converted);
            }
        }

        const double seconds = (last_end_ms - first_start_ms) / 1000.0;
        std::cout << "\nframes processed: " << frames_wanted << ", with a face: " << frames_with_face
                  << "\n";
        printTimes("YUYV -> BGR:", convert_ms);
        printTimes("YuNet detect:", detect_ms);
        printTimes("total per frame:", total_ms);
        std::printf("processed rate:   %.1f frames/s (FR-10: >= 10)\n",
                    (frames_wanted - 1) / seconds);
        std::cout << "frames skipped while busy: " << camera.discardedCount()
                  << " (newer frames arrived during detection)\n"
                  << "saved every " << kSaveEveryNthFrame << "th frame in frames/ (saving takes a few ms, "
                  << "so the processed rate is slightly lower than without it)\n";

        if (!last_with_face.empty()) {
            drawFaces(last_with_face, last_faces);
            cv::imwrite("detected.jpg", last_with_face);
            std::cout << "saved the last frame with a face as detected.jpg\n";
        } else {
            std::cout << "no face found in any frame, nothing saved\n";
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}

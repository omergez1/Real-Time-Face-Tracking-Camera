// facetracker: the product program (Stage 4). Three threads (D-006):
//   Capture  (normal)        camera -> newest frame slot
//   Vision   (normal)        frame -> YuNet -> target slot; timing lines to syslog
//   Control  (SCHED_FIFO 80) target -> servos every 20 ms
// main itself only sets everything up, waits for a signal, and shuts down (D-048).
//
// Usage: facetracker [model]   (model defaults to the path the Buildroot package installs)
// Settings: /etc/facetracker.conf (D-033). Must run as root (SCHED_FIFO, mlockall, PWM).
// Exit code 0 = stopped by SIGINT/SIGTERM/SIGHUP; 1 = Fault (see /var/log/tracker.log).

#include "captured_frame.hpp"
#include "config.hpp"
#include "control_loop.hpp"
#include "event_log.hpp"
#include "face_detector.hpp"
#include "latest_value.hpp"
#include "pwm_channel.hpp"
#include "state_machine.hpp"
#include "v4l2_capture.hpp"
#include "vision.hpp"

#include <linux/videodev2.h>
#include <pthread.h>
#include <signal.h>
#include <syslog.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <exception>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace {

constexpr const char* kConfigPath = "/etc/facetracker.conf";
constexpr const char* kDefaultModelPath =
    "/usr/share/facetracker/face_detection_yunet_2023mar.onnx";
constexpr const char* kCameraDevice = "/dev/video0";
constexpr int kWidth = 640;   // FR-01
constexpr int kHeight = 480;
constexpr int kFps = 25;      // what YUYV gives at 640x480 (D-037)

// The first error of any thread. Reported by main after everything has stopped.
std::mutex g_fault_mutex;
std::string g_fault;

// Called by a thread that failed: remember the error and wake main. main waits in
// sigwait() for SIGUSR1 too, so this is how a thread "rings" main.
void reportFault(const std::string& message) {
    {
        std::lock_guard<std::mutex> lock(g_fault_mutex);
        if (g_fault.empty()) {
            g_fault = message;
        }
    }
    kill(getpid(), SIGUSR1);
}

// Starts a thread that runs `work`; an exception becomes a Fault instead of killing the
// program (an exception escaping a std::thread calls std::terminate).
std::thread startThread(const std::string& name, std::function<void()> work) {
    return std::thread([name, work] {
        try {
            work();
        } catch (const std::exception& e) {
            reportFault(name + ": " + e.what());
        }
    });
}

// Capture thread: newest V4L2 frame -> own copy -> slot. A timeout here is not an error:
// Vision decides when "no frames" becomes a Fault.
void runCapture(V4L2Capture& camera, LatestValue<CapturedFrame>& frames,
                const std::atomic<bool>& running) {
    Frame frame;
    CapturedFrame copy;  // reused: assign() keeps the vector's memory after the first frame
    while (running) {
        if (!camera.grabNewest(frame, 500)) {
            continue;
        }
        if (frame.corrupted) {
            continue;  // a transfer error: skip it, the next frame comes in 40 ms
        }
        const auto start = std::chrono::steady_clock::now();
        copy.data.assign(frame.data, frame.data + frame.size);
        copy.width = frame.width;
        copy.height = frame.height;
        copy.bytes_per_line = frame.bytes_per_line;
        copy.sequence = frame.sequence;
        copy.capture_ns = frame.timestamp_ns;
        // The copy out of the driver's buffer. publish() copies once more into the slot
        // (about the same time again), so the total cost is ~2 x copy_ms.
        copy.copy_ms = std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - start).count();
        frames.publish(copy);
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    const std::string model_path = (argc > 1) ? argv[1] : kDefaultModelPath;
    openlog("facetracker", LOG_PID, LOG_LOCAL0);

    // Block these signals BEFORE any thread exists: new threads inherit the mask, so no
    // worker is ever interrupted. main receives them with sigwait() instead (D-048).
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    sigaddset(&signals, SIGHUP);   // SSH dropped
    sigaddset(&signals, SIGUSR1);  // our own: a thread reported a Fault
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);

    try {
        // ---- Init: any failure here is a Fault before anything moves ----
        bool used_defaults = false;
        const Config config = loadConfig(kConfigPath, used_defaults);
        if (used_defaults) {
            logEvent(LOG_WARNING, "%s not found, using built-in defaults", kConfigPath);
        }
        lockAllMemory();

        const int input_height = config.detector.input_width * 3 / 4;
        FaceDetector detector(model_path, config.detector.input_width, input_height,
                              config.detector.score_threshold);
        V4L2Capture camera(kCameraDevice, kWidth, kHeight, V4L2_PIX_FMT_YUYV, kFps);
        PwmChannel pan(0);   // GPIO12
        PwmChannel tilt(1);  // GPIO13

        ControlLoopSettings control_settings;
        control_settings.pan = config.pan;
        control_settings.tilt = config.tilt;
        VisionSettings vision_settings;
        // Search positions from the calibrated limits and the camera's field of view (D-052).
        StateMachine state_machine(searchPositions(config.pan, config.tilt),
                                   StateMachineSettings{});

        LatestValue<CapturedFrame> frames;
        LatestValue<ControlCommand> commands;
        LatestValue<ControlStatus> status;
        std::atomic<bool> running{true};

        logEvent(LOG_INFO, "started: camera %dx%d YUYV %d fps, YuNet %dx%d threshold %.2f",
                 kWidth, kHeight, camera.fps(), config.detector.input_width, input_height,
                 config.detector.score_threshold);

        // ---- Run ----
        std::thread control = startThread("control", [&] {
            runControlLoop(control_settings, pan, tilt, commands, status, running);
        });
        std::thread capture = startThread("capture", [&] {
            runCapture(camera, frames, running);
        });
        std::thread vision = startThread("vision", [&] {
            runVision(vision_settings, detector, state_machine, frames, commands, status, running);
        });

        int signal_number = 0;
        sigwait(&signals, &signal_number);  // sleeps until Ctrl+C, kill, SSH drop or a Fault

        // ---- Shutdown: stop the loops, wake Vision, wait for all threads ----
        running = false;
        frames.close();
        control.join();  // within one 20 ms tick
        capture.join();  // within the 500 ms grab timeout
        vision.join();

        if (signal_number == SIGUSR1) {
            std::lock_guard<std::mutex> lock(g_fault_mutex);
            logEvent(LOG_ERR, "fault: %s", g_fault.c_str());
            return 1;  // destructors still run: PWM disabled, camera closed
        }
        logEvent(LOG_INFO, "stopped by signal %d (%s)", signal_number, strsignal(signal_number));
    } catch (const std::exception& e) {  // Init failed (config, mlockall, model, camera, PWM)
        logEvent(LOG_ERR, "fault during init: %s", e.what());
        return 1;
    }
    return 0;
}

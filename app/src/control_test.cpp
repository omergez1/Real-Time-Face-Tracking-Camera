// control_test: runs only the Control thread on the Pi and measures its period (FR-12).
//
// Usage:  control_test [seconds=60] [hold|steps] [config]
//   hold   no targets: the servos hold at 0 deg; measures pure loop timing
//   steps  every 2 s a fake face offset (alternating right/below and left/above),
//          so the camera moves 8 deg pan and 4 deg tilt back and forth through the
//          real control path (dead zone, Kp, signs, rate limit, clamp)
//   config defaults to /etc/facetracker.conf
// Must run as root (SCHED_FIFO, mlockall). Ctrl+C stops early and still prints the results.
// For FR-12 under load, run `stress-ng --cpu 4` in a second SSH session at the same time.

#include "config.hpp"
#include "control_loop.hpp"
#include "latest_value.hpp"
#include "pwm_channel.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr const char* kDefaultConfigPath = "/etc/facetracker.conf";

// Set to false by Ctrl+C / SIGTERM, or when the time is up. A lock-free atomic is safe
// to write from a signal handler.
std::atomic<bool> g_running{true};
static_assert(std::atomic<bool>::is_always_lock_free, "signal handler needs a lock-free flag");

void onSignal(int) { g_running = false; }

void installSignalHandlers() {
    struct sigaction action {};
    action.sa_handler = onSignal;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
    sigaction(SIGHUP, &action, nullptr);  // SSH dropped: still stop cleanly (Stage 2 gap)
}

// p99 = the value at index ceil(0.99 * n) - 1 of the sorted samples (as in detect_test).
std::int64_t percentile99(std::vector<std::int64_t> values) {
    std::sort(values.begin(), values.end());
    const auto index = static_cast<std::size_t>(std::ceil(0.99 * values.size())) - 1;
    return values[index];
}

void printStats(const std::string& name, const std::vector<std::int64_t>& ns_values) {
    std::int64_t sum = 0;
    for (std::int64_t v : ns_values) {
        sum += v;
    }
    const auto [min_it, max_it] = std::minmax_element(ns_values.begin(), ns_values.end());
    std::cout << std::fixed << std::setprecision(3) << name
              << "  min " << *min_it / 1e6 << "  avg " << sum / 1e6 / ns_values.size()
              << "  p99 " << percentile99(ns_values) / 1e6 << "  max " << *max_it / 1e6
              << " ms\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    const int seconds = (argc > 1) ? std::stoi(argv[1]) : 60;
    const std::string mode = (argc > 2) ? argv[2] : "steps";
    const std::string config_path = (argc > 3) ? argv[3] : kDefaultConfigPath;
    if (seconds <= 0 || (mode != "hold" && mode != "steps")) {
        std::cerr << "usage: " << argv[0] << " [seconds=60] [hold|steps] [config]\n";
        return 2;
    }

    installSignalHandlers();

    try {
        bool used_defaults = false;
        const Config config = loadConfig(config_path, used_defaults);
        if (used_defaults) {
            std::cout << "warning: " << config_path << " not found, using built-in defaults\n";
        }
        ControlLoopSettings settings;
        settings.pan = config.pan;
        settings.tilt = config.tilt;

        // Reserve all sample memory BEFORE mlockall and before the loop starts.
        std::vector<TickTiming> timings;
        timings.reserve(static_cast<std::size_t>(seconds) * 50 + 100);
        lockAllMemory();

        PwmChannel pan(0);   // GPIO12
        PwmChannel tilt(1);  // GPIO13
        LatestValue<ControlCommand> targets;
        LatestValue<ControlStatus> status_slot;

        std::string control_error;
        std::thread control([&] {
            try {
                runControlLoop(settings, pan, tilt, targets, status_slot, g_running, &timings);
            } catch (const std::exception& e) {
                control_error = e.what();
                g_running = false;
            }
        });

        std::cout << "Control loop running for " << seconds << " s, mode " << mode
                  << " (SCHED_FIFO " << settings.priority << ").\n";

        // The main thread plays "Vision": a fake offset every 2 s in steps mode.
        const auto start = std::chrono::steady_clock::now();
        const auto end = start + std::chrono::seconds(seconds);
        auto next_step = start + std::chrono::seconds(1);
        int step = 0;
        std::int64_t published_capture_ns = 0;  // the fake "frame time" of the last step
        std::uint64_t status_seq = 0;
        ControlStatus status;
        while (g_running && std::chrono::steady_clock::now() < end) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (mode == "steps" && std::chrono::steady_clock::now() >= next_step) {
                const double sign = (step % 2 == 0) ? 1.0 : -1.0;
                // 200 px right/below -> +8 deg pan, -4 deg tilt; then back.
                published_capture_ns = monotonicNowNs();
                ControlCommand command;  // Kind::Track by default
                command.offset = PixelOffset{sign * 200.0, sign * 100.0};
                command.capture_ns = published_capture_ns;
                targets.publish(command);
                ++step;
                next_step += std::chrono::seconds(2);
            }
            // Report once per step: how long until Control used the new target (<= 20 ms).
            if (status_slot.takeNewer(status_seq, status) && published_capture_ns != 0 &&
                status.based_on_capture_ns == published_capture_ns) {
                std::cout << "step " << step << ": target used after " << std::fixed
                          << std::setprecision(3)
                          << (status.command_ns - status.based_on_capture_ns) / 1e6 << " ms\n";
                published_capture_ns = 0;
            }
        }
        g_running = false;
        control.join();  // the loop ends within one period
        status_slot.takeNewer(status_seq, status);  // the final counters

        if (!control_error.empty()) {
            std::cerr << "error: " << control_error << "\n";
            return 1;
        }

        // ---- Results ----
        std::vector<std::int64_t> periods;
        std::vector<std::int64_t> late;
        for (std::size_t i = 1; i < timings.size(); ++i) {  // [0] includes the start-up
            periods.push_back(timings[i].period_ns);
            late.push_back(timings[i].wake_late_ns);
        }
        std::cout << "\nticks: " << timings.size() << "  overruns: " << status.overruns
                  << "  PWM write errors: " << status.write_errors << "\n";
        if (!periods.empty()) {
            printStats("period    ", periods);
            printStats("wake late ", late);
        }
        std::cout << "FR-12: p99 of the period should be close to 20 ms; wake late shows the jitter.\n";
    } catch (const std::exception& e) {  // bad config, mlockall, PWM setup...
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    return 0;  // PwmChannel destructors have disabled both channels
}

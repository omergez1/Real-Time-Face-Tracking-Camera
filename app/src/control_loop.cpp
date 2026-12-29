#include "control_loop.hpp"

#include "angle_history.hpp"

#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>
#include <time.h>

#include <cerrno>
#include <system_error>

namespace {

constexpr std::int64_t kNsPerSecond = 1'000'000'000;

timespec toTimespec(std::int64_t ns) {
    timespec ts;
    ts.tv_sec = ns / kNsPerSecond;
    ts.tv_nsec = ns % kNsPerSecond;
    return ts;
}

// Sleep until an ABSOLUTE moment (TIMER_ABSTIME), not "for 20 ms": the time the loop body
// took is automatically left out, so the ticks don't drift.
// A signal (Ctrl+C) interrupts the sleep with EINTR; then we simply sleep again until the
// same moment. clock_nanosleep returns the error number (it doesn't set errno).
void sleepUntil(std::int64_t wake_ns) {
    const timespec wake = toTimespec(wake_ns);
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &wake, nullptr) == EINTR) {
    }
}

// Switch the calling thread to the real-time policy SCHED_FIFO: it runs before every
// normal thread and is only preempted by higher real-time priorities.
void makeRealTime(int priority) {
    sched_param param{};
    param.sched_priority = priority;
    const int err = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);
    if (err != 0) {
        throw std::system_error(err, std::generic_category(),
                                "pthread_setschedparam(SCHED_FIFO) (run as root?)");
    }
}

// Write a pulse only when it changed: holding still costs no system call.
void writeIfChanged(PwmChannel& pwm, int pulse_us, int& last_pulse_us, ControlStatus& status) {
    if (pulse_us == last_pulse_us) {
        return;
    }
    if (pwm.setPulseUs(pulse_us)) {
        last_pulse_us = pulse_us;
    } else {
        ++status.write_errors;  // no syslog() here (D-013); Vision sees the count
    }
}

}  // namespace

std::int64_t monotonicNowNs() {
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<std::int64_t>(now.tv_sec) * kNsPerSecond + now.tv_nsec;
}

void lockAllMemory() {
    if (mlockall(MCL_CURRENT | MCL_FUTURE) != 0) {
        throw std::system_error(errno, std::generic_category(), "mlockall (run as root?)");
    }
}

void runControlLoop(const ControlLoopSettings& settings, PwmChannel& pan, PwmChannel& tilt,
                    LatestValue<ControlCommand>& commands, LatestValue<ControlStatus>& status_slot,
                    const std::atomic<bool>& running, std::vector<TickTiming>* timings) {
    makeRealTime(settings.priority);

    // Angles in degrees: where we want to point (target) and where we are sending the
    // servo right now (commanded). Both start straight ahead / level.
    double target_pan = 0.0;
    double target_tilt = 0.0;
    double commanded_pan = 0.0;
    double commanded_tilt = 0.0;
    int last_pan_pulse = -1;  // -1 = nothing written yet, so the first tick always writes
    int last_tilt_pulse = -1;
    bool new_target_applied = false;

    std::uint64_t command_seq = 0;  // the sequence number of the last command we used
    ControlCommand command;
    std::uint64_t pending_goto_id = 0;  // a GoTo we are still moving to (0 = none, D-052)
    ControlStatus status;
    AngleHistory history;  // commanded angles of the last 32 ticks (D-050)

    std::int64_t next_wake_ns = monotonicNowNs();
    std::int64_t last_wake_ns = next_wake_ns;

    while (running.load()) {
        // ---- 1. Sleep until the next 20 ms mark ----
        next_wake_ns += settings.period_ns;
        sleepUntil(next_wake_ns);
        const std::int64_t now_ns = monotonicNowNs();

        // ---- 2. Measure (FR-12) ----
        const std::int64_t wake_late_ns = now_ns - next_wake_ns;
        status.period_ns = now_ns - last_wake_ns;
        last_wake_ns = now_ns;
        if (timings != nullptr && timings->size() < timings->capacity()) {
            timings->push_back({status.period_ns, wake_late_ns});  // fits: no allocation
        }
        // Woke more than a whole period late: skip the missed ticks instead of running
        // them back to back (D-047). The next tick is on the next future 20 ms mark.
        if (wake_late_ns >= settings.period_ns) {
            const std::int64_t missed = wake_late_ns / settings.period_ns;
            status.overruns += static_cast<std::uint64_t>(missed);
            next_wake_ns += missed * settings.period_ns;
        }

        // ---- 3. A NEW command? Track: correct the target once (D-007). GoTo: set it. ----
        if (commands.takeNewer(command_seq, command)) {
            if (command.kind == ControlCommand::Kind::GoTo) {
                // Search (D-052): an absolute angle, no P-control. Arrival is reported below.
                target_pan = clampAngle(settings.pan, command.pan_deg);
                target_tilt = clampAngle(settings.tilt, command.tilt_deg);
                pending_goto_id = command.goto_id;
            } else {
                // The offset is ~43 ms old: subtract what the camera has moved since that
                // frame was captured (D-050). Without a history entry that old, use it as is.
                double pan_then = commanded_pan;
                double tilt_then = commanded_tilt;
                history.anglesAt(command.capture_ns, pan_then, tilt_then);
                const PixelOffset remaining =
                    remainingOffset(command.offset, commanded_pan - pan_then,
                                    commanded_tilt - tilt_then, settings.control.deg_per_px);
                const AngleCorrection correction = correctionFor(
                    remaining, settings.image_width, settings.image_height, settings.control);
                // Correct from where the camera points NOW, not from the old target (D-049).
                // Adding to the target made it pile up: while the rate-limited camera was still
                // on its way, every new frame added its correction again -> windup, overshoot.
                target_pan = clampAngle(settings.pan, commanded_pan + correction.pan_deg);
                target_tilt = clampAngle(settings.tilt, commanded_tilt + correction.tilt_deg);
                status.based_on_capture_ns = command.capture_ns;
                new_target_applied = true;
                pending_goto_id = 0;  // tracking replaces any unfinished search move
            }
        }

        // ---- 4. One rate-limited step toward the target, then the pulses ----
        const double max_step = settings.control.max_step_deg;
        commanded_pan = stepToward(commanded_pan, target_pan, max_step);
        commanded_tilt = stepToward(commanded_tilt, target_tilt, max_step);
        writeIfChanged(pan, pulseForAngle(settings.pan, commanded_pan), last_pan_pulse, status);
        writeIfChanged(tilt, pulseForAngle(settings.tilt, commanded_tilt), last_tilt_pulse, status);
        history.record(monotonicNowNs(), commanded_pan, commanded_tilt);  // D-050
        // A GoTo is reached when both axes are exactly at the target (stepToward lands
        // exactly on it). Vision then waits for the camera to settle (FR-03, D-052).
        if (pending_goto_id != 0 && commanded_pan == target_pan && commanded_tilt == target_tilt) {
            status.arrived_goto_id = pending_goto_id;
            status.arrived_ns = monotonicNowNs();
            pending_goto_id = 0;
        }
        status.pan_deg = commanded_pan;
        status.tilt_deg = commanded_tilt;

        // ---- 5. Tell Vision what happened (it writes the log, D-013) ----
        if (new_target_applied) {
            status.command_ns = monotonicNowNs();  // first write based on that frame
            new_target_applied = false;
        }
        status_slot.publish(status);
    }
}

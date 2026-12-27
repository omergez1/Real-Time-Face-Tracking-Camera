// One hardware PWM channel, driven through the kernel's sysfs interface (D-005, D-029).
// Kernel documentation: Documentation/driver-api/pwm.rst, "Using PWMs with the sysfs interface".
#pragma once

#include <string>

// Returns the sysfs folder of the PWM chip whose device path contains `chip_match`,
// e.g. "/sys/class/pwm/pwmchip0" for "98000.pwm" (RP1 PWM0 on the Pi 5).
// Throws std::runtime_error if no such chip exists.
std::string findPwmChip(const std::string& sysfs_root, const std::string& chip_match);

// Owns one PWM channel for its whole lifetime (RAII):
//   constructor: export the channel, set the 20 ms period, enable it (no pulses yet: duty 0)
//   setPulseUs:  change the pulse width (called every 20 ms by the Control thread)
//   destructor:  disable the channel, so the servo stops receiving pulses
class PwmChannel {
public:
    static constexpr long kPeriodNs = 20'000'000;  // 20 ms = 50 Hz, what servos expect

    // Throws std::runtime_error if the chip or channel can't be set up.
    explicit PwmChannel(int channel,
                        const std::string& sysfs_root = "/sys/class/pwm",
                        const std::string& chip_match = "98000.pwm");
    ~PwmChannel();

    // Exactly one owner per channel: copying would disable the PWM and close
    // the file twice. So copying is forbidden.
    PwmChannel(const PwmChannel&) = delete;
    PwmChannel& operator=(const PwmChannel&) = delete;

    // Sets the pulse width in microseconds. Returns false if the value is outside
    // [0, period] or the write fails. Cheap: one pwrite() on an already open file.
    bool setPulseUs(int pulse_us);

private:
    std::string channel_dir_;  // e.g. /sys/class/pwm/pwmchip0/pwm0
    int duty_fd_ = -1;         // duty_cycle, kept open for fast updates
};

// servo_test: interactive tool to move one servo (Stage 2: calibration and angle test).
//
// Usage on the Pi:   servo_test pan  [config]   (GPIO12, PWM channel 0)
//                    servo_test tilt [config]   (GPIO13, PWM channel 1)
// config defaults to /etc/facetracker.conf (D-033).
//
// Commands (type one per line):
//   1400      a raw pulse in microseconds, only checked against 500..2500 us.
//             For calibration: it ignores the config limits on purpose (D-027).
//   a 30      an angle in degrees (+pan = right, +tilt = up, D-031). Goes through the
//             config: clamped to the axis limits, then turned into a pulse (D-032).
//   q         quit (the PWM is disabled; Ctrl+C does the same).
// It starts at 0 degrees (straight ahead / level) from the config.

#include "config.hpp"
#include "pwm_channel.hpp"
#include "servo_mapping.hpp"

#include <csignal>
#include <exception>
#include <iostream>
#include <string>

namespace {

constexpr const char* kDefaultConfigPath = "/etc/facetracker.conf";

// Ctrl+C would normally kill the program at once, and then the PwmChannel
// destructor would never run (the PWM would stay enabled). With this empty handler
// (installed without SA_RESTART) Ctrl+C only interrupts the blocking read of
// std::cin, the loop ends normally, and the destructor disables the channel.
void onSignal(int) {}

void installSignalHandlers()
{
    struct sigaction action {};
    action.sa_handler = onSignal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;  // no SA_RESTART: the interrupted read returns with an error
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
}

// Turns "1400" into 1400. Returns false for anything that isn't a whole number.
bool parsePulse(const std::string& text, int& pulse_us)
{
    try {
        std::size_t used = 0;
        pulse_us = std::stoi(text, &used);
        return used == text.size();  // reject "1400abc"
    } catch (const std::exception&) {
        return false;  // not a number at all, or too large for an int
    }
}

// Turns "30" or "-12.5" into a double. Returns false for anything else.
bool parseAngle(const std::string& text, double& angle_deg)
{
    try {
        std::size_t used = 0;
        angle_deg = std::stod(text, &used);
        return used == text.size();
    } catch (const std::exception&) {
        return false;
    }
}

// Sends the pulse and prints the result. Returns false if the write failed.
bool sendPulse(PwmChannel& pwm, const std::string& axis, int pulse_us)
{
    if (!pwm.setPulseUs(pulse_us)) {
        std::cout << "write failed\n";
        return false;
    }
    std::cout << axis << ": " << pulse_us << " us\n";
    return true;
}

// "a 60": clamp to the axis limits, convert to a pulse, send it.
void handleAngle(PwmChannel& pwm, const std::string& axis, const ServoCalibration& cal,
                 const std::string& text)
{
    double requested = 0.0;
    if (!parseAngle(text, requested)) {
        std::cout << "not an angle: '" << text << "'\n";
        return;
    }
    const double clamped = clampAngle(cal, requested);
    if (clamped != requested) {
        std::cout << requested << " deg is outside " << cal.min_angle_deg << " ... "
                  << cal.max_angle_deg << ", clamped to " << clamped << " deg\n";
    }
    std::cout << clamped << " deg -> ";
    sendPulse(pwm, axis, pulseForAngle(cal, clamped));
}

// "1400": raw pulse for calibration, only checked against the servo's full travel.
void handlePulse(PwmChannel& pwm, const std::string& axis, const std::string& text)
{
    int requested = 0;
    if (!parsePulse(text, requested)) {
        std::cout << "not a number: '" << text << "' (pulse in us, 'a <deg>' or q)\n";
        return;
    }
    if (requested < kMinSafePulseUs || requested > kMaxSafePulseUs) {
        std::cout << "refused: " << requested << " us is outside " << kMinSafePulseUs << ".."
                  << kMaxSafePulseUs << "\n";
        return;
    }
    sendPulse(pwm, axis, requested);
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc < 2 || argc > 3 ||
        (std::string(argv[1]) != "pan" && std::string(argv[1]) != "tilt")) {
        std::cerr << "usage: " << argv[0] << " pan|tilt [config]\n";
        return 2;
    }
    const std::string axis = argv[1];
    const int channel = (axis == "pan") ? 0 : 1;
    const std::string config_path = (argc == 3) ? argv[2] : kDefaultConfigPath;

    installSignalHandlers();

    try {
        // Config first: a broken file stops the tool before anything moves (D-033).
        bool used_defaults = false;
        const Config config = loadConfig(config_path, used_defaults);
        if (used_defaults) {
            std::cout << "warning: " << config_path << " not found, using built-in defaults\n";
        }
        const ServoCalibration& cal = (axis == "pan") ? config.pan : config.tilt;
        std::cout << axis << " limits: " << cal.min_angle_deg << " ... " << cal.max_angle_deg
                  << " deg = " << pulseForAngle(cal, cal.min_angle_deg) << " ... "
                  << pulseForAngle(cal, cal.max_angle_deg) << " us\n";

        PwmChannel pwm(channel);  // setup: find chip, export, period, enable (D-029)

        std::cout << "0 deg -> ";
        if (!sendPulse(pwm, axis, pulseForAngle(cal, 0.0))) {
            return 1;
        }
        std::cout << "Type a pulse in us, 'a <deg>' for an angle, or q to quit.\n";

        std::string line;
        while (true) {
            std::cout << "> " << std::flush;
            if (!std::getline(std::cin, line)) {
                break;  // Ctrl+C, Ctrl+D or SIGTERM
            }
            if (line == "q") {
                break;
            }
            if (line.rfind("a ", 0) == 0) {  // starts with "a "
                handleAngle(pwm, axis, cal, line.substr(2));
            } else {
                handlePulse(pwm, axis, line);
            }
        }
        std::cout << "\nDisabling PWM.\n";
    } catch (const std::exception& e) {  // bad config, no PWM chip, export error...
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    return 0;  // the PwmChannel destructor has already run here (end of the try block)
}

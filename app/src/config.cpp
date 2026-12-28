#include "config.hpp"

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace {

// Removes spaces and tabs at both ends: "  pan.min_angle_deg " -> "pan.min_angle_deg".
std::string trim(const std::string& text)
{
    const char* const kSpace = " \t\r";  // \r: the file may have been edited on Windows
    const std::size_t first = text.find_first_not_of(kSpace);
    if (first == std::string::npos) {
        return "";  // only spaces
    }
    const std::size_t last = text.find_last_not_of(kSpace);
    return text.substr(first, last - first + 1);
}

// Prints a number without trailing zeros (45, not 45.000000) for error messages.
std::string formatNumber(double value)
{
    std::ostringstream out;
    out << value;
    return out.str();
}

// "2500" -> 2500. Throws for "", "abc", "12x" and numbers too large for an int.
int parseInt(const std::string& text)
{
    std::size_t used = 0;
    int value = 0;
    try {
        value = std::stoi(text, &used);
    } catch (const std::exception&) {
        throw std::runtime_error("'" + text + "' is not a whole number");
    }
    if (used != text.size()) {
        throw std::runtime_error("'" + text + "' is not a whole number");
    }
    return value;
}

// "-30" or "42.5" -> a double. Throws like parseInt.
double parseDouble(const std::string& text)
{
    std::size_t used = 0;
    double value = 0.0;
    try {
        value = std::stod(text, &used);
    } catch (const std::exception&) {
        throw std::runtime_error("'" + text + "' is not a number");
    }
    if (used != text.size()) {
        throw std::runtime_error("'" + text + "' is not a number");
    }
    return value;
}

// Stores one value in the matching field. Throws for an unknown key.
// A plain list of ifs: easy to read, and adding a setting later is one more line.
void applySetting(Config& config, const std::string& key, const std::string& value)
{
    if      (key == "pan.pulse_at_zero_us")     config.pan.pulse_at_zero_us     = parseInt(value);
    else if (key == "pan.pulse_at_plus45_us")   config.pan.pulse_at_plus45_us   = parseInt(value);
    else if (key == "pan.min_angle_deg")        config.pan.min_angle_deg        = parseDouble(value);
    else if (key == "pan.max_angle_deg")        config.pan.max_angle_deg        = parseDouble(value);
    else if (key == "tilt.pulse_at_zero_us")    config.tilt.pulse_at_zero_us    = parseInt(value);
    else if (key == "tilt.pulse_at_plus45_us")  config.tilt.pulse_at_plus45_us  = parseInt(value);
    else if (key == "tilt.min_angle_deg")       config.tilt.min_angle_deg       = parseDouble(value);
    else if (key == "tilt.max_angle_deg")       config.tilt.max_angle_deg       = parseDouble(value);
    else if (key == "detector.input_width")     config.detector.input_width     = parseInt(value);
    else if (key == "detector.score_threshold")
        config.detector.score_threshold = static_cast<float>(parseDouble(value));
    else throw std::runtime_error("unknown key '" + key + "'");
}

}  // namespace

Config defaultConfig()
{
    Config config;
    // D-032, D-034. Pan: centred at 1500 us, limits +-85 deg (2444 ... 556 us).
    config.pan.pulse_at_zero_us = 1500;
    config.pan.pulse_at_plus45_us = 1000;  // smaller pulse = right (D-031)
    config.pan.min_angle_deg = -85.0;
    config.pan.max_angle_deg = 85.0;
    // D-032, D-034. Tilt: level (0 deg) at 1200 us, limits -30 (down) ... +45 (up) = 1533 ... 700 us.
    config.tilt.pulse_at_zero_us = 1200;
    config.tilt.pulse_at_plus45_us = 700;  // smaller pulse = up (D-031)
    config.tilt.min_angle_deg = -30.0;
    config.tilt.max_angle_deg = 45.0;
    // D-040: 320x240 (about 5x faster than 640x480, found a face at ~1.5-2 m);
    // D-039: threshold 0.8. Final values are chosen in the system test (Stage 7).
    config.detector.input_width = 320;
    config.detector.score_threshold = 0.8f;
    return config;
}

void validateServo(const ServoCalibration& cal, const std::string& axis)
{
    if (cal.pulse_at_zero_us == cal.pulse_at_plus45_us) {
        throw std::runtime_error(axis + ": pulse_at_zero_us and pulse_at_plus45_us must differ");
    }
    if (cal.min_angle_deg < -90.0 || cal.max_angle_deg > 90.0) {
        throw std::runtime_error(axis + ": angle limits must be within -90 ... 90");
    }
    if (!(cal.min_angle_deg < cal.max_angle_deg)) {  // also catches NaN ("nan" parses as a number)
        throw std::runtime_error(axis + ": min_angle_deg (" + formatNumber(cal.min_angle_deg) +
                                 ") must be less than max_angle_deg (" +
                                 formatNumber(cal.max_angle_deg) + ")");
    }
    // The real safety check: the pulses the servo will actually get at the two limits.
    const int limit_pulses[] = {pulseForAngle(cal, cal.min_angle_deg),
                                pulseForAngle(cal, cal.max_angle_deg)};
    for (const int pulse : limit_pulses) {
        if (pulse < kMinSafePulseUs || pulse > kMaxSafePulseUs) {
            throw std::runtime_error(axis + ": an angle limit gives " + std::to_string(pulse) +
                                     " us, outside " + std::to_string(kMinSafePulseUs) + " ... " +
                                     std::to_string(kMaxSafePulseUs) + " us");
        }
    }
}

void validateDetector(const DetectorSettings& detector)
{
    const int width = detector.input_width;
    if (width < kMinDetectorWidth || width > kMaxDetectorWidth) {
        throw std::runtime_error("detector: input_width (" + std::to_string(width) +
                                 ") must be between " + std::to_string(kMinDetectorWidth) +
                                 " and " + std::to_string(kMaxDetectorWidth));
    }
    if (width % 4 != 0) {  // so that the height, width * 3/4, is a whole number
        throw std::runtime_error("detector: input_width (" + std::to_string(width) +
                                 ") must be a multiple of 4");
    }
    const float threshold = detector.score_threshold;
    if (!(threshold > 0.0f && threshold <= 1.0f)) {  // written this way to catch NaN too
        throw std::runtime_error("detector: score_threshold (" + formatNumber(threshold) +
                                 ") must be greater than 0 and at most 1");
    }
}

Config parseConfig(std::istream& text)
{
    Config config = defaultConfig();  // every key the file doesn't set keeps its default
    std::set<std::string> seen_keys;  // to catch a key written twice
    std::string line;
    int line_number = 0;

    while (std::getline(text, line)) {
        ++line_number;
        try {
            const std::string content = trim(line.substr(0, line.find('#')));  // drop the comment
            if (content.empty()) {
                continue;  // empty or comment-only line
            }
            const std::size_t equals = content.find('=');
            if (equals == std::string::npos) {
                throw std::runtime_error("expected 'key = value'");
            }
            const std::string key = trim(content.substr(0, equals));
            const std::string value = trim(content.substr(equals + 1));
            if (!seen_keys.insert(key).second) {  // insert() reports false if already there
                throw std::runtime_error("key '" + key + "' appears twice");
            }
            applySetting(config, key, value);
        } catch (const std::runtime_error& e) {
            // Add the line number, so the customer knows where to look.
            throw std::runtime_error("line " + std::to_string(line_number) + ": " + e.what());
        }
    }

    // Check the final combination (file values + defaults together).
    validateServo(config.pan, "pan");
    validateServo(config.tilt, "tilt");
    validateDetector(config.detector);
    return config;
}

Config loadConfig(const std::string& path, bool& used_defaults)
{
    if (!std::filesystem::exists(path)) {
        used_defaults = true;
        return defaultConfig();
    }
    used_defaults = false;

    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error(path + ": cannot be read");
    }
    try {
        return parseConfig(file);
    } catch (const std::runtime_error& e) {
        throw std::runtime_error(path + ": " + e.what());
    }
}

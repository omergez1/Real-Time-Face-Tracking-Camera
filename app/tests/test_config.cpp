// Unit tests for the config file reader (D-033).
#include "config.hpp"

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

// parseConfig() reads from a stream; a string stream lets the tests use plain text.
Config parse(const std::string& text)
{
    std::istringstream stream(text);
    return parseConfig(stream);
}

// Runs parse() and returns the exception message ("" if nothing was thrown).
std::string errorFor(const std::string& text)
{
    try {
        parse(text);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return "";
}

}  // namespace

TEST(Config, DefaultsAreSafeAndMatchCalibration)
{
    const Config config = defaultConfig();
    EXPECT_NO_THROW(validateServo(config.pan, "pan"));
    EXPECT_NO_THROW(validateServo(config.tilt, "tilt"));
    // D-032: pan centre 1500 us, tilt level at 1200 us, tilt limits 700 / 1533 us.
    EXPECT_EQ(pulseForAngle(config.pan, 0.0), 1500);
    EXPECT_EQ(pulseForAngle(config.tilt, 0.0), 1200);
    EXPECT_EQ(pulseForAngle(config.tilt, 45.0), 700);
    EXPECT_EQ(pulseForAngle(config.tilt, -30.0), 1533);
}

TEST(Config, EmptyTextGivesDefaults)
{
    const Config config = parse("");
    EXPECT_EQ(config.tilt.pulse_at_zero_us, defaultConfig().tilt.pulse_at_zero_us);
    EXPECT_DOUBLE_EQ(config.pan.max_angle_deg, defaultConfig().pan.max_angle_deg);
}

TEST(Config, ReadsValuesIgnoringCommentsAndSpaces)
{
    const Config config = parse(
        "# a comment line\n"
        "\n"
        "   pan.max_angle_deg   =   60   # trailing comment\n"
        "tilt.min_angle_deg=-20\n"
        "tilt.pulse_at_plus45_us = 750\r\n");  // a Windows line end
    EXPECT_DOUBLE_EQ(config.pan.max_angle_deg, 60.0);
    EXPECT_DOUBLE_EQ(config.tilt.min_angle_deg, -20.0);
    EXPECT_EQ(config.tilt.pulse_at_plus45_us, 750);
}

TEST(Config, MissingKeyKeepsDefault)
{
    const Config config = parse("tilt.max_angle_deg = 40\n");
    EXPECT_DOUBLE_EQ(config.tilt.max_angle_deg, 40.0);
    EXPECT_DOUBLE_EQ(config.tilt.min_angle_deg, -30.0);    // untouched default
    EXPECT_EQ(config.pan.pulse_at_zero_us, 1500);          // untouched default
}

TEST(Config, UnknownKeyIsAnErrorWithLineNumber)
{
    EXPECT_EQ(errorFor("# typo below\ntilt.max_angel_deg = 40\n"),
              "line 2: unknown key 'tilt.max_angel_deg'");
}

TEST(Config, LineWithoutEqualsIsAnError)
{
    EXPECT_EQ(errorFor("pan.max_angle_deg 60\n"), "line 1: expected 'key = value'");
}

TEST(Config, BadNumbersAreErrors)
{
    EXPECT_EQ(errorFor("pan.max_angle_deg = abc\n"), "line 1: 'abc' is not a number");
    EXPECT_EQ(errorFor("pan.pulse_at_plus45_us = 12x\n"), "line 1: '12x' is not a whole number");
    EXPECT_EQ(errorFor("pan.pulse_at_plus45_us = 1.5\n"), "line 1: '1.5' is not a whole number");
    EXPECT_EQ(errorFor("pan.pulse_at_plus45_us =\n"), "line 1: '' is not a whole number");
}

TEST(Config, DuplicateKeyIsAnError)
{
    EXPECT_EQ(errorFor("pan.max_angle_deg = 60\npan.max_angle_deg = 70\n"),
              "line 2: key 'pan.max_angle_deg' appears twice");
}

TEST(Config, LimitGivingUnsafePulseIsAnError)
{
    // Tilt +80 deg would need 311 us: below the servo's 500 us end.
    EXPECT_EQ(errorFor("tilt.max_angle_deg = 80\n"),
              "tilt: an angle limit gives 311 us, outside 500 ... 2500 us");
}

TEST(Config, MinNotBelowMaxIsAnError)
{
    EXPECT_EQ(errorFor("tilt.min_angle_deg = 50\n"),
              "tilt: min_angle_deg (50) must be less than max_angle_deg (45)");
    EXPECT_NE(errorFor("pan.min_angle_deg = nan\n"), "");  // NaN is refused too
}

TEST(Config, AngleOutsideNinetyIsAnError)
{
    EXPECT_EQ(errorFor("pan.max_angle_deg = 95\n"), "pan: angle limits must be within -90 ... 90");
}

TEST(Config, EqualPulsesAreAnError)
{
    EXPECT_EQ(errorFor("pan.pulse_at_plus45_us = 1500\n"),
              "pan: pulse_at_zero_us and pulse_at_plus45_us must differ");
}

TEST(Config, DetectorDefaults)
{
    const Config config = defaultConfig();
    EXPECT_EQ(config.detector.input_width, 320);           // D-040
    EXPECT_FLOAT_EQ(config.detector.score_threshold, 0.8f);  // D-039
    EXPECT_NO_THROW(validateDetector(config.detector));
}

TEST(Config, ReadsDetectorSettings)
{
    const Config config = parse("detector.input_width = 640\ndetector.score_threshold = 0.85\n");
    EXPECT_EQ(config.detector.input_width, 640);
    EXPECT_FLOAT_EQ(config.detector.score_threshold, 0.85f);
}

TEST(Config, DetectorWidthOutsideRangeIsAnError)
{
    EXPECT_EQ(errorFor("detector.input_width = 1000\n"),
              "detector: input_width (1000) must be between 160 and 640");
    EXPECT_EQ(errorFor("detector.input_width = 100\n"),
              "detector: input_width (100) must be between 160 and 640");
    EXPECT_EQ(errorFor("detector.input_width = 322\n"),
              "detector: input_width (322) must be a multiple of 4");
    EXPECT_EQ(errorFor("detector.input_width = 320.5\n"),
              "line 1: '320.5' is not a whole number");
}

TEST(Config, DetectorThresholdOutsideRangeIsAnError)
{
    EXPECT_EQ(errorFor("detector.score_threshold = 0\n"),
              "detector: score_threshold (0) must be greater than 0 and at most 1");
    EXPECT_EQ(errorFor("detector.score_threshold = 1.5\n"),
              "detector: score_threshold (1.5) must be greater than 0 and at most 1");
    EXPECT_NE(errorFor("detector.score_threshold = nan\n"), "");
    EXPECT_EQ(errorFor("detector.score_threshold = 1\n"), "");  // 1 is allowed
}

TEST(Config, MissingFileGivesDefaults)
{
    bool used_defaults = false;
    const Config config = loadConfig("/nonexistent/facetracker.conf", used_defaults);
    EXPECT_TRUE(used_defaults);
    EXPECT_EQ(config.tilt.pulse_at_zero_us, 1200);
}

TEST(Config, ReadsRealFileAndNamesItInErrors)
{
    char dir_template[] = "/tmp/config_test_XXXXXX";
    ASSERT_NE(mkdtemp(dir_template), nullptr);
    const std::string path = std::string(dir_template) + "/facetracker.conf";

    std::ofstream(path) << "pan.max_angle_deg = 70\n";
    bool used_defaults = true;
    EXPECT_DOUBLE_EQ(loadConfig(path, used_defaults).pan.max_angle_deg, 70.0);
    EXPECT_FALSE(used_defaults);

    std::ofstream(path) << "bad line\n";  // overwrite with a broken file
    try {
        loadConfig(path, used_defaults);
        ADD_FAILURE() << "expected an exception";
    } catch (const std::runtime_error& e) {
        EXPECT_EQ(std::string(e.what()), path + ": line 1: expected 'key = value'");
    }
    std::filesystem::remove_all(dir_template);
}

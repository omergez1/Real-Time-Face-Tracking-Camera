// Unit tests for servo_mapping (D-028). Run with: ctest --test-dir build
#include "servo_mapping.hpp"

#include <gtest/gtest.h>
#include <limits>

namespace {

// Datasheet values for the MG90S: 1500 us = 0 deg, 2000 us = +45 deg (11.1 us per degree).
constexpr ServoCalibration kFullRange{1500, 2000, -90.0, 90.0};

// Same servo, but the bracket only allows +-60 deg.
constexpr ServoCalibration kLimited{1500, 2000, -60.0, 60.0};

}  // namespace

TEST(ServoMapping, ZeroGivesZeroPulse)
{
    EXPECT_EQ(pulseForAngle(kFullRange, 0.0), 1500);
}

TEST(ServoMapping, PlusFortyFiveGivesItsPulse)
{
    EXPECT_EQ(pulseForAngle(kFullRange, 45.0), 2000);
}

TEST(ServoMapping, IsLinearBeyondTheMeasuredPoints)
{
    EXPECT_EQ(pulseForAngle(kFullRange, -45.0), 1000);
    EXPECT_EQ(pulseForAngle(kFullRange, 90.0), 2500);
    EXPECT_EQ(pulseForAngle(kFullRange, -90.0), 500);
    // 500 us / 45 deg = 11.1 us per degree (CLAUDE.md section 6)
    EXPECT_EQ(pulseForAngle(kFullRange, 1.0), 1511);
}

TEST(ServoMapping, ClampsAboveMaxAngle)
{
    // 90 deg is outside the bracket's range: the pulse for +60 deg is sent instead.
    // 1500 + 60 * (500 / 45) = 2166.67 -> 2167
    EXPECT_EQ(pulseForAngle(kLimited, 90.0), 2167);
    EXPECT_EQ(pulseForAngle(kLimited, 1000.0), 2167);
}

TEST(ServoMapping, ClampsBelowMinAngle)
{
    // 1500 - 60 * (500 / 45) = 833.33 -> 833
    EXPECT_EQ(pulseForAngle(kLimited, -90.0), 833);
    EXPECT_EQ(pulseForAngle(kLimited, -1000.0), 833);
}

TEST(ServoMapping, NaNGoesToZero)
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(pulseForAngle(kFullRange, nan), 1500);
}

TEST(ServoMapping, ReversedServoHasSmallerPulseAtPlus45)
{
    // Like our pan servo (D-031): + angle needs a smaller pulse.
    constexpr ServoCalibration reversed{1500, 1000, -90.0, 90.0};
    EXPECT_EQ(pulseForAngle(reversed, 45.0), 1000);
    EXPECT_EQ(pulseForAngle(reversed, -45.0), 2000);
}

TEST(ServoMapping, ZeroNotAtDatasheetCentre)
{
    // Like our tilt servo (D-032): level at 1200 us, horn a tooth or two off.
    constexpr ServoCalibration tilt{1200, 700, -30.0, 45.0};
    EXPECT_EQ(pulseForAngle(tilt, 0.0), 1200);
    EXPECT_EQ(pulseForAngle(tilt, 45.0), 700);
    EXPECT_EQ(pulseForAngle(tilt, -30.0), 1533);
}

TEST(ServoClamp, KeepsAnglesInsideTheRange)
{
    EXPECT_DOUBLE_EQ(clampAngle(kLimited, 30.0), 30.0);
    EXPECT_DOUBLE_EQ(clampAngle(kLimited, 75.0), 60.0);
    EXPECT_DOUBLE_EQ(clampAngle(kLimited, -75.0), -60.0);
}

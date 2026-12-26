// Unit tests for servo_mapping (D-028). Run with: ctest --test-dir build
#include "servo_mapping.hpp"

#include <gtest/gtest.h>
#include <limits>

namespace {

// Datasheet values for the MG90S: 500 us = -90 deg, 2500 us = +90 deg.
constexpr ServoCalibration kFullRange{500, 2500, -90.0, 90.0};

// Same servo, but the bracket only allows +-60 deg.
constexpr ServoCalibration kLimited{500, 2500, -60.0, 60.0};

}  // namespace

TEST(ServoMapping, CentreGivesMiddlePulse)
{
    EXPECT_EQ(pulseForAngle(kFullRange, 0.0), 1500);
}

TEST(ServoMapping, EndsGiveCalibratedPulses)
{
    EXPECT_EQ(pulseForAngle(kFullRange, -90.0), 500);
    EXPECT_EQ(pulseForAngle(kFullRange, 90.0), 2500);
}

TEST(ServoMapping, IsLinearBetweenTheEnds)
{
    EXPECT_EQ(pulseForAngle(kFullRange, 45.0), 2000);
    EXPECT_EQ(pulseForAngle(kFullRange, -45.0), 1000);
    // 2000 us / 180 deg = 11.1 us per degree (CLAUDE.md section 6)
    EXPECT_EQ(pulseForAngle(kFullRange, 1.0), 1511);
}

TEST(ServoMapping, ClampsAboveMaxAngle)
{
    // 90 deg is outside the bracket's range: the pulse for +60 deg is sent instead.
    // 500 + (150/180) * 2000 = 2166.67 -> 2167
    EXPECT_EQ(pulseForAngle(kLimited, 90.0), 2167);
    EXPECT_EQ(pulseForAngle(kLimited, 1000.0), 2167);
}

TEST(ServoMapping, ClampsBelowMinAngle)
{
    // 500 + (30/180) * 2000 = 833.33 -> 833
    EXPECT_EQ(pulseForAngle(kLimited, -90.0), 833);
    EXPECT_EQ(pulseForAngle(kLimited, -1000.0), 833);
}

TEST(ServoMapping, NaNGoesToCentre)
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(pulseForAngle(kFullRange, nan), 1500);
}

TEST(ServoMapping, ReversedServoIsCalibratedBySwappingPulses)
{
    constexpr ServoCalibration reversed{2500, 500, -90.0, 90.0};
    EXPECT_EQ(pulseForAngle(reversed, 45.0), 1000);
    EXPECT_EQ(pulseForAngle(reversed, -45.0), 2000);
}

TEST(ServoMapping, UsesMeasuredPulsesNotDatasheet)
{
    // A real servo measured at 600 us (-90) and 2400 us (+90): centre is still the midpoint.
    constexpr ServoCalibration measured{600, 2400, -90.0, 90.0};
    EXPECT_EQ(pulseForAngle(measured, 0.0), 1500);
    EXPECT_EQ(pulseForAngle(measured, 90.0), 2400);
}

TEST(ServoClamp, KeepsAnglesInsideTheRange)
{
    EXPECT_DOUBLE_EQ(clampAngle(kLimited, 30.0), 30.0);
    EXPECT_DOUBLE_EQ(clampAngle(kLimited, 75.0), 60.0);
    EXPECT_DOUBLE_EQ(clampAngle(kLimited, -75.0), -60.0);
}

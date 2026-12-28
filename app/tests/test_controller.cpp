// Unit tests for the control math (controller.hpp, D-042).
#include "controller.hpp"

#include <gtest/gtest.h>

namespace {

constexpr int kWidth = 640;
constexpr int kHeight = 480;  // dead zone: +-64 px in x, +-48 px in y

// A face box whose centre is at (cx, cy) in the full frame.
Face faceCentredAt(float cx, float cy, float width = 60.0f) {
    const float height = 1.3f * width;
    Face face;
    face.x = cx - width / 2.0f;
    face.y = cy - height / 2.0f;
    face.width = width;
    face.height = height;
    face.score = 0.9f;
    return face;
}

AngleCorrection correctionForOffset(double dx, double dy) {
    return correctionFor(PixelOffset{dx, dy}, kWidth, kHeight, ControlSettings{});
}

}  // namespace

// ---- offsetFromCentre ----

TEST(Controller, FaceInTheMiddleHasZeroOffset) {
    const PixelOffset offset = offsetFromCentre(faceCentredAt(320, 240), kWidth, kHeight);
    EXPECT_DOUBLE_EQ(offset.dx, 0.0);
    EXPECT_DOUBLE_EQ(offset.dy, 0.0);
}

TEST(Controller, OffsetIsPositiveToTheRightAndBelow) {
    const PixelOffset offset = offsetFromCentre(faceCentredAt(420, 300), kWidth, kHeight);
    EXPECT_DOUBLE_EQ(offset.dx, 100.0);  // right of centre
    EXPECT_DOUBLE_EQ(offset.dy, 60.0);   // below centre (image y grows downward)
}

// ---- correctionFor: dead zone ----

TEST(Controller, InsideDeadZoneGivesNoCorrection) {
    const AngleCorrection c = correctionForOffset(60, -45);
    EXPECT_DOUBLE_EQ(c.pan_deg, 0.0);
    EXPECT_DOUBLE_EQ(c.tilt_deg, 0.0);
}

TEST(Controller, ExactlyAtDeadZoneEdgeGivesNoCorrection) {
    const AngleCorrection c = correctionForOffset(64, 48);
    EXPECT_DOUBLE_EQ(c.pan_deg, 0.0);
    EXPECT_DOUBLE_EQ(c.tilt_deg, 0.0);
}

TEST(Controller, OutsideDeadZoneCorrectsTheFullOffset) {
    // Hard dead zone: 0.04 x 100 = 4 deg, not 0.04 x (100 - 64).
    EXPECT_DOUBLE_EQ(correctionForOffset(100, 0).pan_deg, 4.0);
}

TEST(Controller, EachAxisHasItsOwnDeadZone) {
    // dx far outside, dy inside: only pan moves.
    const AngleCorrection c = correctionForOffset(200, 30);
    EXPECT_DOUBLE_EQ(c.pan_deg, 8.0);
    EXPECT_DOUBLE_EQ(c.tilt_deg, 0.0);
}

// ---- correctionFor: signs (D-031) ----

TEST(Controller, FaceRightTurnsRightAndFaceLeftTurnsLeft) {
    EXPECT_GT(correctionForOffset(100, 0).pan_deg, 0.0);
    EXPECT_LT(correctionForOffset(-100, 0).pan_deg, 0.0);
}

TEST(Controller, FaceBelowLooksDownAndFaceAboveLooksUp) {
    EXPECT_DOUBLE_EQ(correctionForOffset(0, 100).tilt_deg, -4.0);  // below -> tilt down
    EXPECT_DOUBLE_EQ(correctionForOffset(0, -100).tilt_deg, 4.0);  // above -> tilt up
}

// ---- stepToward: rate limit ----

TEST(Controller, SmallDifferenceIsReachedInOneStep) {
    EXPECT_DOUBLE_EQ(stepToward(10.0, 11.5, 2.0), 11.5);
}

TEST(Controller, BigJumpArrivesInStepsWithoutOvershoot) {
    double angle = 0.0;
    angle = stepToward(angle, 5.0, 2.0);
    EXPECT_DOUBLE_EQ(angle, 2.0);
    angle = stepToward(angle, 5.0, 2.0);
    EXPECT_DOUBLE_EQ(angle, 4.0);
    angle = stepToward(angle, 5.0, 2.0);
    EXPECT_DOUBLE_EQ(angle, 5.0);  // last step is only 1 deg
    angle = stepToward(angle, 5.0, 2.0);
    EXPECT_DOUBLE_EQ(angle, 5.0);  // stays there
}

TEST(Controller, StepsWorkInTheNegativeDirection) {
    EXPECT_DOUBLE_EQ(stepToward(0.0, -10.0, 2.0), -2.0);
    EXPECT_DOUBLE_EQ(stepToward(-9.0, -10.0, 2.0), -10.0);
}

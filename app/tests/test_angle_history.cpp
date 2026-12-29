// Unit tests for the angle history and the latency compensation (D-050).
#include "angle_history.hpp"
#include "controller.hpp"

#include <gtest/gtest.h>

namespace {
constexpr std::int64_t kTick = 20'000'000;  // 20 ms in ns
}

TEST(AngleHistory, EmptyHistoryKnowsNothing) {
    AngleHistory history;
    double pan = -1.0;
    double tilt = -1.0;
    EXPECT_FALSE(history.anglesAt(1000, pan, tilt));
    EXPECT_DOUBLE_EQ(pan, -1.0);  // untouched
}

TEST(AngleHistory, FindsTheTickAtOrBeforeTheTime) {
    AngleHistory history;
    history.record(1 * kTick, 2.0, -1.0);
    history.record(2 * kTick, 4.0, -2.0);
    history.record(3 * kTick, 6.0, -3.0);
    double pan = 0.0;
    double tilt = 0.0;
    EXPECT_TRUE(history.anglesAt(2 * kTick, pan, tilt));         // exactly at a tick
    EXPECT_DOUBLE_EQ(pan, 4.0);
    EXPECT_TRUE(history.anglesAt(2 * kTick + kTick / 2, pan, tilt));  // between ticks: earlier one
    EXPECT_DOUBLE_EQ(pan, 4.0);
    EXPECT_DOUBLE_EQ(tilt, -2.0);
    EXPECT_TRUE(history.anglesAt(10 * kTick, pan, tilt));        // after the newest: the newest
    EXPECT_DOUBLE_EQ(pan, 6.0);
}

TEST(AngleHistory, TimeOlderThanEverythingIsUnknown) {
    AngleHistory history;
    history.record(5 * kTick, 1.0, 1.0);
    double pan = 0.0;
    double tilt = 0.0;
    EXPECT_FALSE(history.anglesAt(4 * kTick, pan, tilt));
}

TEST(AngleHistory, OldestEntriesAreOverwritten) {
    AngleHistory history;
    const int total = static_cast<int>(AngleHistory::kSize) + 10;  // wraps around
    for (int i = 1; i <= total; ++i) {
        history.record(i * kTick, i, 0.0);
    }
    double pan = 0.0;
    double tilt = 0.0;
    EXPECT_FALSE(history.anglesAt(10 * kTick, pan, tilt));  // overwritten: too old now
    EXPECT_TRUE(history.anglesAt(11 * kTick, pan, tilt));   // the oldest one kept
    EXPECT_DOUBLE_EQ(pan, 11.0);
    EXPECT_TRUE(history.anglesAt(total * kTick, pan, tilt));
    EXPECT_DOUBLE_EQ(pan, total);
}

// ---- remainingOffset (in controller.hpp) ----

TEST(RemainingOffset, NoMovementLeavesTheOffset) {
    const PixelOffset r = remainingOffset(PixelOffset{100.0, -50.0}, 0.0, 0.0, 0.09);
    EXPECT_DOUBLE_EQ(r.dx, 100.0);
    EXPECT_DOUBLE_EQ(r.dy, -50.0);
}

TEST(RemainingOffset, PanningRightUsesUpPartOfARightOffset) {
    // Face 100 px right; the camera already turned 4.5 deg right = 50 px -> 50 px left.
    EXPECT_NEAR(remainingOffset(PixelOffset{100.0, 0.0}, 4.5, 0.0, 0.09).dx, 50.0, 1e-9);
}

TEST(RemainingOffset, TiltingDownUsesUpPartOfABelowOffset) {
    // Face 100 px below; the camera already tilted 4.5 deg DOWN (-4.5) -> 50 px left.
    EXPECT_NEAR(remainingOffset(PixelOffset{0.0, 100.0}, 0.0, -4.5, 0.09).dy, 50.0, 1e-9);
}

TEST(RemainingOffset, MovingTooFarFlipsTheSide) {
    // The camera passed the face: what's left is on the other side (it will correct back).
    EXPECT_NEAR(remainingOffset(PixelOffset{30.0, 0.0}, 4.5, 0.0, 0.09).dx, -20.0, 1e-9);
}

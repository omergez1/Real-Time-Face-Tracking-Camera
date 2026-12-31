// Unit tests for target selection (FR-05, D-041).
#include "target_selector.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <vector>

namespace {

// A face with its centre at (cx, cy) and the given size, which reads easier in tests
// than the top-left corner.
Face faceAt(float cx, float cy, float width, float height = -1.0f, float score = 0.9f)
{
    if (height < 0.0f) {
        height = width * 1.3f;  // faces are a bit taller than wide
    }
    Face face;
    face.x = cx - width / 2.0f;
    face.y = cy - height / 2.0f;
    face.width = width;
    face.height = height;
    face.score = score;
    return face;
}

}  // namespace

TEST(TargetSelector, NoFacesGiveNoTarget)
{
    EXPECT_FALSE(selectTarget({}, std::nullopt).has_value());
    EXPECT_FALSE(selectTarget({}, faceAt(320, 240, 60)).has_value());
}

TEST(TargetSelector, WithoutTargetTakesLargestFace)
{
    const std::vector<Face> faces = {faceAt(100, 200, 40), faceAt(400, 220, 90),
                                     faceAt(550, 100, 60)};
    const std::optional<Face> chosen = selectTarget(faces, std::nullopt);
    ASSERT_TRUE(chosen.has_value());
    EXPECT_FLOAT_EQ(chosen->width, 90.0f);
}

TEST(TargetSelector, KeepsCurrentTargetEvenIfAnotherFaceIsLarger)
{
    const Face current = faceAt(200, 240, 50);
    // The target moved 10 px; a larger face (another person) is elsewhere in the image.
    const std::vector<Face> faces = {faceAt(500, 240, 120), faceAt(210, 240, 50)};
    const std::optional<Face> chosen = selectTarget(faces, current);
    ASSERT_TRUE(chosen.has_value());
    EXPECT_FLOAT_EQ(chosen->width, 50.0f);
}

TEST(TargetSelector, PicksTheNearestOfTwoCloseFaces)
{
    const Face current = faceAt(300, 240, 100);
    const std::vector<Face> faces = {faceAt(380, 240, 100), faceAt(320, 240, 100)};
    const std::optional<Face> chosen = selectTarget(faces, current);
    ASSERT_TRUE(chosen.has_value());
    EXPECT_FLOAT_EQ(chosen->x, 320.0f - 50.0f);  // the one 20 px away, not 80 px
}

TEST(TargetSelector, TargetGoneButOtherFaceVisibleGivesNoTarget)
{
    // Stay loyal (D-041): the only face is far away -> "no target", not "switch".
    const Face current = faceAt(150, 240, 60);
    const std::vector<Face> faces = {faceAt(500, 240, 60)};  // 350 px away > 1.5 x 60 px
    EXPECT_FALSE(selectTarget(faces, current).has_value());
}

TEST(TargetSelector, JumpLimitGrowsWithFaceSize)
{
    // The same 100 px move: allowed for a near (large) face, too much for a far (small) one.
    const Face near_target = faceAt(300, 240, 120);  // limit 180 px
    const Face far_target = faceAt(300, 240, 40);    // limit 60 px
    const std::vector<Face> moved_big = {faceAt(400, 240, 120)};
    const std::vector<Face> moved_small = {faceAt(400, 240, 40)};
    EXPECT_TRUE(findSameTarget(moved_big, near_target).has_value());
    EXPECT_FALSE(findSameTarget(moved_small, far_target).has_value());
}

TEST(TargetSelector, JumpExactlyAtTheLimitIsTooFar)
{
    const Face current = faceAt(300, 240, 40);  // limit 1.5 x 40 = 60 px
    EXPECT_FALSE(findSameTarget({faceAt(360, 240, 40)}, current).has_value());  // exactly 60
    EXPECT_TRUE(findSameTarget({faceAt(359, 240, 40)}, current).has_value());   // just under
}

TEST(TargetSelector, LargestFaceOfEmptyListIsNothing)
{
    EXPECT_FALSE(largestFace({}).has_value());
}

// ---- D-051: the allowed jump grows while the target is missing ----

TEST(TargetSelector, AllowedJumpGrowsPerMissedFrameWithoutCap) {
    EXPECT_FLOAT_EQ(allowedJumpInWidths(0), 1.5f);
    EXPECT_FLOAT_EQ(allowedJumpInWidths(1), 2.0f);
    EXPECT_FLOAT_EQ(allowedJumpInWidths(3), 3.0f);
    EXPECT_FLOAT_EQ(allowedJumpInWidths(25), 14.0f);  // 1 s missed: no cap (D-054)
}

TEST(TargetSelector, AfterMissedFramesAFartherFaceIsStillTheTarget) {
    const Face current = faceAt(300, 240, 40);       // 1.5 widths = 60 px
    const std::vector<Face> faces{faceAt(390, 240, 40)};  // moved 90 px = 2.25 widths
    EXPECT_FALSE(selectTarget(faces, current, 0).has_value());  // seen last frame: too far
    EXPECT_TRUE(selectTarget(faces, current, 2).has_value());   // missed 2: 2.5 widths allowed
}

TEST(TargetSelector, ShortMissStillRejectsAFarFace) {
    const Face current = faceAt(300, 240, 40);
    const std::vector<Face> faces{faceAt(430, 240, 40)};  // 130 px = 3.25 widths away
    EXPECT_FALSE(selectTarget(faces, current, 2).has_value());  // missed 2: 2.5 widths
}

TEST(TargetSelector, LongMissAcceptsAFarFace) {
    // The case from the Stage 5 run: a small face (40 px) moved 1.3 s ago, now 250 px away.
    const Face current = faceAt(300, 240, 40);
    const std::vector<Face> faces{faceAt(550, 240, 40)};
    EXPECT_FALSE(selectTarget(faces, current, 5).has_value());   // 4 widths = 160 px
    EXPECT_TRUE(selectTarget(faces, current, 25).has_value());   // 14 widths = 560 px
}

TEST(TargetSelector, LongMissStillPrefersTheNearestFace) {
    const Face current = faceAt(300, 240, 40);
    const Face near = faceAt(400, 240, 30);   // smaller but nearer
    const Face far = faceAt(100, 240, 80);    // bigger but farther
    const auto chosen = selectTarget({far, near}, current, 25);
    ASSERT_TRUE(chosen.has_value());
    EXPECT_FLOAT_EQ(chosen->x, near.x);
}

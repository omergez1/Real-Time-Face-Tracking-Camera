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

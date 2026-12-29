// Unit tests for the state machine and the search positions (D-052).
#include "state_machine.hpp"

#include <gtest/gtest.h>

namespace {

constexpr std::int64_t kMs = 1'000'000;  // 1 ms in ns

const ServoCalibration kPan{1500, 1000, -85.0, 85.0};  // our calibration (D-032/D-034)
const ServoCalibration kTilt{1200, 700, -30.0, 45.0};

Face faceAt(float cx, float cy, float width) {
    Face face;
    face.width = width;
    face.height = width * 1.3f;
    face.x = cx - width / 2.0f;
    face.y = cy - face.height / 2.0f;
    face.score = 0.9f;
    return face;
}

FrameInput frame(std::int64_t capture_ms, std::vector<Face> faces = {},
                 std::uint64_t arrived_id = 0, std::int64_t arrived_ms = 0) {
    FrameInput input;
    input.capture_ns = capture_ms * kMs;
    input.faces = std::move(faces);
    input.control.arrived_goto_id = arrived_id;
    input.control.arrived_ns = arrived_ms * kMs;
    return input;
}

StateMachine makeMachine() {
    return StateMachine(searchPositions(kPan, kTilt), StateMachineSettings{});
}

// Starts, arrives at t = 1000 ms, and returns the machine in Detect.
StateMachine detectingAt1000ms() {
    StateMachine machine = makeMachine();
    machine.start(0.0, 0.0);
    machine.onFrame(frame(1000, {}, 1, 1000));
    return machine;
}

}  // namespace

// ---- search positions ----

TEST(SearchPositions, CoverOurCalibratedRangeInSnakeOrder) {
    const std::vector<SearchPosition> p = searchPositions(kPan, kTilt);
    ASSERT_EQ(p.size(), 8u);
    // Row 1 (tilt -9.5) left -> right: views 56 deg wide from -85 to +85.
    EXPECT_DOUBLE_EQ(p[0].pan_deg, -57.0);
    EXPECT_DOUBLE_EQ(p[1].pan_deg, -19.0);
    EXPECT_DOUBLE_EQ(p[2].pan_deg, 19.0);
    EXPECT_DOUBLE_EQ(p[3].pan_deg, 57.0);
    EXPECT_DOUBLE_EQ(p[0].tilt_deg, -9.5);   // -30 + 41/2
    // Row 2 (tilt +24.5) right -> left: no long jump between the rows.
    EXPECT_DOUBLE_EQ(p[4].pan_deg, 57.0);
    EXPECT_DOUBLE_EQ(p[7].pan_deg, -57.0);
    EXPECT_DOUBLE_EQ(p[4].tilt_deg, 24.5);   // 45 - 41/2
}

TEST(SearchPositions, RangeNarrowerThanOneViewUsesTheCentre) {
    const ServoCalibration narrow{1500, 1000, -10.0, 30.0};  // 40 deg < 56 deg view
    const std::vector<SearchPosition> p = searchPositions(narrow, kTilt);
    EXPECT_DOUBLE_EQ(p[0].pan_deg, 10.0);
    EXPECT_DOUBLE_EQ(p[3].pan_deg, 10.0);
}

TEST(SearchPositions, NearestPosition) {
    const std::vector<SearchPosition> p = searchPositions(kPan, kTilt);
    EXPECT_EQ(nearestPosition(p, 60.0, 20.0), 4u);   // (57, 24.5)
    EXPECT_EQ(nearestPosition(p, -50.0, -5.0), 0u);  // (-57, -9.5)
}

// ---- Search -> Detect ----

TEST(StateMachine, StartSendsAGoToTheNearestPosition) {
    StateMachine machine = makeMachine();
    const FrameOutput out = machine.start(0.0, 0.0);
    ASSERT_TRUE(out.command.has_value());
    EXPECT_EQ(out.command->kind, ControlCommand::Kind::GoTo);
    EXPECT_DOUBLE_EQ(out.command->pan_deg, -19.0);  // nearest to 0/0 (tie: the first one)
    EXPECT_EQ(out.command->goto_id, 1u);
    EXPECT_EQ(machine.state(), TrackerState::Search);
    EXPECT_TRUE(out.event.has_value());
}

TEST(StateMachine, StaysInSearchUntilControlArrives) {
    StateMachine machine = makeMachine();
    machine.start(0.0, 0.0);
    // A face is visible, but the camera is still moving: ignored (FR-03).
    EXPECT_FALSE(machine.onFrame(frame(500, {faceAt(320, 240, 60)})).command.has_value());
    EXPECT_EQ(machine.state(), TrackerState::Search);
    machine.onFrame(frame(1000, {}, 1, 1000));  // Control reports GoTo 1 reached
    EXPECT_EQ(machine.state(), TrackerState::Detect);
}

TEST(StateMachine, FramesBeforeTheSettleTimeAreNotAnalysed) {
    StateMachine machine = detectingAt1000ms();
    // Captured 100 ms after arriving: may still be shaking, so not analysed.
    EXPECT_FALSE(machine.onFrame(frame(1100, {faceAt(400, 240, 60)}, 1, 1000)).command);
    EXPECT_EQ(machine.state(), TrackerState::Detect);
    // Captured 250 ms after arriving: analysed -> Track.
    const FrameOutput out = machine.onFrame(frame(1250, {faceAt(400, 240, 60)}, 1, 1000));
    ASSERT_TRUE(out.command.has_value());
    EXPECT_EQ(out.command->kind, ControlCommand::Kind::Track);
    EXPECT_DOUBLE_EQ(out.command->offset.dx, 80.0);
    EXPECT_EQ(machine.state(), TrackerState::Track);
}

TEST(StateMachine, DetectTakesTheLargestFace) {
    StateMachine machine = detectingAt1000ms();
    machine.onFrame(frame(1250, {faceAt(100, 240, 40), faceAt(500, 240, 80)}, 1, 1000));
    ASSERT_TRUE(machine.target().has_value());
    EXPECT_FLOAT_EQ(machine.target()->width, 80.0f);
}

TEST(StateMachine, NoFaceInThreeFramesGoesToTheNextPosition) {
    StateMachine machine = detectingAt1000ms();  // at position index 1
    EXPECT_FALSE(machine.onFrame(frame(1250, {}, 1, 1000)).command);
    EXPECT_FALSE(machine.onFrame(frame(1290, {}, 1, 1000)).command);
    const FrameOutput out = machine.onFrame(frame(1330, {}, 1, 1000));
    ASSERT_TRUE(out.command.has_value());
    EXPECT_EQ(out.command->kind, ControlCommand::Kind::GoTo);
    EXPECT_EQ(out.command->goto_id, 2u);
    EXPECT_EQ(machine.positionIndex(), 2u);
    EXPECT_EQ(machine.state(), TrackerState::Search);
}

TEST(StateMachine, TheSweepWrapsAroundAfterTheLastPosition) {
    StateMachine machine = makeMachine();
    machine.start(-57.0, 24.5);  // nearest: index 7, the last one
    ASSERT_EQ(machine.positionIndex(), 7u);
    machine.onFrame(frame(1000, {}, 1, 1000));
    machine.onFrame(frame(1250, {}, 1, 1000));
    machine.onFrame(frame(1290, {}, 1, 1000));
    machine.onFrame(frame(1330, {}, 1, 1000));
    EXPECT_EQ(machine.positionIndex(), 0u);
}

// ---- Track <-> Lost -> Search ----

TEST(StateMachine, MissingTargetGoesToLostAndBackToTrack) {
    StateMachine machine = detectingAt1000ms();
    machine.onFrame(frame(1250, {faceAt(320, 240, 60)}, 1, 1000));  // Track
    FrameOutput out = machine.onFrame(frame(1290, {}, 1, 1000));    // missed 40 ms
    EXPECT_EQ(machine.state(), TrackerState::Track);  // flicker: still Track (D-053)
    EXPECT_FALSE(out.command.has_value());            // hold still
    out = machine.onFrame(frame(1450, {}, 1, 1000));              // missed 200 ms
    EXPECT_EQ(machine.state(), TrackerState::Lost);
    ASSERT_TRUE(out.event.has_value());
    out = machine.onFrame(frame(1490, {faceAt(325, 240, 60)}, 1, 1000));
    EXPECT_EQ(machine.state(), TrackerState::Track);
    ASSERT_TRUE(out.event.has_value());
    EXPECT_NE(out.event->find("found again"), std::string::npos);
}

TEST(StateMachine, LostShorterThanTwoSecondsStaysLost) {
    StateMachine machine = detectingAt1000ms();
    machine.onFrame(frame(1250, {faceAt(320, 240, 60)}, 1, 1000));
    machine.onFrame(frame(3000, {}, 1, 1000));  // 1.75 s without the target
    EXPECT_EQ(machine.state(), TrackerState::Lost);
}

TEST(StateMachine, LostForTwoSecondsSearchesFromTheNearestPosition) {
    StateMachine machine = detectingAt1000ms();
    machine.onFrame(frame(1250, {faceAt(320, 240, 60)}, 1, 1000));
    FrameInput late = frame(3300, {}, 1, 1000);  // 2.05 s without the target
    late.control.pan_deg = 60.0;                 // the camera tracked over to the right
    late.control.tilt_deg = 20.0;
    const FrameOutput out = machine.onFrame(late);
    EXPECT_EQ(machine.state(), TrackerState::Search);
    EXPECT_EQ(machine.positionIndex(), 4u);  // (57, 24.5)
    ASSERT_TRUE(out.command.has_value());
    EXPECT_EQ(out.command->kind, ControlCommand::Kind::GoTo);
    EXPECT_FALSE(machine.target().has_value());  // the old target is forgotten
}

TEST(StateMachine, ShortMissStaysTrackWithoutAnEvent) {
    StateMachine machine = detectingAt1000ms();
    machine.onFrame(frame(1250, {faceAt(320, 240, 60)}, 1, 1000));
    EXPECT_FALSE(machine.onFrame(frame(1290, {}, 1, 1000)).event.has_value());
    EXPECT_FALSE(machine.onFrame(frame(1330, {}, 1, 1000)).event.has_value());
    const FrameOutput out = machine.onFrame(frame(1370, {faceAt(322, 240, 60)}, 1, 1000));
    EXPECT_EQ(machine.state(), TrackerState::Track);
    EXPECT_FALSE(out.event.has_value());  // nothing to log: it never was Lost
}

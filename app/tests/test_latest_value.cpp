// Unit tests for the thread hand-off slot (latest_value.hpp) and PiMutex (D-046).
// Some tests use real threads, so they check the waking and locking, not only the logic.
#include "latest_value.hpp"
#include "pi_mutex.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <thread>

using namespace std::chrono_literals;  // lets us write 50ms, 2s

namespace {

using Clock = std::chrono::steady_clock;  // monotonic, like CLOCK_MONOTONIC

// Two fields that must always match (b == 2 * a): a torn read (half old, half new)
// would show up as a mismatch.
struct Pair {
    std::int64_t a = 0;
    std::int64_t b = 0;
};

}  // namespace

// ---- takeNewer (Control's way: never waits) ----

TEST(LatestValue, NothingPublishedMeansNothingNew) {
    LatestValue<int> slot;
    std::uint64_t last_seq = 0;
    int out = -1;
    EXPECT_FALSE(slot.takeNewer(last_seq, out));
    EXPECT_EQ(out, -1);  // untouched
}

TEST(LatestValue, PublishedValueIsReadOnce) {
    LatestValue<int> slot;
    std::uint64_t last_seq = 0;
    int out = 0;
    slot.publish(7);
    EXPECT_TRUE(slot.takeNewer(last_seq, out));
    EXPECT_EQ(out, 7);
    EXPECT_FALSE(slot.takeNewer(last_seq, out));  // same value again is not "new"
}

TEST(LatestValue, OnlyTheNewestIsKept) {
    LatestValue<int> slot;
    std::uint64_t last_seq = 0;
    int out = 0;
    slot.publish(1);
    slot.publish(2);
    slot.publish(3);
    EXPECT_TRUE(slot.takeNewer(last_seq, out));
    EXPECT_EQ(out, 3);
    EXPECT_EQ(last_seq, 3u);  // the reader can see that 2 values were skipped
}

// ---- waitNewer (Vision's way: sleeps until something arrives) ----

TEST(LatestValue, WaitTimesOutWhenNothingArrives) {
    LatestValue<int> slot;
    std::uint64_t last_seq = 0;
    int out = 0;
    const auto start = Clock::now();
    EXPECT_FALSE(slot.waitNewer(last_seq, out, 50ms));
    EXPECT_GE(Clock::now() - start, 50ms);
}

TEST(LatestValue, WaitWakesUpWhenAnotherThreadPublishes) {
    LatestValue<int> slot;
    std::thread writer([&] {
        std::this_thread::sleep_for(50ms);
        slot.publish(42);
    });

    std::uint64_t last_seq = 0;
    int out = 0;
    const auto start = Clock::now();
    EXPECT_TRUE(slot.waitNewer(last_seq, out, 2s));
    EXPECT_EQ(out, 42);
    EXPECT_LT(Clock::now() - start, 1s);  // woken by publish, not by the 2 s timeout
    writer.join();
}

TEST(LatestValue, CloseWakesAWaitingThread) {
    LatestValue<int> slot;
    std::thread closer([&] {
        std::this_thread::sleep_for(50ms);
        slot.close();
    });

    std::uint64_t last_seq = 0;
    int out = 0;
    const auto start = Clock::now();
    EXPECT_FALSE(slot.waitNewer(last_seq, out, 2s));
    EXPECT_LT(Clock::now() - start, 1s);
    closer.join();
}

TEST(LatestValue, AfterCloseWaitReturnsAtOnce) {
    LatestValue<int> slot;
    slot.close();
    std::uint64_t last_seq = 0;
    int out = 0;
    const auto start = Clock::now();
    EXPECT_FALSE(slot.waitNewer(last_seq, out, 2s));
    EXPECT_LT(Clock::now() - start, 1s);
}

// ---- both threads at full speed ----

TEST(LatestValue, ReaderSeesOnlyIncreasingAndWholeValues) {
    constexpr std::int64_t kCount = 100000;
    LatestValue<Pair> slot;
    std::thread writer([&] {
        for (std::int64_t i = 1; i <= kCount; ++i) {
            slot.publish(Pair{i, 2 * i});
        }
    });

    std::uint64_t last_seq = 0;
    Pair out;
    std::int64_t previous = 0;
    int reads = 0;
    while (previous < kCount && slot.waitNewer(last_seq, out, 2s)) {
        ASSERT_GT(out.a, previous);     // never older, never the same twice
        ASSERT_EQ(out.b, 2 * out.a);    // never half old, half new
        previous = out.a;
        ++reads;
    }
    writer.join();
    EXPECT_EQ(previous, kCount);  // the last value always arrives
    EXPECT_GT(reads, 0);
}

// ---- PiMutex ----

TEST(PiMutex, LocksAgainstAnotherThread) {
    PiMutex mutex;
    bool other_got_it = true;
    {
        std::lock_guard<PiMutex> lock(mutex);
        std::thread other([&] { other_got_it = mutex.try_lock(); });
        other.join();
    }
    EXPECT_FALSE(other_got_it);  // held by us at that moment

    std::thread other([&] {
        other_got_it = mutex.try_lock();
        if (other_got_it) {
            mutex.unlock();
        }
    });
    other.join();
    EXPECT_TRUE(other_got_it);  // free after the lock_guard's scope ended
}

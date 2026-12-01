// T2.34 to T2.36 (label threads, built with TSan too): TESTING 4.3, SPEC 11.
#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <thread>

#include "irr/queue.hpp"
#include "support/queue_checks.hpp"

namespace irrtest {
namespace {

TEST(QueueThreads, T2_34_OneMillionItems) {
  constexpr std::uint64_t items = 1'000'000;
  for (const std::size_t capacity : {std::size_t{1}, std::size_t{2}, std::size_t{1024}}) {
    SCOPED_TRACE(capacity);
    irr::BoundedQueue<std::uint64_t> q(capacity);
    std::uint64_t sum = 0;
    std::uint64_t next = 0;
    bool in_order = true;
    std::thread consumer([&] {
      while (const std::optional<std::uint64_t> v = q.pop()) {
        in_order = in_order && *v == next;
        ++next;
        sum += *v;
      }
    });
    bool pushed = true;
    for (std::uint64_t i = 0; i < items; ++i) pushed = q.push(std::uint64_t{i}) && pushed;
    q.close();
    consumer.join();
    EXPECT_TRUE(pushed);
    EXPECT_TRUE(in_order);
    EXPECT_EQ(next, items);
    EXPECT_EQ(sum, items * (items - 1) / 2);
    EXPECT_LE(q.high_water(), capacity);
    EXPECT_GE(q.high_water(), 1U);
  }
}

TEST(QueueThreads, T2_35_CloseKeepsWhatIsInside) {
  irr::BoundedQueue<int> q(8);
  for (int i = 1; i <= 3; ++i) EXPECT_TRUE(q.push(int{i}));
  std::thread closer([&] {
    q.close();
    q.close();
  });
  closer.join();
  for (int i = 1; i <= 3; ++i) EXPECT_EQ(q.pop(), std::optional<int>(i));
  EXPECT_EQ(q.pop(), std::nullopt);
  EXPECT_FALSE(q.push(4));
  EXPECT_EQ(q.pop(), std::nullopt);
}

TEST(QueueThreads, T2_36_CloseWakesBothSides) {
  for (int round = 0; round < 1'000; ++round) {
    ASSERT_TRUE(close_wakes_both<irr::BoundedQueue<int>>(round)) << "round " << round;
  }
}

TEST(QueueThreads, FullQueueCountsTheWait) {  // SPEC 11: full_waits, and the item arrives after room is made
  irr::BoundedQueue<int> q(1);
  ASSERT_TRUE(q.push(1));
  std::thread producer([&] { EXPECT_TRUE(q.push(2)); });
  while (q.full_waits() == 0) std::this_thread::yield();
  EXPECT_EQ(q.pop(), std::optional<int>(1));
  EXPECT_EQ(q.pop(), std::optional<int>(2));
  producer.join();
  EXPECT_EQ(q.full_waits(), 1U);
  EXPECT_EQ(q.high_water(), 1U);
}

TEST(QueueThreads, CloseFromBothThreadsWhileRunning) {
  for (int round = 0; round < 200; ++round) {
    irr::BoundedQueue<int> q(4);
    std::thread producer([&] {
      int i = 0;
      while (q.push(int{i})) ++i;
      q.close();
    });
    std::thread consumer([&] {
      int expected = 0;
      while (const std::optional<int> v = q.pop()) {
        EXPECT_EQ(*v, expected);
        if (++expected == 50 + round) q.close();
      }
    });
    producer.join();
    consumer.join();
    EXPECT_LE(q.high_water(), 4U);
  }
}

}  // namespace
}  // namespace irrtest

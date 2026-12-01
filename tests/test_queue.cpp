// T2.33, and the one-thread parts of SPEC 11.
#include <gtest/gtest.h>

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>

#include "irr/queue.hpp"
#include "support/queue_checks.hpp"
#include "support/rng.hpp"

namespace irrtest {
namespace {

TEST(Queue, T2_33_FillThenEmpty) {
  for (const std::size_t capacity : {std::size_t{1}, std::size_t{2}, std::size_t{3}, std::size_t{1024}}) {
    irr::BoundedQueue<int> q(capacity);
    EXPECT_EQ(q.high_water(), 0U);
    for (std::size_t i = 0; i < capacity; ++i) EXPECT_TRUE(q.push(static_cast<int>(i)));
    EXPECT_EQ(q.high_water(), capacity);
    for (std::size_t i = 0; i < capacity; ++i) EXPECT_EQ(q.pop(), std::optional<int>(static_cast<int>(i)));
    EXPECT_EQ(q.high_water(), capacity);
    EXPECT_EQ(q.full_waits(), 0U);
  }
}

TEST(Queue, AgainstADeque) {  // first in, first out, over many wrap-arounds
  Rng rng(seed_base() + 41);
  for (std::size_t capacity = 1; capacity <= 9; ++capacity) {
    irr::BoundedQueue<std::uint64_t> q(capacity);
    std::deque<std::uint64_t> model;
    std::size_t most = 0;
    for (int i = 0; i < 20'000; ++i) {
      if (model.size() < capacity && (model.empty() || rng.below(2) == 0)) {
        std::uint64_t v = rng.next();
        model.push_back(v);
        ASSERT_TRUE(q.push(std::move(v)));
        most = std::max(most, model.size());
      } else {
        const auto got = q.pop();
        ASSERT_TRUE(got.has_value());
        ASSERT_EQ(*got, model.front());
        model.pop_front();
      }
      ASSERT_EQ(q.high_water(), most);
    }
  }
}

TEST(Queue, MoveOnlyItems) {
  irr::BoundedQueue<std::unique_ptr<int>> q(2);
  EXPECT_TRUE(q.push(std::make_unique<int>(7)));
  const auto got = q.pop();
  ASSERT_TRUE(got.has_value());
  EXPECT_EQ(**got, 7);
}

// TESTING 8, the planted queue bug: close forgets to wake a producer that waits on a full queue.
class ForgetfulQueue {
 public:
  explicit ForgetfulQueue(std::size_t capacity) : capacity_(capacity) {}
  bool push(int item) {
    std::unique_lock lock(m_);
    while (items_.size() == capacity_ && !closed_) room_.wait(lock);
    if (closed_) return false;
    items_.push_back(item);
    work_.notify_one();
    return true;
  }
  std::optional<int> pop() {
    std::unique_lock lock(m_);
    while (items_.empty() && !closed_) work_.wait(lock);
    if (items_.empty()) return std::nullopt;
    const int v = items_.front();
    items_.pop_front();
    room_.notify_one();
    return v;
  }
  void close() {
    const std::lock_guard lock(m_);
    closed_ = true;
    work_.notify_all();
  }

 private:
  std::size_t capacity_;
  std::mutex m_;
  std::condition_variable room_, work_;
  std::deque<int> items_;
  bool closed_ = false;
};

TEST(QueuePlantedDeathTest, CloseThatForgetsTheProducerIsCaught) {
  GTEST_FLAG_SET(death_test_style, "threadsafe");
  EXPECT_EXIT(
      {
        for (int i = 0; i < 1'000; ++i) close_wakes_both<ForgetfulQueue>(i);
      },
      testing::ExitedWithCode(kStuckExit), "producer did not return");
}

}  // namespace
}  // namespace irrtest

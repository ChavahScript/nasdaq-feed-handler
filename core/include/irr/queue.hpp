// Bounded queue for one producer and one consumer (SPEC 11): a mutex and two condition variables.
#pragma once

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace irr {

template <class T>
class BoundedQueue {
 public:
  explicit BoundedQueue(std::size_t capacity)  // capacity >= 1
      : slots_(std::max<std::size_t>(capacity, 1)) {}

  // Blocks while full; false once closed.
  bool push(T&& item) {
    std::unique_lock lock(mutex_);
    if (size_ == slots_.size() && !closed_) {
      ++full_waits_;
      while (size_ == slots_.size() && !closed_) {
        not_full_.wait(lock);
      }
    }
    if (closed_) {
      return false;
    }
    slots_[(head_ + size_) % slots_.size()].emplace(std::move(item));
    ++size_;
    high_water_ = std::max(high_water_, size_);
    not_empty_.notify_one();
    return true;
  }

  // Blocks while empty; nullopt once closed and empty.
  std::optional<T> pop() {
    std::unique_lock lock(mutex_);
    while (size_ == 0 && !closed_) {
      not_empty_.wait(lock);
    }
    if (size_ == 0) {
      return std::nullopt;
    }
    std::optional<T> item(std::move(slots_[head_]));
    slots_[head_].reset();
    head_ = (head_ + 1) % slots_.size();
    --size_;
    not_full_.notify_one();
    return item;
  }

  // May be called twice, from any thread.
  void close() noexcept {
    const std::scoped_lock lock(mutex_);
    closed_ = true;
    not_empty_.notify_all();
    not_full_.notify_all();
  }

  // Pushes that had to wait.
  std::uint64_t full_waits() const {
    const std::scoped_lock lock(mutex_);
    return full_waits_;
  }

  // Most items held at once.
  std::size_t high_water() const {
    const std::scoped_lock lock(mutex_);
    return high_water_;
  }

 private:
  mutable std::mutex mutex_;
  std::condition_variable not_full_;
  std::condition_variable not_empty_;
  std::vector<std::optional<T>> slots_;  // a ring, allocated once: no allocation per item
  std::size_t head_ = 0;
  std::size_t size_ = 0;
  std::size_t high_water_ = 0;
  std::uint64_t full_waits_ = 0;
  bool closed_ = false;
};

}  // namespace irr

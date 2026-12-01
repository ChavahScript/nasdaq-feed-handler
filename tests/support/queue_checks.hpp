// The body of T2.36 as a template, so that the planted queue bug of TESTING 8 goes through the same steps.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <future>
#include <iostream>
#include <optional>
#include <thread>

namespace irrtest {

inline constexpr int kStuckExit = 3;

// A thread that sleeps forever cannot be joined, so a missed time limit ends the process.
template <class F>
auto within_one_second(F& future, const char* who) {
  if (future.wait_for(std::chrono::seconds(1)) != std::future_status::ready) {
    std::cerr << "T2.36: the " << who << " did not return within 1 s of close\n";
    std::cerr.flush();
    std::_Exit(kStuckExit);
  }
  return future.get();
}

// One round: a producer blocked on a full queue and a consumer blocked on an empty one, then close.
// Returns true if both came back with the right answer.
template <class Queue>
bool close_wakes_both(int round) {
  Queue full(1);
  Queue empty(1);
  bool ok = full.push(1);
  std::promise<bool> pushed;
  std::promise<bool> popped_nothing;
  auto pushed_f = pushed.get_future();
  auto popped_f = popped_nothing.get_future();
  std::thread producer([&] { pushed.set_value(full.push(2)); });
  std::thread consumer([&] { popped_nothing.set_value(!empty.pop().has_value()); });
  std::this_thread::sleep_for(std::chrono::microseconds(50 * (round % 5)));
  full.close();
  empty.close();
  ok = !within_one_second(pushed_f, "producer") && ok;
  ok = within_one_second(popped_f, "consumer") && ok;
  producer.join();
  consumer.join();
  // the item that was inside can still be popped, then nothing
  const std::optional<int> last = full.pop();
  ok = ok && last.has_value() && *last == 1 && !full.pop().has_value();
  return ok;
}

}  // namespace irrtest

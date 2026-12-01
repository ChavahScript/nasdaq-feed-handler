// T2.28: two threads increment one plain integer. Under TSan this must be reported; the test that runs it
// expects "data race" and exit code 66. Never fix it.
#include <iostream>
#include <thread>

int main() {
  int plain = 0;
  const auto work = [&plain] {
    for (int i = 0; i < 100'000; ++i) plain = plain + 1;
  };
  std::thread a(work);
  std::thread b(work);
  a.join();
  b.join();
  std::cout << plain << '\n';
  return 0;
}

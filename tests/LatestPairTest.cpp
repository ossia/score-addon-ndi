#include <Ndi/LatestPair.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <utility>
#include <vector>

static int failures = 0;
#define CHECK(x)                                                   \
  do                                                               \
  {                                                                \
    if(!(x))                                                       \
    {                                                              \
      std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); \
      ++failures;                                                  \
    }                                                              \
  } while(0)

// A value set while another thread sends does not wait for it, and that
// thread sends the latest pair before it returns
static void set_while_another_sends()
{
  Ndi::LatestPair pair;
  std::atomic_bool in_send{false}, release{false};
  std::vector<std::pair<float, float>> sent;
  auto send = [&](float a, float b) {
    sent.emplace_back(a, b);
    if(sent.size() == 1)
    {
      in_send = true;
      while(!release)
        std::this_thread::yield();
    }
  };

  std::thread sender{[&] { pair.set_first(1.f, send); }};
  while(!in_send)
    std::this_thread::yield();

  const auto start = std::chrono::steady_clock::now();
  pair.set_second(2.f, send);
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(1));
  release = true;
  sender.join();

  CHECK(sent.size() == 2);
  CHECK(sent.size() == 2 && sent[0] == std::pair(1.f, 0.f));
  CHECK(sent.size() == 2 && sent[1] == std::pair(1.f, 2.f));
}

// Two threads: one send at a time, and the last pair holds both last values
static void two_threads()
{
  for(int round = 0; round < 100; round++)
  {
    Ndi::LatestPair pair;
    std::atomic_int sending{0}, overlaps{0};
    std::pair<float, float> last{-1.f, -1.f};
    auto send = [&](float a, float b) {
      if(sending.fetch_add(1) != 0)
        overlaps++;
      last = {a, b};
      sending.fetch_sub(1);
    };
    constexpr int n = 2000;
    std::thread first{[&] {
      for(int i = 1; i <= n; i++)
        pair.set_first(float(i), send);
    }};
    std::thread second{[&] {
      for(int i = 1; i <= n; i++)
        pair.set_second(float(-i), send);
    }};
    first.join();
    second.join();
    CHECK(overlaps == 0);
    CHECK(last == std::pair(float(n), float(-n)));
  }
}

int main()
{
  set_while_another_sends();
  two_threads();
  if(failures)
    std::fprintf(stderr, "%d failures\n", failures);
  return failures ? 1 : 0;
}

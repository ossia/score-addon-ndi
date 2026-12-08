// Audio through the real NDI SDK: Ndi::Sender::send_audio into Ndi::InputStream,
// read out of its audio bridge the way the engine would. Checks the two tones
// come back on their own channels at their own frequency, without dropouts once
// the bridge settled.
//
// Exits 77 (ctest SKIP_RETURN_CODE) when the NDI runtime will not initialise.
#include <Ndi/AudioFrame.hpp>
#include <Ndi/InputStream.hpp>
#include <Ndi/Loader.hpp>

#include <QCoreApplication>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

#include "StubApplication.hpp"

namespace
{
int failures = 0;
void check(bool ok, const char* what, double value)
{
  std::printf("  [%s] %s (%g)\n", ok ? "PASS" : "FAIL", what, value);
  if(!ok)
    ++failures;
}

struct tone_stats
{
  int crossings{};
  float peak{};
};

tone_stats analyse(const std::vector<float>& v, std::size_t from)
{
  tone_stats s;
  for(std::size_t i = std::max<std::size_t>(from, 1); i < v.size(); i++)
  {
    s.peak = std::max(s.peak, std::abs(v[i]));
    if(v[i - 1] < 0.f && v[i] >= 0.f)
      s.crossings++;
  }
  return s;
}
}

int main(int argc, char** argv)
{
  QCoreApplication app{argc, argv};
  Ndi::Testing::StubApplication stub;

  auto& ndi = Ndi::Loader::instance();
  if(!ndi.available())
  {
    std::printf("  skip: no NDI runtime\n");
    return 77;
  }

  const std::string name = "score-ndi-audio-" + std::to_string(::getpid());
  Ndi::Sender sender{ndi, name};
  if(!sender.impl)
  {
    std::printf("  skip: could not create an NDI sender\n");
    return 77;
  }
  const NDIlib_source_t* self = ndi.send_get_source_name(sender.impl);
  if(!self || !self->p_ndi_name)
  {
    std::printf("  skip: the sender reported no source name\n");
    return 77;
  }

  constexpr double rate = 48000.;
  Ndi::InputStream in{ndi};
  in.setAudio(2, rate, 4096, {});
  in.load(self->p_ndi_name);
  in.start();
  auto bridge = in.audioBridge();
  if(!bridge)
  {
    check(false, "the stream has an audio bridge", 0);
    return 1;
  }

  using clk = std::chrono::steady_clock;
  std::atomic_bool quit{};
  std::thread send{[&] {
    constexpr int block = 1024;
    std::vector<float> planar(2 * block);
    int64_t n = 0;
    auto next = clk::now();
    while(!quit)
    {
      for(int i = 0; i < block; i++)
      {
        planar[i] = float(std::sin(2. * std::numbers::pi * 1000. * double(n + i) / rate));
        planar[block + i]
            = 0.5f * float(std::sin(2. * std::numbers::pi * 500. * double(n + i) / rate));
      }
      n += block;
      sender.send_audio(Ndi::describeAudioFrame(planar.data(), 2, block, block, int(rate)));
      next += std::chrono::nanoseconds(int64_t(block / rate * 1e9));
      std::this_thread::sleep_until(next);
    }
  }};

  std::vector<float> left, right;
  left.reserve(48000 * 10);
  right.reserve(48000 * 10);
  {
    std::vector<float> l(256), r(256);
    float* ptrs[2]{l.data(), r.data()};
    auto next = clk::now();
    const auto end = next + std::chrono::seconds(8);
    while(clk::now() < end)
    {
      bridge->read(std::span<float* const>(ptrs, 2), 256);
      left.insert(left.end(), l.begin(), l.end());
      right.insert(right.end(), r.begin(), r.end());
      next += std::chrono::nanoseconds(int64_t(256 / rate * 1e9));
      std::this_thread::sleep_until(next);
    }
  }
  quit = true;
  send.join();
  in.stop();

  const auto underruns = bridge->stats().underruns.load();
  // The last three seconds
  const std::size_t from = left.size() - std::size_t(3 * rate);
  const auto L = analyse(left, from);
  const auto R = analyse(right, from);
  check(L.peak > 0.9f, "left carries the full-scale tone", L.peak);
  check(R.peak > 0.4f && R.peak < 0.6f, "right carries the half-scale tone", R.peak);
  check(std::abs(L.crossings / 3. - 1000.) < 3., "left is at 1 kHz", L.crossings / 3.);
  check(std::abs(R.crossings / 3. - 500.) < 3., "right is at 500 Hz", R.crossings / 3.);
  std::printf("  underruns over the run: %u\n", underruns);

  return failures ? 1 : 0;
}

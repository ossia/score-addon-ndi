#include "TimecodeEndpoint.hpp"

#include <cmath>
#include <cstdlib>

namespace Ndi
{
namespace
{
ossia::sync::frame_rate frameRate(int n, int d) noexcept
{
  using r = ossia::sync::frame_rate;
  if(n <= 0 || d <= 0)
    return r::fps_25;
  const double fps = double(n) / d;
  struct
  {
    double fps;
    r rate;
  } constexpr rates[]{{24000. / 1001., r::fps_23_976}, {24., r::fps_24},
                      {25., r::fps_25},              {30000. / 1001., r::fps_29_97},
                      {30., r::fps_30},              {48., r::fps_48},
                      {50., r::fps_50},              {60000. / 1001., r::fps_59_94},
                      {60., r::fps_60}};
  auto best = rates[0];
  for(auto c : rates)
    if(std::abs(c.fps - fps) < std::abs(best.fps - fps))
      best = c;
  return best.rate;
}

constexpr int64_t units_per_second = 10'000'000;
constexpr int64_t units_per_day = 86400 * units_per_second;
}

void TimecodeEndpoint::received(
    int64_t timecode, int rate_n, int rate_d, int64_t host_ns) noexcept
{
  if(timecode == synthesize || timecode < 0)
    return;

  // A frame duration later, give or take half of one
  const int64_t frame
      = rate_n > 0 ? int64_t(double(units_per_second) * rate_d / rate_n) : 400'000;
  const int64_t step = m_last < 0 ? 0 : timecode - m_last;
  const bool running = m_last >= 0 && step > frame / 2 && step < frame * 3 / 2 + frame;
  m_last = timecode;
  m_lastStep = step;

  ossia::sync::source_sample s;
  s.valid = true;
  s.running = running;
  s.domain = ossia::sync::time_domain::seconds;
  s.rate = frameRate(rate_n, rate_d);
  s.position = double(timecode % units_per_day) / units_per_second;
  s.host_ns = host_ns;
  publish(s);
}

int64_t TimecodeEndpoint::timecodeToSend(int64_t host_ns) const noexcept
{
  if(!m_led.load(std::memory_order_acquire))
    return synthesize;
  double seconds
      = m_seconds.load(std::memory_order_relaxed) + m_offset.load(std::memory_order_relaxed);
  if(m_leading.load(std::memory_order_relaxed))
    seconds += double(host_ns - m_host_ns.load(std::memory_order_relaxed)) * 1e-9;
  return std::llround(std::max(seconds, 0.) * units_per_second);
}

void TimecodeEndpoint::lead(
    const ossia::sync::tick_info& tick, const ossia::sync::timeline_state& s) noexcept
{
  // `s` is where the tick ended
  const int64_t end
      = tick.host_ns + (tick.rate > 0. ? int64_t(tick.frames / tick.rate * 1e9) : 0);
  m_seconds.store(s.seconds, std::memory_order_relaxed);
  m_host_ns.store(end, std::memory_order_relaxed);
  m_leading.store(s.running, std::memory_order_relaxed);
  m_led.store(true, std::memory_order_release);
}

void TimecodeEndpoint::send(
    const ossia::sync::tick_info& tick, const ossia::sync::timeline_state&,
    const ossia::sync::timeline_state& after) noexcept
{
  lead(tick, after);
}

void TimecodeEndpoint::transport(
    const ossia::sync::tick_info& tick, ossia::sync::transport_event ev,
    const ossia::sync::timeline_state& at) noexcept
{
  auto s = at;
  if(ev == ossia::sync::transport_event::stopped)
    s.running = false;
  lead(tick, s);
}
}

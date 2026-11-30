#pragma once
#include <ossia/sync/endpoint.hpp>

#include <score_addon_ndi_export.h>

#include <atomic>
#include <functional>
#include <utility>
#include <cstdint>

namespace Ndi
{
/**
 * The timecode of NDI frames, in units of 100 ns.
 *
 * An input publishes the timecode of the video frames it receives, as a time
 * of day. An output stamps the frames it sends with where the timeline that
 * leads it is, still while it is stopped, and lets the SDK make one up while
 * no timeline has led it.
 */
class SCORE_ADDON_NDI_EXPORT TimecodeEndpoint final : public ossia::sync::endpoint
{
public:
  //! NDIlib_send_timecode_synthesize
  static constexpr int64_t synthesize = INT64_MAX;

  //! Receive thread: a video frame came in
  void received(int64_t timecode, int rate_n, int rate_d, int64_t host_ns) noexcept;

  //! Render thread: what to stamp a frame sent now with
  int64_t timecodeToSend(int64_t host_ns) const noexcept;

  void setOffset(double seconds) noexcept { m_offset.store(seconds); }
  void onDetach(std::function<void()> f) noexcept { m_detach = std::move(f); }
  void detach() noexcept override
  {
    if(auto f = std::exchange(m_detach, {}))
      f();
  }

  void send(
      const ossia::sync::tick_info& tick, const ossia::sync::timeline_state& before,
      const ossia::sync::timeline_state& after) noexcept override;
  void transport(
      const ossia::sync::tick_info& tick, ossia::sync::transport_event ev,
      const ossia::sync::timeline_state& at) noexcept override;

private:
  std::function<void()> m_detach;
  void lead(const ossia::sync::tick_info& tick, const ossia::sync::timeline_state& s) noexcept;

  // Receive thread
  int64_t m_last{-1};
  int64_t m_lastStep{};

  // Audio thread to render thread
  std::atomic<bool> m_leading{};
  std::atomic<bool> m_led{};
  std::atomic<double> m_seconds{};
  std::atomic<int64_t> m_host_ns{};
  std::atomic<double> m_offset{};
};
}

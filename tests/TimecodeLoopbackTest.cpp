// NDI timecode through the real SDK: frames stamped by a TimecodeEndpoint that
// a timeline leads, read back by Ndi::InputStream's endpoint as a clock.
//
// Exits 77 (ctest SKIP_RETURN_CODE) when the NDI runtime will not initialise.
#include <Ndi/InputStream.hpp>
#include <Ndi/Loader.hpp>
#include <Ndi/TimecodeEndpoint.hpp>

#include <QCoreApplication>

#include <chrono>
#include <cmath>
#include <cstdio>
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

  const std::string name = "score-ndi-timecode-" + std::to_string(::getpid());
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

  Ndi::InputStream in{ndi};
  in.load(self->p_ndi_name);
  in.start();
  auto rx = in.timecode();

  Ndi::InputStream idle{ndi};
  idle.load(self->p_ndi_name);
  idle.listen(true);

  // The output side: a timeline at 3600 s, plus an offset of 10 s, leads it
  Ndi::TimecodeEndpoint tx;
  tx.setOffset(10.);
  ossia::sync::lead_state lead;
  using namespace ossia::sync;

  constexpr int w = 64, h = 36, fps = 25;
  std::vector<uint8_t> uyvy(std::size_t(w) * h * 2, 128);
  using clk = std::chrono::steady_clock;
  const auto t0 = host_now_ns();
  auto next = clk::now();
  for(int i = 0; i < fps * 4; i++)
  {
    const auto now = host_now_ns();
    timeline_state tl;
    tl.running = true;
    tl.seconds = 3600. + double(now - t0) * 1e-9;
    lead_tick(tx, lead, tl, tick_info{now, 0, 48000.}, 1.);

    NDIlib_video_frame_v2_t f{};
    f.xres = w;
    f.yres = h;
    f.FourCC = NDIlib_FourCC_type_UYVY;
    f.frame_rate_N = fps;
    f.frame_rate_D = 1;
    f.picture_aspect_ratio = float(w) / h;
    f.frame_format_type = NDIlib_frame_format_type_progressive;
    f.p_data = uyvy.data();
    f.line_stride_in_bytes = w * 2;
    f.timecode = tx.timecodeToSend(host_now_ns());
    sender.send_video(f);

    while(auto frame = in.dequeue_frame())
      in.release_frame(frame);
    next += std::chrono::milliseconds(1000 / fps);
    std::this_thread::sleep_until(next);
  }

  const auto s = rx->source();
  check(s.valid, "the input has a clock", s.valid);
  check(s.running, "it runs", s.running);
  check(s.rate == frame_rate::fps_25, "at 25 fps", int(s.rate));
  const double expected = 3610. + double(host_now_ns() - t0) * 1e-9;
  const double heard = s.position_at(host_now_ns());
  // Through the network: well within a frame
  check(std::abs(heard - expected) < 0.05, "it is where the timeline is", heard - expected);
  check(
      idle.timecode()->source().running,
      "an input whose timecode is listened to receives with nothing executing", 0);
  idle.listen(false);

  check(
      Ndi::TimecodeEndpoint{}.timecodeToSend(host_now_ns())
          == Ndi::TimecodeEndpoint::synthesize,
      "an output no timeline leads lets the SDK make its timecode up", 0);

  timeline_state stopped;
  stopped.seconds = 3604.;
  lead_tick(tx, lead, stopped, tick_info{host_now_ns(), 0, 48000.}, 1.);
  for(int i = 0; i < fps; i++)
  {
    NDIlib_video_frame_v2_t f{};
    f.xres = w;
    f.yres = h;
    f.FourCC = NDIlib_FourCC_type_UYVY;
    f.frame_rate_N = fps;
    f.frame_rate_D = 1;
    f.picture_aspect_ratio = float(w) / h;
    f.frame_format_type = NDIlib_frame_format_type_progressive;
    f.p_data = uyvy.data();
    f.line_stride_in_bytes = w * 2;
    f.timecode = tx.timecodeToSend(host_now_ns());
    sender.send_video(f);
    while(auto frame = in.dequeue_frame())
      in.release_frame(frame);
    next += std::chrono::milliseconds(1000 / fps);
    std::this_thread::sleep_until(next);
  }
  const auto held = rx->source();
  check(!held.running, "a stopped timeline is received as stopped", held.running);
  check(
      std::abs(held.position - 3614.) < 0.001, "where it stopped", held.position - 3614.);

  in.stop();
  return failures ? 1 : 0;
}

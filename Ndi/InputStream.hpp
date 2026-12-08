#pragma once
#include <Ndi/InputSettings.hpp>
#include <Ndi/Loader.hpp>
#include <Ndi/NdiColorSpace.hpp>
#include <Ndi/TimecodeEndpoint.hpp>

#include <Video/ExternalInput.hpp>
#include <Video/FrameQueue.hpp>

#include <QObject>

#include <score_addon_ndi_export.h>

#include <verdigris>

#include <ossia/audio/audio_bridge.hpp>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace Ndi
{
class SCORE_ADDON_NDI_EXPORT InputStream final
    : public QObject
    , public Video::ExternalInput
{
  W_OBJECT(InputStream)
public:
  explicit InputStream(const Ndi::Loader& ndi) noexcept;
  ~InputStream() noexcept;
  bool load(const std::string& inputDevice) noexcept;

  bool start() noexcept override;
  void stop() noexcept override;

  //! While something listens, frames are received even when nothing executes
  void listen(bool on) noexcept;

  AVFrame* dequeue_frame() noexcept override;
  void release_frame(AVFrame* frame) noexcept override;

  void ptz_changed(bool state) W_SIGNAL(ptz_changed, state)

  Ndi::Receiver& receiver() noexcept { return m_receiver; }

  //! Set before load(): with channels > 0 the stream's audio goes there.
  void setAudio(
      int channels, double engine_rate, int engine_max_block,
      const ossia::audio_bridge_config& conf);
  const std::shared_ptr<ossia::audio_bridge>& audioBridge() const noexcept
  {
    return m_audio;
  }

  //! The timecode of the video frames received
  const std::shared_ptr<Ndi::TimecodeEndpoint>& timecode() const noexcept
  {
    return m_timecode;
  }

private:
  void timerEvent(QTimerEvent* t) override;
  void buffer_thread() noexcept;
  bool run() noexcept;
  void halt() noexcept;
  AVFrame* read_frame_impl() noexcept;
  std::thread m_thread;
  Video::FrameQueue m_frames;

  std::atomic_bool m_running{};
  std::mutex m_control;
  int m_listeners{};
  bool m_executing{};
  std::shared_ptr<ossia::audio_bridge> m_audio;
  std::shared_ptr<Ndi::TimecodeEndpoint> m_timecode{std::make_shared<Ndi::TimecodeEndpoint>()};

  const Ndi::Loader& m_ndi;
  Ndi::Receiver m_receiver;

public:
  /// How much of a frame's own colour declaration to believe, and what to ask
  /// the SDK for. Set before load(); read on the receive thread from then on.
  Ndi::ColorSpaceSetting m_colorSetting{Ndi::ColorSpaceSetting::Rec709};
  Ndi::ReceiveFormat m_receiveFormat{Ndi::ReceiveFormat::EightBit};
  Video::Deinterlace m_deinterlace{Video::Deinterlace::Weave};
};
}

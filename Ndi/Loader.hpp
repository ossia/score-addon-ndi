#pragma once
#include <string>
#include <string_view>

#include <Processing.NDI.Lib.h>
#include <score_addon_ndi_export.h>

namespace Ndi
{

/**
 * @brief Whether an NDI runtime version string can carry HDR.
 *
 * NDI 5 and older runtimes cannot send or receive HDR content; a placeholder
 * frame is displayed instead -- SDK Documentation v6.2, section 18.1.1.
 *
 * Measured: libndi 5.6.1 returns a flat limited-range-black frame for an HLG
 * source where 6.2.0.3 returns the picture, and drops the ndi_color_info with
 * it.
 *
 * The string looks like "NDI SDK LINUX 10:39:50 Jun  2 2025 6.2.0.3": the
 * version is its last space-separated field. Anything unparseable is treated as
 * too old, because saying so costs a log line and guessing wrong costs a
 * silently black picture.
 */
inline int ndiVersionMajor(std::string_view version) noexcept
{
  // A runtime that reports a bare "6.2.0.3", with no build banner in front of
  // it, is still a version 6 runtime.
  const auto at = version.find_last_of(' ');
  if(at != std::string_view::npos && at + 1 >= version.size())
    return 0;
  const auto major
      = (at == std::string_view::npos) ? version : version.substr(at + 1);

  int n = 0;
  size_t i = 0;
  for(; i < major.size() && major[i] >= '0' && major[i] <= '9'; ++i)
    n = n * 10 + (major[i] - '0');
  // A version must start with digits and continue with '.' or end there, so a
  // trailing word ("unknown") is not read as version 0.
  if(i == 0 || (i < major.size() && major[i] != '.'))
    return 0;
  return n;
}

inline bool ndiVersionSupportsHDR(std::string_view version) noexcept
{
  return ndiVersionMajor(version) >= 6;
}

struct SCORE_ADDON_NDI_EXPORT Loader
{
  static const Loader& instance()
  {
    static Loader loader;
    return loader;
  }

  explicit Loader();
  ~Loader();

  bool available() const noexcept { return bool(m_lib); }

  /// The runtime's version string, as it reported itself.
  const std::string& version() const noexcept { return m_version; }

  /// Where the runtime was loaded from: a soname when the loader path found
  /// it, an absolute path otherwise.
  const std::string& path() const noexcept { return m_path; }

  /// Whether this runtime can receive HDR at all. An NDI 5 runtime substitutes
  /// a placeholder frame for HDR content and says nothing about it.
  bool supportsHDR() const noexcept;

  // Send API
  auto send_create() const noexcept { return m_lib->send_create(nullptr); }
  auto send_create(NDIlib_send_create_t* ptr) const noexcept
  {
    return m_lib->send_create(ptr);
  }
  auto send_destroy(NDIlib_send_instance_t sender) const noexcept
  {
    m_lib->send_destroy(sender);
  }
  auto send_send_video(
      NDIlib_send_instance_t sender, NDIlib_video_frame_v2_t& frame) const noexcept
  {
    m_lib->send_send_video_v2(sender, &frame);
  }
  auto send_send_video_async(
      NDIlib_send_instance_t sender, NDIlib_video_frame_v2_t& frame) const noexcept
  {
    m_lib->send_send_video_async_v2(sender, &frame);
  }
  auto send_get_source_name(NDIlib_send_instance_t sender) const noexcept
  {
    return m_lib->send_get_source_name(sender);
  }
  auto send_send_audio(
      NDIlib_send_instance_t sender, const NDIlib_audio_frame_v3_t& frame) const noexcept
  {
    m_lib->send_send_audio_v3(sender, &frame);
  }
  /// send_video_async(NULL): one of the SDK's documented synchronising events.
  /// Returns once the SDK has finished with the buffer it was last handed.
  auto send_sync_async(NDIlib_send_instance_t sender) const noexcept
  {
    m_lib->send_send_video_async_v2(sender, nullptr);
  }

  // Find API
  auto find_create() const noexcept { return m_lib->find_create_v2(nullptr); }
  auto find_destroy(NDIlib_find_instance_t finder) const noexcept
  {
    return m_lib->find_destroy(finder);
  }
  auto
  find_wait_for_sources(NDIlib_find_instance_t finder, uint32_t timeout) const noexcept
  {
    return m_lib->find_wait_for_sources(finder, timeout);
  }
  auto find_get_current_sources(
      NDIlib_find_instance_t finder, uint32_t* n_sources) const noexcept
  {
    return m_lib->find_get_current_sources(finder, n_sources);
  }
  auto find_get_sources(
      NDIlib_find_instance_t finder, uint32_t* n_sources,
      uint32_t timeout) const noexcept
  {
    return m_lib->find_get_sources(finder, n_sources, timeout);
  }

  // Recv API
  auto recv_create(NDIlib_recv_create_v3_t* inst = nullptr) const noexcept
  {
    return m_lib->recv_create_v3(inst);
  }
  auto recv_destroy(NDIlib_recv_instance_t recv) const noexcept
  {
    return m_lib->recv_destroy(recv);
  }
  auto
  recv_connect(NDIlib_recv_instance_t recv, const NDIlib_source_t* source) const noexcept
  {
    return m_lib->recv_connect(recv, source);
  }
  auto recv_capture(
      NDIlib_recv_instance_t recv, NDIlib_video_frame_v2_t* vf,
      NDIlib_audio_frame_v3_t* af, NDIlib_metadata_frame_t* meta,
      uint32_t timeout) const noexcept
  {
    return m_lib->recv_capture_v3(recv, vf, af, meta, timeout);
  }
  auto recv_free_audio(
      NDIlib_recv_instance_t recv, NDIlib_audio_frame_v3_t* frame) const noexcept
  {
    return m_lib->recv_free_audio_v3(recv, frame);
  }
  auto recv_free_video(
      NDIlib_recv_instance_t recv, NDIlib_video_frame_v2_t* frame) const noexcept
  {
    return m_lib->recv_free_video_v2(recv, frame);
  }
  auto recv_ptz_is_supported(NDIlib_recv_instance_t recv) const noexcept
  {
    return m_lib->recv_ptz_is_supported(recv);
  }
  auto recv_ptz_zoom(NDIlib_recv_instance_t recv, float zoom) const noexcept
  {
    return m_lib->recv_ptz_zoom(recv, zoom);
  }
  auto
  recv_ptz_pan_tilt(NDIlib_recv_instance_t recv, float pan, float tilt) const noexcept
  {
    return m_lib->recv_ptz_pan_tilt(recv, pan, tilt);
  }
  auto recv_ptz_pan_tilt_speed(
      NDIlib_recv_instance_t recv, float pan, float tilt) const noexcept
  {
    return m_lib->recv_ptz_pan_tilt_speed(recv, pan, tilt);
  }
  auto recv_ptz_store_preset(NDIlib_recv_instance_t recv, int p) const noexcept
  {
    return m_lib->recv_ptz_store_preset(recv, p);
  }
  auto recv_ptz_recall_preset(NDIlib_recv_instance_t recv, int p, float s) const noexcept
  {
    return m_lib->recv_ptz_recall_preset(recv, p, s);
  }
  auto recv_ptz_auto_focus(NDIlib_recv_instance_t recv) const noexcept
  {
    return m_lib->recv_ptz_auto_focus(recv);
  }
  auto recv_ptz_focus(NDIlib_recv_instance_t recv, float pan) const noexcept
  {
    return m_lib->recv_ptz_focus(recv, pan);
  }
  auto recv_ptz_focus_speed(NDIlib_recv_instance_t recv, float pan) const noexcept
  {
    return m_lib->recv_ptz_focus_speed(recv, pan);
  }
  auto recv_ptz_white_balance_auto(NDIlib_recv_instance_t recv) const noexcept
  {
    return m_lib->recv_ptz_white_balance_auto(recv);
  }
  auto recv_ptz_white_balance_indoor(NDIlib_recv_instance_t recv) const noexcept
  {
    return m_lib->recv_ptz_white_balance_indoor(recv);
  }
  auto recv_ptz_white_balance_outdoor(NDIlib_recv_instance_t recv) const noexcept
  {
    return m_lib->recv_ptz_white_balance_outdoor(recv);
  }
  auto recv_ptz_white_balance_oneshot(NDIlib_recv_instance_t recv) const noexcept
  {
    return m_lib->recv_ptz_white_balance_oneshot(recv);
  }
  auto recv_ptz_white_balance_manual(
      NDIlib_recv_instance_t recv, float r, float b) const noexcept
  {
    return m_lib->recv_ptz_white_balance_manual(recv, r, b);
  }
  auto recv_ptz_exposure_auto(NDIlib_recv_instance_t recv) const noexcept
  {
    return m_lib->recv_ptz_exposure_auto(recv);
  }
  auto recv_ptz_exposure_manual(NDIlib_recv_instance_t recv, float pan) const noexcept
  {
    return m_lib->recv_ptz_exposure_manual(recv, pan);
  }
  auto send_get_no_connections(
      NDIlib_send_instance_t s, uint32_t timeout_in_ms) const noexcept
  {
    return m_lib->send_get_no_connections(s, timeout_in_ms);
  }

private:
  void* m_ndi_dll{};
  const NDIlib_v5* m_lib{};
  std::string m_version;
  std::string m_path;
};

struct Sender
{
  const Loader& ndi;
  std::string name;
  NDIlib_send_create_t creation_settings{};
  NDIlib_send_instance_t impl{};

  Sender(const Loader& ndi, const std::string& name)
      : ndi{ndi}
      , name{name}
  {
    creation_settings.p_ndi_name = this->name.c_str();
    creation_settings.p_groups = nullptr;
    creation_settings.clock_audio = false;
    creation_settings.clock_video = true;

    impl = ndi.send_create(&creation_settings);
  }

  ~Sender() { ndi.send_destroy(impl); }

  void send_video(NDIlib_video_frame_v2_t& frame) { ndi.send_send_video(impl, frame); }
  void send_audio(const NDIlib_audio_frame_v3_t& frame)
  {
    ndi.send_send_audio(impl, frame);
  }
  void send_video_async(NDIlib_video_frame_v2_t& frame)
  {
    ndi.send_send_video_async(impl, frame);
  }
  /// Wait for the SDK to let go of the last frame handed to send_video_async.
  /// Must be called before freeing any buffer that was sent, because the
  /// send_destroy in ~Sender runs after the owning object's own destructor body.
  void flush_async() { ndi.send_sync_async(impl); }
  int get_no_connections(uint32_t timeout)
  {
    return ndi.send_get_no_connections(impl, timeout);
  }
};

struct Finder
{
  const Loader& ndi;
  NDIlib_find_instance_t impl{};

  Finder(const Loader& ndi)
      : ndi{ndi}
      , impl{ndi.find_create()}
  {
  }

  ~Finder() { ndi.find_destroy(impl); }

  auto wait_for_sources(uint32_t timeout)
  {
    return ndi.find_wait_for_sources(impl, timeout);
  }
  auto get_current_sources(uint32_t* n_sources)
  {
    return ndi.find_get_current_sources(impl, n_sources);
  }
  auto get_sources(uint32_t* n_sources, uint32_t timeout)
  {
    return ndi.find_get_sources(impl, n_sources, timeout);
  }
};

struct Receiver
{
  const Loader& ndi;
  NDIlib_recv_instance_t impl{};

  Receiver(const Loader& ndi)
      : ndi{ndi}
  {
  }

  ~Receiver()
  {
    if(impl)
      ndi.recv_destroy(impl);
  }

  auto create(NDIlib_recv_create_v3_t setup) { impl = ndi.recv_create(&setup); }

  auto connect(const NDIlib_source_t* source) { return ndi.recv_connect(impl, source); }

  auto capture(
      NDIlib_video_frame_v2_t* vf, NDIlib_audio_frame_v3_t* af,
      NDIlib_metadata_frame_t* meta, uint32_t timeout)
  {
    return ndi.recv_capture(impl, vf, af, meta, timeout);
  }

  auto free_audio(NDIlib_audio_frame_v3_t* frame)
  {
    return ndi.recv_free_audio(impl, frame);
  }

  auto free_video(NDIlib_video_frame_v2_t* frame)
  {
    return ndi.recv_free_video(impl, frame);
  }

  bool has_ptz() const noexcept { return ndi.recv_ptz_is_supported(impl); }

  void zoom(float zoom) const noexcept { ndi.recv_ptz_zoom(impl, zoom); }
  void pan(float pan) noexcept { ndi.recv_ptz_pan_tilt(impl, m_pan = pan, m_tilt); }
  void tilt(float tilt) noexcept { ndi.recv_ptz_pan_tilt(impl, m_pan, m_tilt = tilt); }
  void pan_speed(float pan) noexcept
  {
    ndi.recv_ptz_pan_tilt_speed(impl, m_pan_speed = pan, m_tilt_speed);
  }
  void tilt_speed(float tilt) noexcept
  {
    ndi.recv_ptz_pan_tilt_speed(impl, m_pan_speed, m_tilt_speed = tilt);
  }
  void store_preset(int p) const noexcept { ndi.recv_ptz_store_preset(impl, p); }
  void recall_preset(int p) const noexcept { ndi.recv_ptz_recall_preset(impl, p, 0.f); }
  void auto_focus() const noexcept { ndi.recv_ptz_auto_focus(impl); }
  void focus(float pan) const noexcept { ndi.recv_ptz_focus(impl, pan); }
  void focus_speed(float pan) const noexcept { ndi.recv_ptz_focus_speed(impl, pan); }
  void white_balance_auto() const noexcept { ndi.recv_ptz_white_balance_auto(impl); }
  void white_balance_indoor() const noexcept { ndi.recv_ptz_white_balance_indoor(impl); }
  void white_balance_outdoor() const noexcept
  {
    ndi.recv_ptz_white_balance_outdoor(impl);
  }
  void white_balance_oneshot() const noexcept
  {
    ndi.recv_ptz_white_balance_oneshot(impl);
  }
  void white_balance_manual(float r, float b) const noexcept
  {
    ndi.recv_ptz_white_balance_manual(impl, r, b);
  }
  void exposure_auto() const noexcept { ndi.recv_ptz_exposure_auto(impl); }
  void exposure_manual(float pan) const noexcept
  {
    ndi.recv_ptz_exposure_manual(impl, pan);
  }

private:
  float m_pan = 0.;
  float m_tilt = 0.;
  float m_pan_speed = 0.;
  float m_tilt_speed = 0.;
};
}

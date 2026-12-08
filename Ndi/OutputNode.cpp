#include <Ndi/TimecodeEndpoint.hpp>
#include <Gfx/GfxApplicationPlugin.hpp>
#include <Ndi/ReadbackPool.hpp>
#include <Ndi/WireEncodeRenderer.hpp>
#include <Ndi/VideoFrameFormat.hpp>

#include <Gfx/GfxExecContext.hpp>
#include <Gfx/GfxParameter.hpp>
#include <Gfx/Graph/RenderList.hpp>
#include <Gfx/Graph/RenderState.hpp>
#include <Gfx/SharedOutputSettings.hpp>

#include <score/gfx/OpenGL.hpp>

#include <ossia/network/base/device.hpp>
#include <ossia/audio/bridged_audio_parameter.hpp>
#include <ossia/network/generic/generic_node.hpp>

#include <Audio/AudioTick.hpp>
#include <Audio/EngineFormat.hpp>

#include <QOffscreenSurface>

#include <atomic>
#include <functional>
#include <string>
#include <cstdint>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <QTimer>
#include <QtGui/private/qrhigles2_p.h>

#include <Ndi/OutputNode.hpp>
#include <Ndi/OutputSettings.hpp>
#include <Ndi/AudioFrame.hpp>

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/pixdesc.h>
}

#include <wobjectimpl.h>
W_OBJECT_IMPL(Ndi::OutputDevice)
namespace Ndi
{
struct OutputSettings;
struct OutputNode : score::gfx::OutputNode
{
  OutputNode(const Ndi::Loader& ndi, const Ndi::OutputSettings& set);
  virtual ~OutputNode();

  Ndi::OutputSettings m_settings;
  std::string m_formatStr;  // m_settings.format, converted once, not per frame
  std::weak_ptr<score::gfx::RenderList> m_renderer{};
  QRhiTexture* m_texture{};
  QRhiTextureRenderTarget* m_renderTarget{};
  std::function<void()> m_update;
  std::shared_ptr<score::gfx::RenderState> m_renderState{};
  // One of these is created in createRenderer, according to the format; the
  // callback below points whichever it is at the next pool buffer.
  Gfx::InvertYRenderer* m_inv_y_renderer{};
  Ndi::WireEncodeRenderer* m_wire_renderer{};

  // The picture size the render target was actually created with, which is what
  // the sender describes to the SDK. Written once in createOutput, before the
  // sender thread starts, and read by it from then on.
  QSize m_pictureSize;
  std::function<void(QRhiReadbackResult&)> m_updateReadback;
  // Readback pool. A frame handed to send_video_async stays owned by the SDK
  // until the next send, so the renderer must never target a buffer that is
  // still spoken for; the states in Ndi::ReadbackPool are what enforce that,
  // and they are what let the RGBA path send the readback itself with no copy
  // at all.
  //
  // Four buffers: at most one Queued, one Sending and one InFlight, so a Free
  // one always exists.
  static constexpr int kBuffers = 4;
  QRhiReadbackResult m_readback[kBuffers];
  Ndi::ReadbackPool<kBuffers> m_pool;
  const Ndi::Loader& m_ndi;
  Ndi::Sender m_sender;
  std::shared_ptr<Ndi::TimecodeEndpoint> m_timecode{std::make_shared<Ndi::TimecodeEndpoint>()};
  bool m_hasSender{};

  // Async sender thread members
  std::thread m_senderThread;

  void senderThreadFunc();

  void startRendering() override;
  void render() override;
  void onRendererChange() override;
  bool canRender() const override;
  void stopRendering() override;

  void setRenderer(std::shared_ptr<score::gfx::RenderList>) override;
  score::gfx::RenderList* renderer() const override;

  void createOutput(score::gfx::OutputConfiguration) override;
  void destroyOutput() override;

  std::shared_ptr<score::gfx::RenderState> renderState() const override;
  score::gfx::OutputNodeRenderer*
  createRenderer(score::gfx::RenderList& r) const noexcept override;

  Configuration configuration() const noexcept override;
};

//! Sends what the graph writes to the device's audio node, from a thread of
//! its own, through the video's sender.
class output_protocol final : public Gfx::gfx_protocol_base
{
public:
  using gfx_protocol_base::gfx_protocol_base;
  ~output_protocol() { stop_audio(); }

  std::shared_ptr<ossia::audio_bridge> bridge;
  ossia::bridged_audio_output_parameter* audio{};
  Ndi::Sender* sender{};

  void post_tick(std::size_t frames) override
  {
    if(audio)
    {
      audio->bridge().set_writer_rate(
          Audio::execution_sample_rate.load(std::memory_order_relaxed));
      audio->post_tick(frames);
    }
  }

  void start_execution() override
  {
    if(!bridge || !sender || m_thread.joinable())
      return;
    m_running = true;
    m_thread = std::thread{[this] {
      bridge->reset();
      while(m_running.load(std::memory_order_acquire))
        if(!send_available())
          std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }};
  }

  void stop_execution() override { stop_audio(); }

  void stop_audio()
  {
    m_running = false;
    if(m_thread.joinable())
      m_thread.join();
  }

private:
  static constexpr int block = 1024;

  bool send_available()
  {
    const int n = std::min(bridge->readable_frames(), block);
    if(n < 64)
      return false;
    const int nch = bridge->channels();
    m_data.resize(std::size_t(nch) * block);
    float* ptrs[ossia::audio_ring::max_channels];
    for(int c = 0; c < nch; c++)
      ptrs[c] = m_data.data() + std::size_t(c) * block;
    bridge->read(std::span<float* const>(ptrs, nch), n);

    sender->send_audio(Ndi::describeAudioFrame(
        m_data.data(), nch, n, block, int(bridge->reader_rate())));
    return true;
  }

  std::vector<float> m_data;
  std::thread m_thread;
  std::atomic_bool m_running{};
};

class ndi_output_device : public ossia::net::device_base
{
  OutputNode* m_node{};
  Gfx::gfx_node_base root;

public:
  OutputNode* node() const noexcept { return m_node; }

  ndi_output_device(
      const Ndi::Loader& ndi, const Ndi::OutputSettings& set,
      std::unique_ptr<ossia::net::protocol_base> proto, std::string name)
      : ossia::net::device_base{std::move(proto)}
      , root{
            *this, *static_cast<Gfx::gfx_protocol_base*>(m_protocol.get()),
            m_node = new OutputNode{ndi, set}, name}
  {
    const int channels = Ndi::outputAudioChannels(set.audioChannels);
    if(channels > 0)
    {
      auto& proto = *static_cast<output_protocol*>(m_protocol.get());
      const auto fmt = Audio::engineFormat(score::AppContext());
      proto.bridge = std::make_shared<ossia::audio_bridge>();
      proto.bridge->prepare(
          channels, fmt.rate, fmt.rate, fmt.max_block, 1024,
          {.mode = ossia::audio_bridge_mode::back_pressure, .max_latency_ms = 500.});
      auto node = std::make_unique<ossia::net::generic_node>("audio", *this, root);
      auto param = std::make_unique<ossia::bridged_audio_output_parameter>(
          *node, proto.bridge, fmt.max_block);
      proto.audio = param.get();
      proto.sender = &m_node->m_sender;
      node->set_parameter(std::move(param));
      root.add_child(std::move(node));
    }
  }

  ~ndi_output_device()
  {
    auto& proto = *static_cast<output_protocol*>(m_protocol.get());
    proto.stop_audio();
    proto.audio = nullptr;
    proto.sender = nullptr;
  }

  const Gfx::gfx_node_base& get_root_node() const override { return root; }
  Gfx::gfx_node_base& get_root_node() override { return root; }
};

OutputNode::OutputNode(const Ndi::Loader& ndi, const Ndi::OutputSettings& set)
    : score::gfx::OutputNode{}
    , m_settings{set}
    , m_ndi{ndi}
    , m_sender{m_ndi, set.path.toStdString()}
{
  input.push_back(new score::gfx::Port{this, {}, score::gfx::Types::Image, {}});

  // Converted once here rather than per frame: toStdString() goes through
  // toUtf8(), which mallocs and frees a QByteArray, and the sender thread is a
  // realtime path. describeVideoFrame takes a string_view, so nothing needs a
  // fresh std::string.
  m_formatStr = m_settings.format.toStdString();

  // A format this addon cannot send would otherwise be discovered per frame, in
  // describeVideoFrame, on the sender thread, one refusal at a time.
  if(!Ndi::findWireFormat(m_formatStr))
  {
    qWarning() << "Ndi::OutputNode: unsupported output format"
               << m_settings.format << "-- nothing will be sent";
  }
}

OutputNode::~OutputNode()
{
  // Ensure sender thread is stopped
  if(m_pool.m_running)
  {
    m_pool.requestStop();
    if(m_senderThread.joinable())
      m_senderThread.join();
  }

  // The last frame handed to send_video_async is still owned by the SDK: the
  // call that releases it is send_destroy, and that lives in ~Sender, a member,
  // which does not run until after this body. Freeing the staging frames here
  // would hand the SDK freed memory to read -- measured as 8 of 8 frames
  // corrupted on the wire, and invisible to ASan because libndi is not
  // instrumented. Synchronise explicitly first.
  m_sender.flush_async();

}

void OutputNode::senderThreadFunc()
{
  while(m_pool.m_running)
  {
    const int idx = m_pool.acquireForSending();
    if(idx < 0)
      continue;

    // Read directly from the readback buffer
    auto& readback = m_readback[idx];

    // The readback's own geometry is NOT the picture's, and how it differs
    // depends on the format: UYVYEncoder writes an RGBA8 target at half width
    // (two pixels per texel), a planar format's framestore is taller than the
    // picture, and a padded readback is wider than either. So the picture size
    // comes from the render target that was actually created, and the stride
    // from the bytes that actually came back, divided by the number of rows the
    // FORMAT says are in a framestore.
    const int width = m_pictureSize.width();
    const int height = m_pictureSize.height();

    NDIlib_video_frame_v2_t ndiFrame{};
    ndiFrame.frame_rate_N = this->m_settings.rate * 10000;
    ndiFrame.frame_rate_D = 10000;

    // The GPU produced these bytes in the wire format already -- RGBA straight
    // from the scene, UYVY through UYVYEncoder -- so there is nothing to convert
    // and nothing to copy. The stride comes from the readback because the
    // backend may pad rows.
    const int stride = Ndi::readbackStride(
        readback.data.size(), Ndi::framestoreRows(m_formatStr, height));
    if(!Ndi::describeVideoFrame(
           m_formatStr, (const uint8_t*)readback.data.data(), width, height,
           stride, ndiFrame))
    {
      m_pool.releaseUnsent(idx);
      continue;
    }

    // This call is the synchronising event for the previous frame: the SDK
    // has finished with that buffer and starts reading this one.
    ndiFrame.timecode = m_timecode->timecodeToSend(ossia::sync::host_now_ns());
    m_sender.send_video_async(ndiFrame);

    m_pool.markSent(idx);
  }
}

bool OutputNode::canRender() const
{
  return bool(m_renderState);
}

void OutputNode::startRendering()
{
  // Idempotent on purpose. Graph::createAllRenderLists stops every output
  // before starting it, but Graph::createSingleRenderList -- the inspector's
  // texture-port preview -- calls startRendering() with no stopRendering()
  // ahead of it, on an output that may already be running. Assigning to a
  // joinable std::thread calls std::terminate(), so that path would take the
  // whole application down rather than misbehave.
  if(m_senderThread.joinable())
    return;

  // A rebuild reuses this node with a brand-new renderer that reads back into
  // buffer 0; clear anything the previous run left behind first.
  m_pool.reset();
  m_pool.m_running = true;
  m_senderThread = std::thread(&OutputNode::senderThreadFunc, this);
}

void OutputNode::render()
{
  if(m_update)
    m_update();

  auto renderer = m_renderer.lock();
  if(renderer && m_renderState)
  {
    auto rhi = m_renderState->rhi;
    QRhiCommandBuffer* cb{};
    if(rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess)
      return;

    renderer->render(*cb);

    rhi->endOffscreenFrame();

    if(renderer->renderers.size() > 1)
    {
      if(m_sender.get_no_connections(0) > 0)
      {
        m_pool.queueForSend();
      }
    }

    {
      auto& rb = m_readback[m_pool.advanceToFreeBuffer()];
      if(m_wire_renderer)
        m_wire_renderer->updateReadback(rb);
      else if(m_inv_y_renderer)
        m_inv_y_renderer->updateReadback(rb);
    }
  }
}

score::gfx::OutputNode::Configuration OutputNode::configuration() const noexcept
{
  return {.manualRenderingRate = 1000. / m_settings.rate};
}
void OutputNode::onRendererChange() { }

void OutputNode::stopRendering()
{
  m_pool.requestStop();
  if(m_senderThread.joinable())
    m_senderThread.join();
}

void OutputNode::setRenderer(std::shared_ptr<score::gfx::RenderList> r)
{
  m_renderer = r;
}

score::gfx::RenderList* OutputNode::renderer() const
{
  return m_renderer.lock().get();
}

void OutputNode::createOutput(score::gfx::OutputConfiguration conf)
{
  m_renderState = score::gfx::createRenderState(
      conf.graphicsApi, QSize(m_settings.width, m_settings.height), nullptr);
  if(!m_renderState || !m_renderState->rhi)
  {
    qWarning() << "Ndi::OutputNode: failed to create QRhi";
    m_renderState.reset();
    return;
  }
  m_renderState->outputSize = m_renderState->renderSize;
  m_pictureSize = m_renderState->renderSize;

  auto rhi = m_renderState->rhi;

  // A 16-bit wire format wants more than 8 bits to encode from, or its extra
  // bits are 8-bit values scaled up. The scene renders into RGBA16F for those,
  // the way DirectVideoOutputNode does for the same reason (prefersFloatRender).
  const bool wantsFloat = Ndi::ndiEncoding(m_formatStr).floatRender;
  const auto texFormat
      = wantsFloat ? QRhiTexture::RGBA16F : QRhiTexture::RGBA8;
  if(wantsFloat && !rhi->isTextureFormatSupported(texFormat))
  {
    qWarning() << "Ndi::OutputNode: no RGBA16F render target available;"
               << m_settings.format
               << "will be encoded from 8-bit precision";
  }
  m_texture = rhi->newTexture(
      rhi->isTextureFormatSupported(texFormat) ? texFormat : QRhiTexture::RGBA8,
      m_renderState->renderSize, 1,
      QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource);
  m_texture->create();
  m_renderTarget = rhi->newTextureRenderTarget({m_texture});
  m_renderState->renderPassDescriptor
      = m_renderTarget->newCompatibleRenderPassDescriptor();
  m_renderTarget->setRenderPassDescriptor(m_renderState->renderPassDescriptor);
  m_renderTarget->create();

  if(conf.onReady)
    conf.onReady();
}

void OutputNode::destroyOutput()
{
  if(!m_renderState)
    return;

  // Before anything touches the QRhi: the GpuResourceRegistry owns QRhiBuffers
  // (GpuResourceRegistry::env, raw_camera, ...) whose wrappers must be deleted
  // while the QRhi is still alive. score::gfx::OutputNode::releaseRegistry()
  // says so in as many words -- "concrete subclasses MUST call this from
  // destroyOutput() BEFORE the QRhi is torn down" -- and skipping it leaves the
  // Vulkan allocator holding live blocks at vmaDestroyAllocator:
  //
  //   ASSERT "Some allocations were not freed before destruction of this
  //           memory block!" (vk_mem_alloc.h)
  //
  // This never showed while the node forced OpenGL, because there is no VMA
  // there to complain. ScreenNode::destroyOutput carries the same call for the
  // same reason. It is idempotent.
  releaseRegistry();

  delete m_renderTarget;
  m_renderTarget = nullptr;

  delete m_renderState->renderPassDescriptor;
  m_renderState->renderPassDescriptor = nullptr;

  delete m_texture;
  m_texture = nullptr;

  m_renderState->destroy();
  m_renderState.reset();
}

std::shared_ptr<score::gfx::RenderState> OutputNode::renderState() const
{
  return m_renderState;
}

score::gfx::OutputNodeRenderer*
OutputNode::createRenderer(score::gfx::RenderList& r) const noexcept
{
  score::gfx::TextureRenderTarget rt{
      .texture = m_texture,
      .renderPass = m_renderState->renderPassDescriptor,
      .renderTarget = m_renderTarget};
  auto& readback0 = const_cast<QRhiReadbackResult&>(m_readback[0]);
  auto* self = const_cast<OutputNode*>(this);

  // A rebuild lands here with a fresh renderer bound to buffer 0, which is what
  // ReadbackPool::reset() in startRendering() lines the pool back up with.
  if(Ndi::ndiEncoding(m_formatStr).hasEncoder())
  {
    // Convert on the GPU, through score::gfx's encoder for this wire format.
    // The encoder folds the Y-flip into the same shader, so there is no
    // InvertYRenderer in this path at all -- and no sws_scale on the sender
    // thread, which at 2160p cost 21.5 ms against a 16.67 ms budget.
    auto* enc = new Ndi::WireEncodeRenderer{
        *this, rt, readback0, m_formatStr,
        Ndi::colorSpaceSettingFromName(m_settings.colorSpace)};
    self->m_wire_renderer = enc;
    self->m_inv_y_renderer = nullptr;
    return enc;
  }

  // RGBA and RGBX: the scene texture is already those bytes.
  auto* inv = new Gfx::InvertYRenderer{*this, rt, readback0};
  self->m_inv_y_renderer = inv;
  self->m_wire_renderer = nullptr;
  return inv;
}

OutputDevice::OutputDevice(
    const Device::DeviceSettings& settings, const score::DocumentContext& ctx)
    : Gfx::GfxOutputDevice{settings, ctx}
{
  if(Ndi::outputAudioChannels(
         settings.deviceSpecificSettings.value<Ndi::OutputSettings>().audioChannels)
     > 0)
    m_capas.nodeKinds |= Device::NodeKind::AudioOut;
}

OutputDevice::~OutputDevice() { }

void OutputDevice::disconnect()
{
  GfxOutputDevice::disconnect();
  auto prev = std::move(m_dev);
  m_dev = {};
  deviceChanged(prev.get(), nullptr);
}

bool OutputDevice::reconnect()
{
  disconnect();

  try
  {
    auto& ndi = Loader::instance();
    if(!ndi.available())
      return false;
    auto plug = m_ctx.findPlugin<Gfx::DocumentPlugin>();
    if(plug)
    {
      auto set = m_settings.deviceSpecificSettings.value<Ndi::OutputSettings>();

      m_protocol = new output_protocol{plug->exec};
      m_dev = std::make_unique<ndi_output_device>(
          ndi, set, std::unique_ptr<ossia::net::protocol_base>(m_protocol),
          m_settings.name.toStdString());
      deviceChanged(nullptr, m_dev.get());
    }
  }
  catch(std::exception& e)
  {
    qDebug() << "Could not connect: " << e.what();
  }
  catch(...)
  {
    // TODO save the reason of the non-connection.
  }

  return connected();
}
std::shared_ptr<TimecodeEndpoint> OutputDevice::timecode() const noexcept
{
  if(auto d = static_cast<ndi_output_device*>(m_dev.get()))
    return d->node()->m_timecode;
  return nullptr;
}
}

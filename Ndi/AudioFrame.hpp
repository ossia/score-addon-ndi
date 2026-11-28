#pragma once
#include <cstddef>
#include <cstdint>

#include <Processing.NDI.Lib.h>

namespace Ndi
{
//! A frame of planar float audio, channel c at planar + c * channel_stride.
inline NDIlib_audio_frame_v3_t describeAudioFrame(
    const float* planar, int channels, int frames, int channel_stride, int rate) noexcept
{
  NDIlib_audio_frame_v3_t frame{};
  frame.sample_rate = rate;
  frame.no_channels = channels;
  frame.no_samples = frames;
  frame.timecode = NDIlib_send_timecode_synthesize;
  frame.FourCC = NDIlib_FourCC_audio_type_FLTP;
  frame.p_data = reinterpret_cast<uint8_t*>(const_cast<float*>(planar));
  frame.channel_stride_in_bytes = int(channel_stride * sizeof(float));
  return frame;
}
}

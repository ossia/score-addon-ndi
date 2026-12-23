#pragma once
#include <QString>

namespace Ndi
{
struct OutputSettings
{
  QString path;
  int width{};
  int height{};
  double rate{};
  QString format;     // RGBA, UYVY, P216...
  QString colorSpace; // see Ndi::ColorSpaceSetting; empty means the default
  QString audioChannels; // empty or "0": no audio
};

inline int outputAudioChannels(const QString& s) noexcept
{
  bool ok{};
  const int n = s.toInt(&ok);
  return ok && n > 0 ? n : 0;
}
}

#pragma once
#include <Sync/EndpointFactory.hpp>

namespace Ndi
{
//! The timecode of an NDI input's frames, and of an NDI output's
class SyncFactory final : public Sync::EndpointFactory
{
  SCORE_CONCRETE("5b0f3d82-9c4a-4e7f-b26d-8c3e0a1f4d95")
public:
  QString kind() const override;
  QString nodeName() const override { return QStringLiteral("timecode"); }
  QString prettyName() const override;
  QString shortName() const override;
  bool isClock() const override;
  bool supports(const UuidKey<Device::ProtocolFactory>& p) const override;
  bool canReceive(const UuidKey<Device::ProtocolFactory>& p) const override;
  bool canSend(const UuidKey<Device::ProtocolFactory>& p) const override;
  std::vector<Sync::Option> options() const override;
  std::shared_ptr<ossia::sync::endpoint>
  make(Device::DeviceInterface& dev, const Device::SyncEndpointSettings& s) const override;
};
}

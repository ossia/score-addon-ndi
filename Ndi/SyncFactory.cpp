#include "SyncFactory.hpp"

#include <Ndi/InputFactory.hpp>
#include <Ndi/InputNode.hpp>
#include <Ndi/OutputFactory.hpp>
#include <Ndi/OutputNode.hpp>
#include <Ndi/TimecodeEndpoint.hpp>

#include <QObject>

namespace Ndi
{
namespace
{
bool isInput(const UuidKey<Device::ProtocolFactory>& p)
{
  return p == InputFactory::static_concreteKey();
}
bool isOutput(const UuidKey<Device::ProtocolFactory>& p)
{
  return p == OutputFactory::static_concreteKey();
}
}

QString SyncFactory::kind() const
{
  return QStringLiteral("ndi-timecode");
}
QString SyncFactory::prettyName() const
{
  return QObject::tr("NDI Timecode");
}
QString SyncFactory::shortName() const
{
  return QStringLiteral("NDI");
}
bool SyncFactory::isClock() const
{
  return true;
}
bool SyncFactory::supports(const UuidKey<Device::ProtocolFactory>& p) const
{
  return isInput(p) || isOutput(p);
}
bool SyncFactory::canReceive(const UuidKey<Device::ProtocolFactory>& p) const
{
  return isInput(p);
}
bool SyncFactory::canSend(const UuidKey<Device::ProtocolFactory>& p) const
{
  return isOutput(p);
}

std::vector<Sync::Option> SyncFactory::options() const
{
  Sync::Option offset{
      "offset", QObject::tr("Offset"), Sync::Option::Double, "0", {}, {}, -86400, 86400};
  offset.suffix = QStringLiteral(" s");
  offset.sendOnly = true;
  return {offset};
}

std::shared_ptr<ossia::sync::endpoint>
SyncFactory::make(Device::DeviceInterface& dev, const Device::SyncEndpointSettings& s) const
{
  if(auto in = dynamic_cast<InputDevice*>(&dev))
    return in->listenTimecode();
  if(auto out = dynamic_cast<OutputDevice*>(&dev))
  {
    auto tc = out->timecode();
    if(tc)
      tc->setOffset(option(s, "offset").toDouble());
    return tc;
  }
  return {};
}
}

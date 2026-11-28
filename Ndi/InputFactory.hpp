#pragma once
#include <Device/Protocol/DeviceInterface.hpp>
#include <Device/Protocol/DeviceSettings.hpp>
#include <Device/Protocol/ProtocolFactoryInterface.hpp>
#include <Device/Protocol/ProtocolSettingsWidget.hpp>

#include <Gfx/GfxDevice.hpp>
#include <Gfx/SharedInputSettings.hpp>

#include <Ndi/InputSettings.hpp>

#include <QComboBox>
#include <QLineEdit>

#include <score_addon_ndi_export.h>

#include <memory>

class QLabel;
class QPushButton;
class QSpinBox;
namespace Audio
{
class BridgeSettingsWidget;
}
class QTimer;
namespace Gfx
{
class CameraPreviewWidget;
}
namespace Ndi
{
struct Finder;

class InputFactory final : public Gfx::SharedInputProtocolFactory
{
  SCORE_CONCRETE("ae78b7c6-6400-483e-b45b-fd6ff87ec700")
public:
  QString prettyName() const noexcept override;
  QUrl manual() const noexcept override;

  Device::DeviceEnumerators
  getEnumerators(const score::DocumentContext& ctx) const override;

  Device::DeviceInterface* makeDevice(
      const Device::DeviceSettings& settings,
      const Explorer::DeviceDocumentPlugin& plugin,
      const score::DocumentContext& ctx) override;
  const Device::DeviceSettings& defaultSettings() const noexcept override;

  Device::ProtocolSettingsWidget* makeSettingsWidget() override;

  // Ndi::InputSettings adds a field to the shared struct, so the base class's
  // serializers would drop it.
  QVariant makeProtocolSpecificSettings(const VisitorVariant& visitor) const override;
  void serializeProtocolSpecificSettings(
      const QVariant& data, const VisitorVariant& visitor) const override;
};

class SCORE_ADDON_NDI_EXPORT InputSettingsWidget final
    : public Gfx::SharedInputSettingsWidget
{
public:
  InputSettingsWidget(QWidget* parent = nullptr);
  ~InputSettingsWidget();

  Device::DeviceSettings getSettings() const override;
  void setSettings(const Device::DeviceSettings& settings) override;

private:
  void timerEvent(QTimerEvent* ev) override;
  void refreshSources();
  void restartPreview();
  void updateProperties();

  QComboBox* m_source{};
  QComboBox* m_colorSpace{};
  QComboBox* m_receiveFormat{};
  QComboBox* m_deinterlace{};
  QSpinBox* m_audioChannels{};
  Audio::BridgeSettingsWidget* m_audioBuffering{};
  QPushButton* m_refresh{};
  Gfx::CameraPreviewWidget* m_preview{};
  QLabel* m_properties{};
  QTimer* m_debounce{};

  std::unique_ptr<Ndi::Finder> m_finder;
  int m_discoveryTimer{};
  int m_propertiesTimer{};
};

}

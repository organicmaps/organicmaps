#include "qt/routing_settings_dialog.hpp"

#include "qt/qt_common/translations.hpp"

#include "map/framework.hpp"

#include "routing/router.hpp"

#include "platform/settings.hpp"

#include "geometry/mercator.hpp"

#include "base/assert.hpp"
#include "base/string_utils.hpp"

#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMessageBox>

namespace qt
{
namespace
{
char constexpr kDelim[] = " ,\t";
std::string const kShowTurnsSettings = "show_turns_desktop";
std::string const kUseDebugGuideSettings = "use_debug_guide_desktop";
std::string const kUseCachedRoutingSettings = "use_cached_settings_desktop";
std::string const kStartCoordsCachedSettings = "start_coords_desktop";
std::string const kFinishCoordsCachedSettings = "finish_coords_desktop";
std::string const kRouterTypeCachedSettings = "router_type_desktop";

routing::RouterType LoadRouterType()
{
  int type = 0;
  if (settings::Get(kRouterTypeCachedSettings, type) && type >= 0 &&
      type < static_cast<int>(routing::RouterType::Count))
    return static_cast<routing::RouterType>(type);
  return routing::RouterType::Vehicle;
}
}  // namespace

// static
bool RoutingSettings::TurnsEnabled()
{
  return settings::IsEnabled(kShowTurnsSettings);
}

bool RoutingSettings::UseDebugGuideTrack()
{
  return settings::IsEnabled(kUseDebugGuideSettings);
}

// static
std::optional<ms::LatLon> RoutingSettings::GetCoordsFromString(std::string const & input)
{
  ms::LatLon coords;
  strings::SimpleTokenizer iter(input, kDelim);
  if (!iter || !strings::to_double(*iter, coords.m_lat) || !mercator::ValidLat(coords.m_lat))
    return {};
  ++iter;
  if (!iter || !strings::to_double(*iter, coords.m_lon) || !mercator::ValidLon(coords.m_lon))
    return {};
  ++iter;
  if (iter)
    return {};
  return coords;
}

// static
std::optional<ms::LatLon> RoutingSettings::GetCoords(bool start)
{
  std::string input;
  settings::TryGet(start ? kStartCoordsCachedSettings : kFinishCoordsCachedSettings, input);
  return GetCoordsFromString(input);
}

// static
void RoutingSettings::LoadSession(Framework & framework)
{
  if (settings::IsEnabled(kUseCachedRoutingSettings))
    framework.GetRoutingManager().SetRouter(LoadRouterType());
  else
  {
    settings::Delete(kUseCachedRoutingSettings);
    settings::Delete(kShowTurnsSettings);
    settings::Delete(kUseDebugGuideSettings);
    settings::Delete(kStartCoordsCachedSettings);
    settings::Delete(kFinishCoordsCachedSettings);
    settings::Delete(kRouterTypeCachedSettings);
  }
}

RoutingSettings::RoutingSettings(QWidget * parent, Framework & framework, std::string const * guideTrackName)
  : QDialog(parent)
  , m_framework(framework)
{
  setWindowTitle(Tr("routing_settings"));
  QVBoxLayout * layout = new QVBoxLayout(this);

  {
    QFrame * frame = new QFrame(this);
    frame->setFrameShape(QFrame::Box);
    QFormLayout * form = new QFormLayout(frame);

    auto const addCoordLine = [&](QString const & title, std::string const & key)
    {
      std::string text;
      settings::TryGet(key, text);
      auto * input = new QLineEdit(QString::fromStdString(text), frame);
      input->setPlaceholderText(Tr("routing_coordinates_hint"));
      form->addRow(title, input);
      return input;
    };
    m_startInput = addCoordLine(Tr("choose_start_location"), kStartCoordsCachedSettings);
    m_finishInput = addCoordLine(Tr("choose_destination"), kFinishCoordsCachedSettings);

    using routing::RouterType;
    m_routerType = new QComboBox(frame);
    m_routerType->addItem(Tr("routing_options_driving"), static_cast<int>(RouterType::Vehicle));
    m_routerType->addItem(Tr("routing_options_walking"), static_cast<int>(RouterType::Pedestrian));
    m_routerType->addItem(Tr("routing_options_cycling"), static_cast<int>(RouterType::Bicycle));
    m_routerType->addItem(Tr("public_transport"), static_cast<int>(RouterType::Transit));
    m_routerType->addItem(Tr("ruler"), static_cast<int>(RouterType::Ruler));
    m_routerType->setCurrentIndex(m_routerType->findData(static_cast<int>(LoadRouterType())));
    form->addRow(Tr("routing_mode"), m_routerType);

    m_showTurnsCheckbox = new QCheckBox({}, frame);
    m_showTurnsCheckbox->setChecked(TurnsEnabled());
    form->addRow(Tr("show_route_turns"), m_showTurnsCheckbox);

    m_useDebugGuideCheckbox = new QCheckBox({}, frame);
    m_useDebugGuideCheckbox->setChecked(UseDebugGuideTrack());
    form->addRow("Use debug guide track:", m_useDebugGuideCheckbox);

    if (guideTrackName)
    {
      auto * label =
          new QLabel(guideTrackName->empty() ? Tr("unnamed_track") : QString::fromStdString(*guideTrackName), frame);
      label->setTextFormat(Qt::PlainText);
      form->addRow(label);
    }

    layout->addWidget(frame);
  }

  {
    m_saveSessionCheckbox = new QCheckBox(Tr("remember_routing_settings"), this);
    m_saveSessionCheckbox->setChecked(settings::IsEnabled(kUseCachedRoutingSettings));
    layout->addWidget(m_saveSessionCheckbox);
  }

  {
    auto * buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Horizontal, this);
    QObject::connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    QObject::connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    layout->addWidget(buttonBox);
  }
}

void RoutingSettings::accept()
{
  auto const start = m_startInput->text().trimmed().toStdString();
  auto const finish = m_finishInput->text().trimmed().toStdString();
  if ((!start.empty() && !GetCoordsFromString(start)) || (!finish.empty() && !GetCoordsFromString(finish)))
  {
    QMessageBox::warning(this, windowTitle(), Tr("invalid_route_coordinates"));
    return;
  }

  ASSERT(m_routerType->currentData().isValid(), ());
  int const routerType = m_routerType->currentData().toInt();
  settings::Update({{kStartCoordsCachedSettings, start},
                    {kFinishCoordsCachedSettings, finish},
                    {kShowTurnsSettings, settings::ToString(m_showTurnsCheckbox->isChecked())},
                    {kUseDebugGuideSettings, settings::ToString(m_useDebugGuideCheckbox->isChecked())},
                    {kUseCachedRoutingSettings, settings::ToString(m_saveSessionCheckbox->isChecked())},
                    {kRouterTypeCachedSettings, settings::ToString(routerType)}});
  m_framework.GetRoutingManager().SetRouter(static_cast<routing::RouterType>(routerType));
  QDialog::accept();
}
}  // namespace qt

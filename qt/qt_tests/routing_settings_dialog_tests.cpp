#include "testing/testing.hpp"

#include "qt/routing_settings_dialog.hpp"

#include "map/framework.hpp"

#include "platform/settings.hpp"

#include "base/scope_guard.hpp"

#include <QtCore/QTimer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>

#include <map>
#include <string>

UNIT_TEST(RoutingSettings_InvalidCoordinatesDoNotCommit)
{
  static int argc = 0;
  static QApplication app(argc, nullptr);
  Framework framework;
  auto const originalRouter = framework.GetRoutingManager().GetRouter();
  auto const snapshot = []
  {
    std::map<std::string, std::string> values;
    for (auto key : {"show_turns_desktop", "use_debug_guide_desktop", "use_cached_settings_desktop",
                     "start_coords_desktop", "finish_coords_desktop", "router_type_desktop", "router"})
      settings::TryGet(key, values[key]);
    return values;
  };
  auto const before = snapshot();
  SCOPE_GUARD(restore, [&] { settings::Update(before); });

  qt::RoutingSettings dialog(nullptr, framework, {});
  auto const edits = dialog.findChildren<QLineEdit *>();
  TEST_EQUAL(edits.size(), 2, ());
  auto * buttons = dialog.findChild<QDialogButtonBox *>();
  auto * router = dialog.findChild<QComboBox *>();
  router->setCurrentIndex((router->currentIndex() + 1) % router->count());
  for (auto * box : dialog.findChildren<QCheckBox *>())
    box->toggle();
  dialog.show();

  edits[0]->setText("10, 11");
  for (auto const * input : {"invalid", "91, 20", "12 13 14"})
  {
    edits[1]->setText(input);
    QTimer::singleShot(0, &dialog, []
    {
      auto * warning = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
      TEST(warning, ());
      warning->accept();
    });
    buttons->button(QDialogButtonBox::Ok)->click();
    TEST(dialog.isVisible(), ());
    TEST(snapshot() == before, ());
  }
  buttons->button(QDialogButtonBox::Cancel)->click();
  TEST(snapshot() == before, ());
  TEST_EQUAL(framework.GetRoutingManager().GetRouter(), originalRouter, ());

  dialog.show();
  edits[1]->clear();
  buttons->button(QDialogButtonBox::Ok)->click();
  TEST_EQUAL(dialog.result(), QDialog::Accepted, ());
  TEST_EQUAL(qt::RoutingSettings::GetCoords(true).value(), ms::LatLon(10, 11), ());
  TEST(!qt::RoutingSettings::GetCoords(false), ());
  TEST_EQUAL(static_cast<int>(framework.GetRoutingManager().GetRouter()), router->currentData().toInt(), ());
}

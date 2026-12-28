#include "testing/testing.hpp"

#include "qt/routing_settings_dialog.hpp"

#include "map/framework.hpp"

#include "storage/routing_helpers.hpp"

#include "platform/settings.hpp"

#include "base/scope_guard.hpp"

#include <QtCore/QTimer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>

#include <map>
#include <string>
#include <utility>

namespace routing_settings_dialog_tests
{
UNIT_TEST(RoutingSettings_InvalidCoordinatesDoNotCommit)
{
  static int argc = 0;
  static QApplication app(argc, nullptr);
  Framework framework(FrameworkParams{}, false);
  framework.GetRoutingManager().Init(routing::CreateNumMwmIds(framework.GetStorage()));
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

  qt::RoutingSettings dialog(nullptr, framework, nullptr);
  auto const edits = dialog.findChildren<QLineEdit *>();
  TEST_EQUAL(edits.size(), 2, ());
  auto * buttons = dialog.findChild<QDialogButtonBox *>();
  auto * router = dialog.findChild<QComboBox *>();
  router->setCurrentIndex((router->currentIndex() + 1) % router->count());
  for (auto * box : dialog.findChildren<QCheckBox *>())
    box->toggle();
  dialog.show();

  for (auto const & [start, finish] :
       {std::pair{"10", ""}, {"91, 20", ""}, {"10, 11", "invalid"}, {"10, 11", "10, 181"}, {"10, 11", "12 13 14"}})
  {
    edits[0]->setText(start);
    edits[1]->setText(finish);
    bool warned = false;
    QTimer::singleShot(0, &dialog, [&warned]
    {
      if (auto * warning = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
      {
        warned = true;
        warning->accept();
      }
    });
    buttons->button(QDialogButtonBox::Ok)->click();
    TEST(warned, (start, finish));
    TEST(dialog.isVisible(), ());
    TEST(snapshot() == before, ());
  }
  buttons->button(QDialogButtonBox::Cancel)->click();
  TEST(snapshot() == before, ());
  TEST_EQUAL(framework.GetRoutingManager().GetRouter(), originalRouter, ());

  dialog.show();
  edits[0]->setText("10, 11");
  edits[1]->setText("   ");
  buttons->button(QDialogButtonBox::Ok)->click();
  TEST_EQUAL(dialog.result(), QDialog::Accepted, ());
  TEST_EQUAL(qt::RoutingSettings::GetCoords(true).value(), ms::LatLon(10, 11), ());
  TEST(!qt::RoutingSettings::GetCoords(false), ());
  TEST_EQUAL(static_cast<int>(framework.GetRoutingManager().GetRouter()), router->currentData().toInt(), ());
}
}  // namespace routing_settings_dialog_tests

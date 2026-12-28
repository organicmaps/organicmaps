#include "testing/testing.hpp"

#include "qt/editor_dialog.hpp"
#include "qt/qt_common/translations.hpp"

#include "map/framework.hpp"

#include "indexer/classificator.hpp"
#include "indexer/editable_map_object.hpp"

#include <QtWidgets/QApplication>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>

#include <array>

namespace editor_dialog_tests
{
QApplication & App()
{
  static int argc = 0;
  static QApplication app(argc, nullptr);
  return app;
}

UNIT_TEST(EditorDialog_CuisineCodesSurviveSavingInAnotherLanguage)
{
  std::string const language = "fr";
  auto translator = qt::InstallTranslator(App(), {&language, 1});
  Framework framework(FrameworkParams{}, false);
  osm::EditableMapObject place;
  place.SetType(classif().GetTypeByPath({"amenity", "restaurant"}));
  place.SetCuisines(std::vector<std::string>{"italian", "pizza"});
  place.SetEditableProperties({{}, false, false, true});
  auto const original = place.GetCuisines();

  EditorDialog dialog(nullptr, place);
  auto const field =
      dialog.findChild<QLineEdit *>(QString::fromStdString(DebugPrint(osm::MapObject::MetadataID::FMD_CUISINE)));
  TEST(field != nullptr, ());
  auto const codes = field->text().split(';');
  TEST_EQUAL(codes.size(), 2, ());
  TEST(codes.contains("italian") && codes.contains("pizza"), (field->text().toStdString()));
  dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
  TEST_EQUAL(dialog.result(), QDialog::Accepted, ());
  TEST_EQUAL(place.GetCuisines(), original, ());
}

UNIT_TEST(EditorDialog_LocalizedStreetEdits)
{
  App();
  Framework framework(FrameworkParams{}, false);
  osm::EditableMapObject place;
  place.SetType(classif().GetTypeByPath({"amenity", "restaurant"}));
  place.SetEditableProperties({{}, false, true, false});
  place.SetStreet({"East / West", "Est / Ouest"});
  place.SetNearbyStreets({{"Other", "Autre"}});

  EditorDialog dialog(nullptr, place);
  dialog.findChild<QLineEdit *>("addr:housenumber")->setText("10");
  dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
  TEST_EQUAL(place.GetHouseNumber(), "10", ());
  TEST_EQUAL(place.GetStreet().m_defaultName, "East / West", ());
  TEST_EQUAL(place.GetStreet().m_localizedName, "Est / Ouest", ());

  auto const editStreet = [&](auto edit)
  {
    EditorDialog edited(nullptr, place);
    edit(*edited.findChild<QComboBox *>("addr:street"));
    edited.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
  };
  editStreet([](QComboBox & street) { street.setEditText(street.currentText().replace("East", "South")); });
  TEST_EQUAL(place.GetStreet().m_defaultName, "South / West", ());
  TEST(place.GetStreet().m_localizedName.empty(), ());

  // Typing a suggestion does not necessarily change the selected index.
  editStreet([](QComboBox & street) { street.setEditText(street.itemText(1)); });
  TEST_EQUAL(place.GetStreet().m_defaultName, "Other", ());
  TEST_EQUAL(place.GetStreet().m_localizedName, "Autre", ());

  for (auto const & input : {"One / Two", ""})
  {
    editStreet([input](QComboBox & street) { street.setEditText(input); });
    TEST_EQUAL(place.GetStreet().m_defaultName, input, ());
    TEST(place.GetStreet().m_localizedName.empty(), ());
  }
}

UNIT_TEST(EditorDialog_DeleteButtonReturnsDestructiveResult)
{
  App();
  Framework framework(FrameworkParams{}, false);
  osm::EditableMapObject place;
  place.SetType(classif().GetTypeByPath({"amenity", "restaurant"}));
  EditorDialog dialog(nullptr, place);
  auto * buttons = dialog.findChild<QDialogButtonBox *>();
  for (auto * button : buttons->buttons())
    if (buttons->buttonRole(button) == QDialogButtonBox::DestructiveRole)
    {
      button->click();
      TEST_EQUAL(dialog.result(), QDialogButtonBox::DestructiveRole, ());
      return;
    }
  TEST(false, ("No delete button"));
}

UNIT_TEST(EditorDialog_InternetValuesSurviveSavingInAnotherLanguage)
{
  std::string const language = "fr";
  auto translator = qt::InstallTranslator(App(), {&language, 1});
  Framework framework(FrameworkParams{}, false);
  using feature::Internet;
  std::array const values = {Internet::Unknown,  Internet::Wlan, Internet::Wired,
                             Internet::Terminal, Internet::Yes,  Internet::No};
  for (size_t i = 0; i < values.size(); ++i)
  {
    osm::EditableMapObject place;
    place.SetType(classif().GetTypeByPath({"amenity", "restaurant"}));
    place.SetInternet(values[i]);
    place.SetEditableProperties({{osm::MapObject::MetadataID::FMD_INTERNET}, false, false, false});

    EditorDialog dialog(nullptr, place);
    auto * field = dialog.findChild<QComboBox *>("internet_access");
    TEST(field != nullptr, ());
    TEST_EQUAL(field->currentData().toInt(), static_cast<int>(values[i]), ());
    TEST_EQUAL(field->itemText(field->findData(static_cast<int>(Internet::Yes))).toStdString(), "Oui", ());

    auto const selected = values[(i + 1) % values.size()];
    field->setCurrentIndex(field->findData(static_cast<int>(selected)));
    dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
    TEST_EQUAL(dialog.result(), QDialog::Accepted, ());
    TEST_EQUAL(place.GetInternet(), selected, ());
  }
}
}  // namespace editor_dialog_tests

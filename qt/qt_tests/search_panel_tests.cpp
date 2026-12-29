#include "testing/testing.hpp"

#include "qt/search_panel.hpp"

#include <QtGui/QGuiApplication>
#include <QtGui/QTextBlock>
#include <QtGui/QTextDocument>
#include <QtGui/QTextFragment>

namespace search_panel_tests
{
UNIT_TEST(SearchPanel_HighlightKeepsLiteralTitle)
{
  int argc = 0;
  QGuiApplication app(argc, nullptr);
  search::Result result("Big <Farm & Lake>", "Big <Farm & Lake> ");
  QTextDocument document;
  document.setHtml(qt::HighlightedSearchTitle(result));
  TEST_EQUAL(document.toPlainText().toStdString(), result.GetString(), ());

  result.AddHighlightRange({5, 4});
  result.AddHighlightRange({12, 4});
  document.setHtml(qt::HighlightedSearchTitle(result));
  TEST_EQUAL(document.toPlainText().toStdString(), result.GetString(), ());
  QString highlighted;
  for (auto it = document.begin().begin(); !it.atEnd(); ++it)
  {
    auto const fragment = it.fragment();
    if (fragment.charFormat().hasProperty(QTextFormat::ForegroundBrush))
      highlighted += fragment.text();
  }
  TEST_EQUAL(highlighted.toStdString(), "FarmLake", ());
}
}  // namespace search_panel_tests

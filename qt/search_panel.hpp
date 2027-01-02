#pragma once

#include "search/mode.hpp"
#include "search/result.hpp"

#include "base/thread_checker.hpp"

#include <QtGui/QIcon>
#include <QtGui/QPixmap>
#include <QtWidgets/QWidget>

class QCheckBox;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTimer;

class Framework;

namespace qt
{
class DrawWidget;

inline QString HighlightedSearchTitle(search::Result const & result)
{
  // Highlight offsets refer to the unescaped title.
  auto const name = QString::fromStdString(result.GetString());
  QString html;
  int pos = 0;
  for (size_t i = 0; i < result.GetHighlightRangesCount(); ++i)
  {
    auto const [start, length] = result.GetHighlightRange(i);
    html += name.mid(pos, start - pos).toHtmlEscaped();
    html += "<font color=\"green\">";
    html += name.mid(start, length).toHtmlEscaped();
    html += "</font>";
    pos = start + length;
  }
  html += name.mid(pos).toHtmlEscaped();
  return html;
}

class SearchPanel : public QWidget
{
  DrawWidget * m_pDrawWidget;
  QTableWidget * m_pTable;
  QLineEdit * m_pEditor;
  QPushButton * m_pClearButton;
  QTimer * m_pAnimationTimer;
  QCheckBox * m_isCategory;

  QIcon m_clearIcon;
  QPixmap m_busyIcon;

  search::Results m_results;

  search::Mode m_mode;
  uint64_t m_timestamp;
  bool m_fitWhenReady = false;

  ThreadChecker m_threadChecker;

  Q_OBJECT

public:
  SearchPanel(DrawWidget * drawWidget, QWidget * parent);

  static std::string GetCurrentInputLocale();

private:
  virtual void hideEvent(QHideEvent *);

  void RunSearch();
  void ClearTable();

  void StartBusyIndicator();
  void StopBusyIndicator();

private slots:
  void OnSearchModeChanged(int mode);
  void OnSearchPanelItemClicked(int row, int column);
  void OnSearchTextChanged(QString const & str);
  void OnReturnPressed();
  void OnEverywhereSearchResults(uint64_t timestamp, search::Results results);

  void OnAnimationTimer();
  void OnClearButton();

  bool Try3dModeCmd(std::string const & str);
  bool TryTrafficSimplifiedColorsCmd(std::string const & str);

private:
  Framework & GetFramework() const;
};
}  // namespace qt

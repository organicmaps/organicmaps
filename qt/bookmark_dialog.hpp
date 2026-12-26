#pragma once

#include "map/bookmark_helpers.hpp"

#include <QtWidgets/QApplication>
#include <QtWidgets/QDialog>

#include <string>

class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QPushButton;

class Framework;

namespace qt
{
class BookmarkDialog : public QDialog
{
  Q_OBJECT

public:
  BookmarkDialog(QWidget * parent, Framework & framework);
  ~BookmarkDialog() override;

  void ShowModal();

private slots:
  void OnItemClick(QTreeWidgetItem * item, int column);
  void OnCloseClick();
  void OnImportClick();
  void OnExportClick(FileType fileType);
  void OnDeleteClick();

private:
  void FillTree();
  void OnAsyncLoadingStarted();
  void OnAsyncLoadingFinished();
  void OnAsyncLoadingFileSuccess(std::string const & fileName, bool isTemporaryFile);
  void OnAsyncLoadingFileError(std::string const & fileName, bool isTemporaryFile);

  QTreeWidget * m_tree;
  Framework & m_framework;
};
}  // namespace qt

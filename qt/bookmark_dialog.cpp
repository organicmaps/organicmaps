#include "qt/bookmark_dialog.hpp"
#include "qt/bookmark_export.hpp"
#include "qt/qt_common/translations.hpp"

#include "map/bookmark_helpers.hpp"
#include "map/bookmark_manager.hpp"
#include "map/framework.hpp"

#include "platform/measurement_utils.hpp"

#include <QtCore/QPointer>

#include <QtWidgets/QFileDialog>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QTreeWidget>
#include <QtWidgets/QVBoxLayout>

namespace qt
{
using namespace std::placeholders;
namespace
{
enum ItemType
{
  CategoryItem = QTreeWidgetItem::UserType,
  BookmarkItem,
  TrackItem
};

uint64_t GetItemId(QTreeWidgetItem const * item)
{
  return item->data(0, Qt::UserRole).toULongLong();
}

QTreeWidgetItem * AddItem(QTreeWidgetItem * parent, QString const & title, ItemType type, uint64_t id)
{
  auto * item = new QTreeWidgetItem(parent, {title, Tr("zoom_to_country")}, type);
  item->setData(0, Qt::UserRole, QVariant::fromValue<qulonglong>(id));
  return item;
}
}  // namespace

BookmarkDialog::BookmarkDialog(QWidget * parent, Framework & framework)
  : QDialog(parent, Qt::WindowTitleHint | Qt::WindowSystemMenuHint)
  , m_framework(framework)
{
  setWindowModality(Qt::WindowModal);

  QPushButton * closeButton = new QPushButton(Tr("close"), this);
  closeButton->setDefault(true);
  connect(closeButton, &QAbstractButton::clicked, this, &BookmarkDialog::OnCloseClick);

  QPushButton * deleteButton = new QPushButton(Tr("delete"), this);
  connect(deleteButton, &QAbstractButton::clicked, this, &BookmarkDialog::OnDeleteClick);

  QPushButton * importButton = new QPushButton(Tr("bookmarks_import"), this);
  connect(importButton, &QAbstractButton::clicked, this, &BookmarkDialog::OnImportClick);

  QPushButton * exportKmzButton = new QPushButton(Tr("export_file"), this);
  connect(exportKmzButton, &QAbstractButton::clicked, this, [this] { OnExportClick(FileType::Kml); });

  QPushButton * exportGpxButton = new QPushButton(Tr("export_file_gpx"), this);
  connect(exportGpxButton, &QAbstractButton::clicked, this, [this] { OnExportClick(FileType::Gpx); });

  QPushButton * exportGeoJsonButton = new QPushButton(Tr("export_file_geojson"), this);
  connect(exportGeoJsonButton, &QAbstractButton::clicked, this, [this] { OnExportClick(FileType::GeoJson); });

  m_tree = new QTreeWidget(this);
  m_tree->setColumnCount(2);
  QStringList columnLabels;
  columnLabels << Tr("bookmarks_and_tracks") << "";
  m_tree->setHeaderLabels(columnLabels);
  m_tree->setSelectionBehavior(QAbstractItemView::SelectionBehavior::SelectItems);
  connect(m_tree, &QTreeWidget::itemClicked, this, &BookmarkDialog::OnItemClick);
  QHBoxLayout * horizontalLayout = new QHBoxLayout();
  horizontalLayout->addStretch();
  horizontalLayout->addWidget(importButton);
  horizontalLayout->addWidget(exportKmzButton);
  horizontalLayout->addWidget(exportGpxButton);
  horizontalLayout->addWidget(exportGeoJsonButton);
  horizontalLayout->addWidget(deleteButton);
  horizontalLayout->addWidget(closeButton);

  QVBoxLayout * verticalLayout = new QVBoxLayout();
  verticalLayout->addWidget(m_tree);
  verticalLayout->addLayout(horizontalLayout);
  setLayout(verticalLayout);

  setWindowTitle(Tr("bookmarks_and_tracks"));
  resize(700, 600);

  BookmarkManager::AsyncLoadingCallbacks callbacks;
  callbacks.m_onStarted = std::bind(&BookmarkDialog::OnAsyncLoadingStarted, this);
  callbacks.m_onFinished = std::bind(&BookmarkDialog::OnAsyncLoadingFinished, this);
  callbacks.m_onFileSuccess = std::bind(&BookmarkDialog::OnAsyncLoadingFileSuccess, this, _1, _2);
  callbacks.m_onFileError = std::bind(&BookmarkDialog::OnAsyncLoadingFileError, this, _1, _2);
  m_framework.GetBookmarkManager().SetAsyncLoadingCallbacks(std::move(callbacks));
}

BookmarkDialog::~BookmarkDialog()
{
  // Loading notifications read these callbacks when they reach the GUI thread.
  m_framework.GetBookmarkManager().SetAsyncLoadingCallbacks({});
}

void BookmarkDialog::OnAsyncLoadingStarted()
{
  FillTree();
}

void BookmarkDialog::OnAsyncLoadingFinished()
{
  FillTree();
}

void BookmarkDialog::OnAsyncLoadingFileSuccess(std::string const & fileName, bool isTemporaryFile)
{
  LOG(LINFO, ("OnAsyncLoadingFileSuccess", fileName, isTemporaryFile));
}

void BookmarkDialog::OnAsyncLoadingFileError(std::string const & fileName, bool isTemporaryFile)
{
  LOG(LERROR, ("OnAsyncLoadingFileError", fileName, isTemporaryFile));
}

void BookmarkDialog::OnItemClick(QTreeWidgetItem * item, int column)
{
  if (column != 1)
    return;

  auto const id = GetItemId(item);
  switch (item->type())
  {
  case CategoryItem:
    done(0);
    m_framework.ShowBookmarkCategory(id);
    break;
  case BookmarkItem:
    done(0);
    m_framework.ShowBookmark(id);
    break;
  case TrackItem:
    done(0);
    m_framework.ShowTrack(id);
    break;
  }
}

void BookmarkDialog::OnCloseClick()
{
  done(0);
}

void BookmarkDialog::OnImportClick()
{
  auto const files = QFileDialog::getOpenFileNames(this /* parent */, Tr("bookmarks_import"), QString() /* dir */,
                                                   Tr("bookmark_files_filter"));

  for (auto const & name : files)
  {
    auto const file = name.toStdString();
    if (file.empty())
      continue;

    m_framework.GetBookmarkManager().LoadBookmark(file, false /* isTemporaryFile */);
  }
}

void BookmarkDialog::OnExportClick(FileType exportedFileType)
{
  auto const selected = m_tree->selectedItems();
  if (selected.empty())
  {
    QMessageBox ask(this);
    ask.setIcon(QMessageBox::Information);
    ask.setText(Tr("select_bookmark_category_to_export"));
    ask.addButton(Tr("ok"), QMessageBox::NoRole);
    ask.exec();
    return;
  }

  if (selected.front()->type() != CategoryItem)
  {
    QMessageBox ask(this);
    ask.setIcon(QMessageBox::Warning);
    ask.setText(Tr("selected_item_not_bookmark_category"));
    ask.addButton(Tr("ok"), QMessageBox::NoRole);
    ask.exec();
    return;
  }

  // The save dialog runs an event loop that can rebuild the category tree.
  auto const categoryId = GetItemId(selected.front());
  QString caption, filter;
  switch (exportedFileType)
  {
  case FileType::Gpx:
    caption = Tr("export_file_gpx");
    filter = Tr("gpx_filter");
    break;
  case FileType::GeoJson:
    caption = Tr("export_file_geojson");
    filter = Tr("geojson_filter");
    break;
  default: caption = Tr("export_file"); filter = Tr("kmz_filter");
  }

  auto const name = QFileDialog::getSaveFileName(this /* parent */, caption, QString() /* dir */, filter);
  if (name.isEmpty())
    return;

  m_framework.GetBookmarkManager().PrepareFileForSharing(
      {categoryId}, [self = QPointer<BookmarkDialog>(this), name](BookmarkManager::SharingResult const & result)
  {
    auto const success = result.m_code == BookmarkManager::SharingResult::Code::Success &&
                         SaveExportedFile(QString::fromStdString(result.m_sharingPath), name);
    if (!self)
      return;

    QMessageBox ask(self.data());
    ask.setIcon(success ? QMessageBox::Information : QMessageBox::Critical);
    ask.setText(success ? Tr("bookmarks_exported")
                        : Tr("bookmarks_export_error")
                              .arg(result.m_errorString.empty() ? Tr("cannot_save_selected_file")
                                                                : QString::fromStdString(result.m_errorString)));
    ask.addButton(Tr("ok"), QMessageBox::NoRole);
    ask.exec();
  }, exportedFileType);
}

void BookmarkDialog::OnDeleteClick()
{
  auto & bm = m_framework.GetBookmarkManager();
  for (auto const item : m_tree->selectedItems())
  {
    switch (item->type())
    {
    case CategoryItem:
      if (item->parent()->childCount() == 1)
      {
        QMessageBox::information(this, windowTitle(), Tr("cannot_delete_last_bookmark_category"));
        return;
      }
      bm.GetEditSession().DeleteBmCategory(GetItemId(item), true);
      break;
    case BookmarkItem: bm.GetEditSession().DeleteBookmark(GetItemId(item)); break;
    case TrackItem: bm.GetEditSession().DeleteTrack(GetItemId(item)); break;
    default: continue;
    }
    FillTree();
    return;
  }

  QMessageBox ask(this);
  ask.setIcon(QMessageBox::Warning);
  ask.setText(Tr("select_bookmark_item_to_delete"));
  ask.addButton(Tr("ok"), QMessageBox::NoRole);
  ask.exec();
}

void BookmarkDialog::FillTree()
{
  m_tree->setSortingEnabled(false);
  m_tree->clear();

  auto * categoriesItem = new QTreeWidgetItem(QStringList{Tr("categories")});

  auto const & bm = m_framework.GetBookmarkManager();

  if (!bm.IsAsyncLoadingInProgress())
  {
    for (auto catId : bm.GetUnsortedBmGroupsIdList())
    {
      auto * categoryItem =
          AddItem(categoriesItem, QString::fromStdString(bm.GetCategoryName(catId)), CategoryItem, catId);

      for (auto bookmarkId : bm.GetUserMarkIds(catId))
      {
        auto const bookmark = bm.GetBookmark(bookmarkId);
        auto name = GetPreferredBookmarkStr(bookmark->GetName());
        if (name.empty())
        {
          name = measurement_utils::FormatLatLon(mercator::YToLat(bookmark->GetPivot().y),
                                                 mercator::XToLon(bookmark->GetPivot().x), true /* withComma */);
        }
        AddItem(categoryItem, Tr("bookmark_title_with_type").arg(QString::fromStdString(name)), BookmarkItem,
                bookmarkId);
      }

      for (auto trackId : bm.GetTrackIds(catId))
      {
        auto const track = bm.GetTrack(trackId);
        auto const trackName = track->GetName();
        auto const name = trackName.empty() ? Tr("unnamed_track") : QString::fromStdString(trackName);
        auto * trackItem = AddItem(categoryItem, Tr("track_title_with_type").arg(name), TrackItem, trackId);
        trackItem->setForeground(0, Qt::darkGreen);
      }
      for (auto areaId : bm.GetAreaIds(catId))
      {
        auto const & area = *bm.GetArea(areaId);
        auto name = QString::fromStdString(GetPreferredBookmarkStr(area.m_name));
        if (name.isEmpty())
          name = Tr("unnamed_area");
        auto * areaItem = new QTreeWidgetItem(categoryItem, QStringList{Tr("area_title_with_type").arg(name)});
        // Areas have category controls but no individual show/delete actions.
        areaItem->setFlags(areaItem->flags() & ~Qt::ItemIsSelectable);
      }
    }
  }
  else
  {
    new QTreeWidgetItem(categoriesItem, QStringList{Tr("please_wait")});
  }

  m_tree->addTopLevelItem(categoriesItem);
  m_tree->expandAll();
  m_tree->setCurrentItem(categoriesItem);

  m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
}

void BookmarkDialog::ShowModal()
{
  FillTree();
  exec();
}
}  // namespace qt

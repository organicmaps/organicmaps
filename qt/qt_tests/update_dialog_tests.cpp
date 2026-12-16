#include "testing/testing.hpp"

#include "qt/map_import.hpp"
#include "qt/qt_common/translations.hpp"
#include "qt/update_dialog.hpp"

#include "map/framework.hpp"

#include "storage/queued_country.hpp"

#include "platform/gui_thread.hpp"
#include "platform/mwm_version.hpp"
#include "platform/platform.hpp"
#include "platform/platform_tests_support/scoped_dir.hpp"
#include "platform/platform_tests_support/scoped_file.hpp"
#include "platform/platform_tests_support/writable_dir_changer.hpp"

#include "coding/files_container.hpp"

#include "base/scope_guard.hpp"
#include "base/timer.hpp"

#include "defines.hpp"

#include <QtCore/QDate>
#include <QtCore/QFile>
#include <QtCore/QMetaObject>
#include <QtCore/QTemporaryDir>
#include <QtWidgets/QAbstractItemDelegate>
#include <QtWidgets/QApplication>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStyleOptionViewItem>
#include <QtWidgets/QTreeWidget>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>

namespace
{
class QueuedGuiThread : public base::TaskLoop
{
public:
  PushResult Push(Task && task) override
  {
    std::lock_guard lock(m_mutex);
    m_tasks.push_back(std::move(task));
    m_ready.notify_one();
    return {true, kNoId};
  }

  PushResult Push(Task const & task) override { return Push(Task(task)); }

  Task TakeTask()
  {
    std::unique_lock lock(m_mutex);
    TEST(m_ready.wait_for(lock, std::chrono::seconds(10), [this] { return !m_tasks.empty(); }), ("No GUI task queued"));
    auto task = std::move(m_tasks.front());
    m_tasks.pop_front();
    return task;
  }

private:
  std::mutex m_mutex;
  std::condition_variable m_ready;
  std::deque<Task> m_tasks;
};

// TODO: Would be nice to share this part between similar tests.
void EnsureApp()
{
  if (!QApplication::instance())
  {
    static int argc = 0;
    static QApplication app(argc, nullptr);
  }
}

void CheckChildrenSortedAlphabetically(QTreeWidgetItem const * parent)
{
  for (int i = 1; i < parent->childCount(); ++i)
  {
    auto const * previous = parent->child(i - 1);
    auto const * current = parent->child(i);

    // Compare with Qt's own item comparator (same one QTreeWidget sorts with),
    // valid only because we assert the country column is the sort key below.
    TEST(!(*current < *previous), ("Expected alphabetical order, but got", previous->text(0).toStdString(), "before",
                                   current->text(0).toStdString()));
  }
}

void CheckSubtreeSortedAlphabetically(QTreeWidgetItem const * parent)
{
  CheckChildrenSortedAlphabetically(parent);
  for (int i = 0; i < parent->childCount(); ++i)
    CheckSubtreeSortedAlphabetically(parent->child(i));
}
}  // namespace

UNIT_TEST(UpdateDialog_EntireTreeIsSortedAlphabetically)
{
  EnsureApp();

  Framework framework(FrameworkParams{}, false);
  qt::UpdateDialog dialog(nullptr, framework, QLocale());
  dialog.FillTreeForTesting();

  QTreeWidget const & tree = dialog.GetTreeForTesting();
  TEST_EQUAL(tree.topLevelItemCount(), 1, ());

  QTreeWidgetItem const * root = tree.topLevelItem(0);
  CheckSubtreeSortedAlphabetically(root);

  // #3877: the browse list must sort by the visible country column, not the hidden rank.
  constexpr int kCountryColumn = 0;  // KColumnIndexCountry
  TEST_EQUAL(tree.sortColumn(), kCountryColumn, ());
}

UNIT_TEST(MapImport_MixedBatchShowsRequiredDate)
{
  EnsureApp();
  auto guiThread = std::make_unique<QueuedGuiThread>();
  auto * queued = guiThread.get();
  GetPlatform().SetGuiThread(std::move(guiThread));
  SCOPE_GUARD(restoreGuiThread, [] { GetPlatform().SetGuiThread(std::make_unique<platform::GuiThread>()); });
  auto translator = qt::InstallTranslator(*static_cast<QApplication *>(QApplication::instance()), {});
  Framework framework;
  QTemporaryDir dir;
  auto const source = QString::fromStdString(GetPlatform().ResourcesDir()) + "WorldCoasts.mwm";
  auto const renamed = dir.filePath(QString::fromUtf8("Küste (2).mwm"));
  TEST(QFile::copy(source, renamed), ());
  auto const older = dir.filePath("old.mwm");
  {
    FilesContainerW file(older.toStdString());
    auto writer = file.GetWriter(VERSION_FILE_TAG);
    version::WriteVersion(*writer, base::YYMMDDToSecondsSinceEpoch(200101));
  }
  QWidget parent;
  qt::ImportMapFiles(&parent, framework, {dir.filePath("missing.twm"), renamed, older}, QLocale());
  while (!parent.findChild<QMessageBox *>())
    queued->TakeTask()();
  auto * box = parent.findChild<QMessageBox *>();
  TEST(box, ());
  TEST_EQUAL(box->text().toStdString(), "0 imported, 2 skipped, 1 failed", ());
  auto const details = box->detailedText();
  TEST(details.startsWith("missing.twm") && details.contains(qt::Tr("map_import_read_error")), ());
  TEST(details.contains("WorldCoasts") && details.contains(qt::Tr("map_import_already_installed")), ());
  auto const version = framework.GetStorage().GetCurrentDataVersion();
  QDate const required(2000 + version / 10000, version / 100 % 100, version % 100);
  TEST(details.contains(QLocale().toString(required, QLocale::LongFormat)), (details.toStdString()));
  TEST(QFile::exists(renamed), ());
}

UNIT_TEST(UpdateDialog_ConfirmStandaloneTerrainRemoval)
{
  EnsureApp();
  auto translator = qt::InstallTranslator(*static_cast<QApplication *>(QApplication::instance()), {});
  Framework framework(FrameworkParams{}, false);
  auto & storage = framework.GetStorage();
  auto const & block = storage.GetTerrainGrid().GetBlock(0);
  QTemporaryDir dir;
  auto const path = dir.filePath(QString::fromStdString(block.m_id) + ".twm");
  TEST(QFile::copy(QString::fromStdString(GetPlatform().ResourcesDir()) + "N43E007.twm", path), ());
  storage.RegisterLocalTerrainFiles({{block.m_id, block.m_version, path.toStdString(), block.m_rect}});
  storage.SetTerrainCallbacks([](auto const &) {}, [&](auto const & files)
  {
    for (auto const & file : files)
      storage.OnTerrainFileDeregistered(file);
  });
  qt::UpdateDialog dialog(nullptr, framework, QLocale());
  dialog.show();
  QApplication::processEvents();
  QPushButton * remove = nullptr;
  for (auto * button : dialog.findChildren<QPushButton *>())
    if (button->text() == qt::Tr("remove_unused_terrain"))
      remove = button;
  TEST(remove && remove->isVisible(), ());
  auto const respond = [&](QMessageBox::StandardButton action)
  {
    QTimer::singleShot(0, &dialog, [action]
    {
      auto * box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
      TEST(box, ());
      box->button(action)->click();
    });
    remove->click();
    QApplication::processEvents();
  };
  respond(QMessageBox::Cancel);
  TEST(QFile::exists(path) && remove->isVisible(), ());
  respond(QMessageBox::Yes);
  TEST(!QFile::exists(path) && !remove->isVisible(), ());
}

UNIT_TEST(UpdateDialog_RootRefreshPreservesProgressAndCancellation)
{
  EnsureApp();
  Framework framework(FrameworkParams{}, false);
  auto & storage = framework.GetStorage();
  qt::UpdateDialog dialog(nullptr, framework, QLocale());
  dialog.FillTreeForTesting();
  auto const * root = dialog.GetTreeForTesting().topLevelItem(0);
  auto const status = root->text(1);
  auto const size = root->text(2);
  storage::QueuedCountry request(storage.GetCountryFile("Monaco"), "Monaco", MapFileType::Map,
                                 storage.GetCurrentDataVersion(), {},
                                 std::make_shared<storage::diffs::DiffsDataSource>());
  request.Subscribe(storage);
  request.OnStartDownloading();
  auto const bytes = static_cast<int64_t>(request.GetDownloadSize());
  request.OnDownloadProgress({bytes / 2, bytes});
  auto const progress = root->text(2);
  TEST(progress != size, ());
  QApplication::processEvents();
  TEST(root->text(1) != status && root->text(2) == progress, ());

  storage.CancelDownloadNode("Monaco");
  QApplication::processEvents();
  TEST(root->text(1) == status && root->text(2) == size, ());
}

UNIT_TEST(UpdateDialog_QueuedSearchResultAfterDestruction)
{
  EnsureApp();
  auto guiThread = std::make_unique<QueuedGuiThread>();
  auto * queued = guiThread.get();
  GetPlatform().SetGuiThread(std::move(guiThread));
  SCOPE_GUARD(restoreGuiThread, [] { GetPlatform().SetGuiThread(std::make_unique<platform::GuiThread>()); });

  Framework framework(FrameworkParams{}, false);
  framework.GetSearchAPI().OnViewportChanged(m2::RectD(-1, -1, 1, 1));
  auto dialog = std::make_unique<qt::UpdateDialog>(nullptr, framework, QLocale());
  TEST(QMetaObject::invokeMethod(dialog.get(), "OnQueryTextChanged", Qt::DirectConnection,
                                 Q_ARG(QString, QString("France"))),
       ());

  // Hold a real search result until the dialog and its cancellation have finished.
  auto task = queued->TakeTask();
  dialog.reset();
  task();
}

UNIT_TEST(UpdateDialog_LocalizedSizesFitColumn)
{
  EnsureApp();
  auto const direction = QApplication::layoutDirection();
  SCOPE_GUARD(restoreDirection, [direction] { QApplication::setLayoutDirection(direction); });
  QLocale const regionalLocale;
  Framework framework(FrameworkParams{}, false);
  for (std::string const language : {"en", "de", "fr-CA", "ar", "zh-Hans-HK"})
  {
    auto translator = qt::InstallTranslator(*static_cast<QApplication *>(QApplication::instance()), {&language, 1});
    qt::UpdateDialog dialog(nullptr, framework, qt::GetDataSizeLocale(*translator));
    dialog.FillTreeForTesting();
    dialog.show();
    QApplication::processEvents();

    auto const & tree = dialog.GetTreeForTesting();
    QStyleOptionViewItem option;
    option.initFrom(&tree);
    option.widget = &tree;
    int constexpr kSizeColumn = 2;
    auto const * root = tree.topLevelItem(0);
    TEST(root != nullptr && root->childCount() > 0, (language));
    for (int i = 0; i < root->childCount(); ++i)
    {
      auto const * item = root->child(i);
      auto const index = tree.indexFromItem(item, kSizeColumn);
      auto const requiredWidth = tree.itemDelegate()->sizeHint(option, index).width();
      TEST_GREATER_OR_EQUAL(tree.columnWidth(kSizeColumn), requiredWidth,
                            (language, item->text(kSizeColumn).toStdString()));
    }
    TEST(QLocale() == regionalLocale, (language));
  }
}

UNIT_TEST(UpdateDialog_RootSizesDuringUpdate)
{
  EnsureApp();
  WritableDirChanger const dir("root-sizes", WritableDirChanger::SettingsDirPolicy::UseWritableDir);
  platform::tests_support::ScopedDir const old("250101");
  platform::tests_support::ScopedFile const map("250101/Uruguay.mwm", std::string(1024, 'a'));
  std::string const language = "en";
  auto translator = qt::InstallTranslator(*static_cast<QApplication *>(QApplication::instance()), {&language, 1});
  QLocale const locale = qt::GetDataSizeLocale(*translator);
  Framework framework(FrameworkParams{}, false);
  auto & storage = framework.GetStorage();
  storage.RegisterAllLocalMaps();
  qt::UpdateDialog dialog(nullptr, framework, locale);
  dialog.FillTreeForTesting();
  auto const * root = dialog.GetTreeForTesting().topLevelItem(0);
  int constexpr kSizeColumn = 2;
  auto const sizeText = [&](qint64 downloaded, qint64 total)
  {
    return qt::Tr("downloader_of")
        .arg(locale.formattedDataSize(downloaded, 0, QLocale::DataSizeTraditionalFormat),
             locale.formattedDataSize(total, 0, QLocale::DataSizeTraditionalFormat));
  };

  storage::NodeAttrs attrs;
  storage.GetNodeAttrs(storage.GetRootId(), attrs);
  auto const installed = sizeText(attrs.m_localMwmSize, attrs.m_mwmSize);
  TEST_GREATER_OR_EQUAL(attrs.m_localMwmSize, 1024, ());
  TEST_EQUAL(root->text(kSizeColumn).toStdString(), installed.toStdString(), ());

  storage::CountryId const id = "Uruguay";
  storage::QueuedCountry country(storage.GetCountryFile(id), id, MapFileType::Map, storage.GetCurrentDataVersion(), {},
                                 std::make_shared<storage::diffs::DiffsDataSource>());
  country.Subscribe(storage);
  country.OnStartDownloading();
  QApplication::processEvents();
  auto const active = sizeText(0, country.GetDownloadSize());
  TEST_NOT_EQUAL(active.toStdString(), installed.toStdString(), ());
  TEST_EQUAL(root->text(kSizeColumn).toStdString(), active.toStdString(), ());
  storage.CancelDownloadNode(id);
  QApplication::processEvents();
  TEST_EQUAL(root->text(kSizeColumn).toStdString(), installed.toStdString(), ());
}

UNIT_TEST(UpdateDialog_MapAndTerrainUseTheSameProgressRow)
{
  EnsureApp();

  Framework framework(FrameworkParams{}, false);
  qt::UpdateDialog dialog(nullptr, framework, QLocale());
  dialog.FillTreeForTesting();

  auto const & tree = dialog.GetTreeForTesting();
  auto * row = tree.topLevelItem(0);
  while (row->childCount() != 0)
    row = row->child(0);
  auto const id = row->data(0, Qt::UserRole).toString().toStdString();
  auto const status = row->text(1);
  auto const size = row->text(2);
  TEST(!size.isEmpty(), (id));

  // Terrain-only updates advance the same country row. The percentages follow the default
  // locale, also with non-Latin digits.
  QLocale const defaultLocale;
  SCOPE_GUARD(restoreLocale, [defaultLocale] { QLocale::setDefault(defaultLocale); });
  for (auto const & locale : {QLocale::c(), QLocale(QLocale::Arabic, QLocale::Egypt)})
  {
    QLocale::setDefault(locale);
    auto const percent = [&locale](qulonglong value)
    { return (locale.toString(value) + locale.percent()).toStdString(); };
    auto const name = locale.name().toStdString();
    dialog.OnCountryDownloadProgress(id, {0, 0, 5, 10});
    TEST_EQUAL(row->text(1).toStdString(), status.toStdString(), (id, name));
    TEST_EQUAL(row->text(2).toStdString(), percent(50), (id, name));
    dialog.OnCountryDownloadProgress(id, {100, 100, 15, 30});
    TEST_EQUAL(row->text(2).toStdString(), percent(88), (id, name));
  }
}

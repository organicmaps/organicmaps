#include "qt/map_import.hpp"

#include "qt/qt_common/translations.hpp"
#include "qt/update_dialog.hpp"

#include "map/framework.hpp"

#include "storage/map_import.hpp"

#include "base/assert.hpp"

#include <utility>

#include <QtCore/QDate>
#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtCore/QUrl>
#include <QtGui/QDesktopServices>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QProgressDialog>
#include <QtWidgets/QPushButton>

namespace qt
{
namespace
{
void AddUpdateAction(QMessageBox & dialog)
{
  QString url;
#ifdef OMIM_DESKTOP_UPDATE_URL
  url = OMIM_DESKTOP_UPDATE_URL;
#elif defined(OMIM_OS_LINUX)
  if (!qEnvironmentVariableIsEmpty("FLATPAK_ID"))
    url = "https://flathub.org/apps/app.organicmaps.desktop";
#endif
  auto * button = dialog.addButton(url.isEmpty() ? Tr("map_import_build_instructions") : Tr("map_import_update_app"),
                                   QMessageBox::ActionRole);
  if (url.isEmpty())
    url = "https://github.com/organicmaps/organicmaps/blob/master/docs/INSTALL.md";
  auto * parent = dialog.parentWidget();
  QObject::connect(button, &QPushButton::clicked, parent, [parent, url]
  {
    if (!QDesktopServices::openUrl(QUrl(url)))
      QMessageBox::information(parent, Tr("map_import_title"), url);
  });
}

void ShowResults(QWidget * parent, Framework & framework, QLocale const & locale, QStringList const & paths,
                 std::vector<storage::MapImportResult> const & results)
{
  ASSERT_EQUAL(results.size(), static_cast<size_t>(paths.size()), ());
  QStringList details;
  int imported = 0, skipped = 0;
  bool updateApp = false, downloadMaps = false;
  for (qsizetype i = 0; i < paths.size(); ++i)
  {
    using enum storage::MapImportStatus;
    auto const & result = results[i];
    auto const status = result.m_status;
    imported += status == Imported;
    skipped += status == AlreadyInstalled || status == NewerInstalled || status == FileTooOld || status == Cancelled;
    updateApp |= status == AppTooOld;
    downloadMaps |= status == FileTooOld;

    auto const mapName = framework.GetStorage().GetImportMapName(result);
    auto const name = mapName.empty() ? QFileInfo(paths[i]).fileName() : QString::fromStdString(mapName);
    auto message = Tr(result.GetMessageKey());
    if (status == FileTooOld)
    {
      auto const v = result.m_version;
      message = message.arg(locale.toString(QDate(2000 + v / 10000, v / 100 % 100, v % 100), QLocale::LongFormat));
    }
    details.append(name + " — " + message);
  }

  auto * dialog = new QMessageBox(parent);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(Tr("map_import_title"));
  dialog->setTextFormat(Qt::PlainText);
  if (paths.size() == 1)
    dialog->setText(details.front());
  else
  {
    dialog->setText(Tr("map_import_summary").arg(imported).arg(skipped).arg(paths.size() - imported - skipped));
    dialog->setDetailedText(details.join('\n'));
  }
  dialog->setStandardButtons(QMessageBox::Close);
  if (updateApp)
    AddUpdateAction(*dialog);
  if (downloadMaps)
  {
    auto * download = dialog->addButton(Tr("download_maps"), QMessageBox::ActionRole);
    QObject::connect(download, &QPushButton::clicked, parent, [parent, &framework, locale]
    { UpdateDialog(parent, framework, locale).ShowModal(); }, Qt::QueuedConnection);
  }
  dialog->open();
}
}  // namespace

void ImportMapFiles(QWidget * parent, Framework & framework, QStringList const & paths, QLocale const & locale)
{
  std::vector<storage::MapImportSource> sources;
  sources.reserve(paths.size());
  for (auto const & path : paths)
    sources.push_back({path.toStdString(), {}});

  auto * progress = new QProgressDialog(Tr("map_import_progress"), Tr("cancel"), 0, 0, parent);
  progress->setAutoReset(false);
  progress->setMinimumDuration(500);
  progress->setValue(0);
  auto job = framework.ImportMaps(std::move(sources), [progress = QPointer(progress), &framework, paths,
                                                       locale](std::vector<storage::MapImportResult> results)
  {
    if (!progress)
      return;
    progress->reset();
    progress->deleteLater();
    ShowResults(progress->parentWidget(), framework, locale, paths, results);
  });
  QObject::connect(progress, &QProgressDialog::canceled, parent, std::move(job));
}
}  // namespace qt

#include "testing/testing.hpp"

#include "qt/map_file_open.hpp"

#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtGui/QFileOpenEvent>

#include <chrono>
#include <future>

#ifdef Q_OS_MACOS
#include <sys/stat.h>
#endif

namespace map_file_open_tests
{
using qt::MapFileOpen;
using Startup = MapFileOpen::Startup;

UNIT_TEST(MapFileOpen_QueueUntilReady)
{
  auto * app = QCoreApplication::instance();
  QString const path = QFileInfo(QString::fromUtf8("Zürich (1).MWM")).absoluteFilePath();
  QString const terrain = QFileInfo("copies.v2/block.TwM").absoluteFilePath();

  QTemporaryDir dir;
  TEST(dir.isValid(), ());
  MapFileOpen receiver;
  TEST(receiver.Start({path, "a.gpx", "a.mwm.ready", "b.mwmdiff", terrain}, dir.path()) == Startup::Primary, ());
  TEST(receiver.HasPendingFiles(), ());

  QList<QStringList> batches;
  receiver.SetHandler([&](QStringList const & files) { batches.append(files); });
  TEST(!receiver.HasPendingFiles(), ());
  QFileOpenEvent other(QString("track.kml"));
  QCoreApplication::sendEvent(app, &other);
  QFileOpenEvent remote(QUrl("https://example.com/unavailable.mwm"));
  QCoreApplication::sendEvent(app, &remote);
  QCoreApplication::processEvents();
  TEST((batches == QList<QStringList>{{path, terrain}}), ());
}

UNIT_TEST(MapFileOpen_FinderSelections)
{
  QTemporaryDir dir;
  TEST(dir.isValid(), ());
  MapFileOpen receiver;
  TEST(receiver.Start({}, dir.path()) == Startup::Primary, ());
  TEST(!receiver.HasPendingFiles(), ());
  QString const path = QFileInfo("selected.twm").absoluteFilePath();
  QString const map = QFileInfo("region.mwm").absoluteFilePath();
  QCoreApplication::postEvent(QCoreApplication::instance(), new QFileOpenEvent(path));
  QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
  TEST(receiver.HasPendingFiles(), ());
  QList<QStringList> batches;
  receiver.SetHandler([&](QStringList const & files) { batches.append(files); });
  QCoreApplication::processEvents();
  TEST((batches == QList<QStringList>{{path}}), ());

  // Cocoa delivers one event per file in a Finder selection.
  for (auto const & file : {map, path})
  {
    QFileOpenEvent event(file);
    QCoreApplication::sendEvent(QCoreApplication::instance(), &event);
  }
  QCoreApplication::processEvents();
  TEST((batches == QList<QStringList>{{path}, {map, path}}), ());
}

UNIT_TEST(MapFileOpen_AbandonedProfileLock)
{
  QTemporaryDir dir;
  TEST(dir.isValid(), ());
  // After a crash a new Flatpak process can have the same PID and executable name.
  QFile stale(dir.filePath(".organicmaps.lock"));
  TEST(stale.open(QIODevice::WriteOnly), ());
  auto const name = QFileInfo(QCoreApplication::applicationFilePath()).fileName().toUtf8();
  auto const contents = QByteArray::number(QCoreApplication::applicationPid()) + '\n' + name + "\n\n";
  TEST(stale.write(contents) == contents.size(), ());
  stale.close();
  MapFileOpen owner;
  TEST(owner.Start({}, dir.path()) == Startup::Primary, ());
}

#ifdef Q_OS_MACOS
UNIT_TEST(MapFileOpen_ProfileWithoutAdvisoryLocks)
{
  QTemporaryDir dir;
  TEST(dir.isValid(), ());
  // macOS rejects flock on a FIFO with EOPNOTSUPP, as some network volumes do.
  auto const lock = QFile::encodeName(dir.filePath(".organicmaps.lock"));
  TEST_EQUAL(mkfifo(lock.constData(), 0600), 0, ());
  MapFileOpen owner;
  TEST(owner.Start({}, dir.path(), 50) == Startup::Primary, ());
  MapFileOpen second;
  TEST(second.Start({dir.filePath("region.mwm")}, dir.path(), 50) == Startup::Failed, ());
}
#endif

UNIT_TEST(MapFileOpen_ForwardToOwningProfile)
{
  QTemporaryDir dir;
  QTemporaryDir other;
  TEST(dir.isValid() && other.isValid(), ());
  MapFileOpen primary;
  MapFileOpen independent;
  TEST(primary.Start({}, dir.path()) == Startup::Primary, ());
  TEST(independent.Start({}, other.path()) == Startup::Primary, ());

  // The primary GUI is busy starting up. The sender times out before it can confirm delivery.
  auto delayed = std::async(std::launch::async, [&]
  { return MapFileOpen().Start({dir.filePath("late.mwm")}, dir.path(), 100 /* timeoutMs */); });
  TEST(delayed.get() == Startup::Failed, ());

  QStringList const paths{dir.filePath(QString::fromUtf8("日本.mwm")), dir.filePath("a copy.twm")};
  QList<QStringList> batches;
  QEventLoop loop;
  primary.SetHandler([&](QStringList const & files)
  {
    batches.append(files);
    if (files == paths)
      loop.quit();
  });

  // The second launch waits for the original GUI's acknowledgement.
  auto delivery = std::async(std::launch::async, [&] { return MapFileOpen().Start(paths, dir.path()); });
  // The sender can finish before the GUI receives its confirmation.
  QTimer::singleShot(std::chrono::seconds(5), &loop, &QEventLoop::quit);
  loop.exec();
  TEST(delivery.get() == Startup::Forwarded, ());
  TEST(!independent.HasPendingFiles(), ());
  TEST((batches == QList<QStringList>{paths}), ());
}
}  // namespace map_file_open_tests

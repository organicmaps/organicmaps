#include "qt/build_style/build_common.h"

#include "platform/platform.hpp"

#include "base/logging.hpp"

#include "std/target_os.hpp"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QProcess>
#include <QtCore/QStandardPaths>
#include <QtCore/QThread>
#include <QtWidgets/QProgressDialog>

#include <future>
#include <memory>
#include <stdexcept>

namespace build_style
{
namespace
{
QString RunProcess(QString const & program, QStringList const & args, bool python)
{
  QProcess process;
  if (python)
  {
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    process.setProcessEnvironment(env);
  }
  else
  {
    // The test runner writes its report to stderr even on success.
    process.setProcessChannelMode(QProcess::MergedChannels);
  }

  process.start(program, args, QIODevice::ReadOnly);
  if (!process.waitForStarted() || !process.waitForFinished(-1))
    throw std::runtime_error((program + ": " + process.errorString()).toStdString());

  auto const output = QString::fromUtf8(process.readAllStandardOutput());
  auto const error = python ? QString::fromUtf8(process.readAllStandardError()) : QString();
  if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
  {
    auto const status = process.exitStatus() == QProcess::NormalExit ? "Returned " + QString::number(process.exitCode())
                                                                     : process.errorString();
    throw std::runtime_error((program + " " + args.join(' ') + "\n" + status + "\n" + output + error).toStdString());
  }
  if (!error.isEmpty())
    LOG(LWARNING, (error.toStdString()));
  return output;
}
}  // namespace

void RunWithProgress(QWidget * parent, QString const & title, std::function<void()> work)
{
  // Escape must not expose the editor while a worker still owns the build.
  class Progress : public QProgressDialog
  {
  public:
    using QProgressDialog::QProgressDialog;
    void reject() override {}
  };
  Progress progress(title, QString(), 0, 0, parent);
  progress.setWindowFlag(Qt::WindowCloseButtonHint, false);
  progress.setWindowModality(Qt::ApplicationModal);
  progress.setMinimumDuration(0);
  progress.show();

  std::packaged_task<void()> task(std::move(work));
  auto result = task.get_future();
  QEventLoop loop;
  std::unique_ptr<QThread> thread(QThread::create(std::move(task)));
  QObject::connect(thread.get(), &QThread::finished, &loop, &QEventLoop::quit);
  thread->start();
  loop.exec();
  thread->wait();
  result.get();
}

QString RunPython(QStringList const & args)
{
#ifdef OMIM_OS_WINDOWS
  return RunProcess("python", args, true);
#else
  return RunProcess("python3", args, true);
#endif
}

QString RunHelper(QString const & program, QStringList const & args)
{
  return RunProcess(GetHelperPath(program), args, false);
}

void CopyFromDataDir(QString const & name, QString const & destDir)
{
  auto const source = GetPlatform().ReadPathForFile(name.toStdString(), "wr");
  if (!QFile::copy(QString::fromStdString(source), destDir + "/" + name))
    throw std::runtime_error("Cannot copy " + source + " to " + destDir.toStdString());
}

QString GetScriptPath(QString const & name, QString const & relativeDir)
{
  auto const & platform = GetPlatform();
  for (auto const & dir : {platform.ResourcesDir(), platform.WritableDir()})
  {
    // Resolve data/ symlinks before walking up to ../tools in a checkout or package.
    auto const dataDir = QDir(QString::fromStdString(dir)).canonicalPath();
    if (dataDir.isEmpty())
      continue;
    auto const path = QDir::cleanPath(dataDir + "/" + relativeDir + "/" + name);
    if (QFileInfo(path).isFile())
      return path;
  }

  throw std::runtime_error("Cannot find " + name.toStdString() +
                           "; run the app from the repository root or use a Designer package");
}

QString GetHelperPath(QString const & name)
{
  // Packaged macOS helpers share Contents/MacOS with the app, so their Qt dependencies resolve
  // against the same bundled Frameworks directory. Development helpers live outside the bundle.
  QDir appDir(QCoreApplication::applicationDirPath());
  QStringList binaryDirs{appDir.absolutePath()};
  for (auto const & dirName : {QStringLiteral("MacOS"), QStringLiteral("Contents")})
    if (appDir.dirName() == dirName)
      appDir.cdUp();
  if (appDir.dirName().endsWith(QStringLiteral(".app")))
    appDir.cdUp();
  if (appDir.absolutePath() != binaryDirs.front())
    binaryDirs.push_back(appDir.absolutePath());

  // Qt adds the platform's executable suffix and checks executability.
  if (auto const path = QStandardPaths::findExecutable(name, binaryDirs); !path.isEmpty())
    return path;

  throw std::runtime_error("Cannot find " + name.toStdString() +
                           "; build all desktop targets and run the app from the repository root");
}
}  // namespace build_style

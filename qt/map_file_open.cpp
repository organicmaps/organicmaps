#include "qt/map_file_open.hpp"

#include "base/logging.hpp"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QStandardPaths>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtGui/QFileOpenEvent>
#include <QtNetwork/QLocalSocket>

#include <algorithm>
#include <cerrno>
#include <utility>

#ifdef Q_OS_WIN
#include <io.h>
#include "std/windows.hpp"
#else
#include <sys/file.h>
#endif

namespace qt
{
namespace
{
constexpr int kMaxMessageSize = 1024 * 1024;

bool IsMap(QString const & path)
{
  return path.endsWith(".mwm", Qt::CaseInsensitive) || path.endsWith(".twm", Qt::CaseInsensitive);
}

QString ServerName(QString const & profile)
{
  auto const id = QCryptographicHash::hash(profile.toUtf8(), QCryptographicHash::Sha256).toHex().left(32);
  QString const name = "OrganicMaps-" + QString::fromLatin1(id);
#ifdef Q_OS_LINUX
  // Flatpak instances have separate temporary directories but share the app runtime directory.
  QDir runtime(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation));
  auto const appId = qEnvironmentVariable("FLATPAK_ID");
  if (!appId.isEmpty())
    runtime.setPath(runtime.filePath("app/" + appId));
  return runtime.filePath(name);
#else
  return name;
#endif
}

// Keep the file in place. The OS releases its lock at process exit, even if the next
// Flatpak launch gets the same PID in a fresh PID namespace.
enum class LockResult
{
  Acquired,
  Busy,
  Unsupported
};

LockResult LockProfile(QFile & lock)
{
#ifdef Q_OS_WIN
  OVERLAPPED offset{};
  auto const handle = reinterpret_cast<HANDLE>(_get_osfhandle(lock.handle()));
  if (LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &offset))
    return LockResult::Acquired;
  auto const error = GetLastError();
  if (error == ERROR_LOCK_VIOLATION || error == ERROR_IO_PENDING)
    return LockResult::Busy;
#else
  if (flock(lock.handle(), LOCK_EX | LOCK_NB) == 0)
    return LockResult::Acquired;
  auto const error = errno;
  if (error == EWOULDBLOCK)
    return LockResult::Busy;
#endif
  LOG(LWARNING, ("Cannot lock profile, trying exclusive file creation:", error));
  return LockResult::Unsupported;
}

bool Forward(QString const & name, QStringList const & paths, int timeoutMs)
{
  auto const message = QJsonDocument(QJsonArray::fromStringList(paths)).toJson(QJsonDocument::Compact) + '\n';
  if (message.size() > kMaxMessageSize)
    return false;

  // A concurrent startup may already hold the lock but still be opening the socket.
  QDeadlineTimer timeout(timeoutMs);
  QLocalSocket socket;
  while (!timeout.hasExpired())
  {
    socket.connectToServer(name);
    if (socket.waitForConnected(timeout.remainingTime()))
    {
      // A queued request can outlive this process if the primary GUI is still starting.
      // Confirm only once the receiver has parsed the request and acknowledged it.
      if (socket.write(message) != message.size() || !socket.waitForReadyRead(timeout.remainingTime()) ||
          socket.read(1) != "1" || socket.write("1", 1) != 1)
        return false;
      return socket.bytesToWrite() == 0 || socket.waitForBytesWritten(timeout.remainingTime());
    }
    QThread::msleep(20);
  }
  return false;
}
}  // namespace

MapFileOpen::Startup MapFileOpen::Start(QStringList const & paths, QString const & profile, int timeoutMs)
{
  QStringList files;
  for (auto const & path : paths)
    if (IsMap(path))
      files.append(QFileInfo(path).absoluteFilePath());

  QDir const dir(profile);
  QString const name = ServerName(dir.canonicalPath());
  m_lock.setFileName(dir.filePath(".organicmaps.lock"));
  if (!m_lock.open(QIODevice::ReadWrite))
    return Startup::StorageError;
  auto const lock = LockProfile(m_lock);
  if (lock == LockResult::Unsupported)
  {
    // A volume without advisory locks can still support exclusive creation.
    m_fallbackLock = std::make_unique<QLockFile>(dir.filePath(".organicmaps.fallback.lock"));
    m_fallbackLock->setStaleLockTime(0);
    if (!m_fallbackLock->tryLock() && m_fallbackLock->error() != QLockFile::LockFailedError)
      return Startup::StorageError;
  }
  if (lock == LockResult::Busy || (m_fallbackLock && !m_fallbackLock->isLocked()))
    return Forward(name, files, timeoutMs) ? Startup::Forwarded : Startup::Failed;

  // Only the lock owner can remove an endpoint left by an unclean exit.
  QLocalServer::removeServer(name);
  m_server.setSocketOptions(QLocalServer::UserAccessOption);
  connect(&m_server, &QLocalServer::newConnection, this, &MapFileOpen::AcceptConnection);
  // We still own the directory and can import this launch's files without IPC.
  if (!m_server.listen(name))
    LOG(LWARNING, ("Cannot receive file opens from other processes:", m_server.errorString().toStdString()));

  QCoreApplication::instance()->installEventFilter(this);
  if (!files.isEmpty())
    Dispatch(files);
  return Startup::Primary;
}

void MapFileOpen::AcceptConnection()
{
  auto * socket = m_server.nextPendingConnection();
  socket->setReadBufferSize(kMaxMessageSize);
  connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
  QTimer::singleShot(kTimeoutMs, socket, &QLocalSocket::abort);
  auto const receive = [this, socket]
  {
    if (!socket->canReadLine())
      return;
    auto const request = QJsonDocument::fromJson(socket->readLine());
    if (!request.isArray())
      return socket->abort();
    QStringList paths;
    for (auto const & value : request.array())
    {
      auto const path = value.toString();
      if (!QDir::isAbsolutePath(path) || !IsMap(path) || path.contains(QChar::Null))
        return socket->abort();
      paths.append(path);
    }
    socket->disconnect(this);
    connect(socket, &QLocalSocket::readyRead, this, [this, socket, paths = std::move(paths)]
    {
      if (socket->read(1) == "1")
        Dispatch(paths);
      socket->disconnectFromServer();
    }, Qt::SingleShotConnection);
    socket->write("1");
  };
  connect(socket, &QLocalSocket::readyRead, this, receive);
  receive();
}

bool MapFileOpen::eventFilter(QObject * receiver, QEvent * event)
{
  if (event->type() != QEvent::FileOpen)
    return false;
  auto const path = static_cast<QFileOpenEvent *>(event)->url().toLocalFile();
  if (!IsMap(path))
    return false;
  // Finder sends one file event per item in a single selection.
  if (m_nativeFiles.isEmpty())
    QTimer::singleShot(0, this, [this] { Dispatch(std::exchange(m_nativeFiles, {})); });
  m_nativeFiles.append(QFileInfo(path).absoluteFilePath());
  return true;
}

bool MapFileOpen::HasPendingFiles() const
{
  return !m_nativeFiles.isEmpty() ||
         std::ranges::any_of(m_pending, [](auto const & paths) { return !paths.isEmpty(); });
}

void MapFileOpen::SetHandler(Handler handler)
{
  m_handler = std::move(handler);
  for (auto const & paths : std::exchange(m_pending, {}))
    m_handler(paths);
}

void MapFileOpen::Dispatch(QStringList const & paths)
{
  if (m_handler)
    m_handler(paths);
  else
    m_pending.append(paths);
}
}  // namespace qt

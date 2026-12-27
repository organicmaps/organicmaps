#pragma once

#include <QtCore/QFile>
#include <QtCore/QLockFile>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtNetwork/QLocalServer>

#include <functional>
#include <memory>

namespace qt
{
// File opens can arrive before the user accepts the license or while the map is loading.
class MapFileOpen final : public QObject
{
public:
  enum class Startup
  {
    Primary,
    Forwarded,
    StorageError,
    Failed
  };

  // Only the process owning the writable profile may handle files or sweep staging.
  Startup Start(QStringList const & paths, QString const & profile, int timeoutMs = kTimeoutMs);
  bool HasPendingFiles() const;
  using Handler = std::function<void(QStringList const &)>;
  void SetHandler(Handler handler);

private:
  bool eventFilter(QObject * receiver, QEvent * event) override;
  void Dispatch(QStringList const & paths);
  void AcceptConnection();

  static int constexpr kTimeoutMs = 10000;
  QFile m_lock;
  std::unique_ptr<QLockFile> m_fallbackLock;
  QLocalServer m_server;
  Handler m_handler;
  QList<QStringList> m_pending;
  QStringList m_nativeFiles;
};
}  // namespace qt

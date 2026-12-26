#include "map/sftp_external_storage.hpp"

#include "kml/type_utils.hpp"

#include "base/logging.hpp"

#include <libssh2.h>
#include <libssh2_sftp.h>

#include <cstring>
#include <mutex>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <cerrno>
#include <csignal>
#endif

namespace storage_sync
{
namespace
{
constexpr int kConnectTimeoutMs = 10000;
constexpr int kSessionTimeoutMs = 15000;
constexpr size_t kIoChunkSize = 32 * 1024;

#if defined(_WIN32)
using SocketHandle = SOCKET;
constexpr SocketHandle kInvalidNativeSocket = INVALID_SOCKET;

void CloseSocket(SocketHandle sock)
{
  if (sock != kInvalidNativeSocket)
    ::closesocket(sock);
}

bool SetSocketBlocking(SocketHandle sock, bool blocking)
{
  u_long mode = blocking ? 0 : 1;
  return ::ioctlsocket(sock, FIONBIO, &mode) == 0;
}

int GetLastSocketErrorCode()
{
  return ::WSAGetLastError();
}

bool IsConnectInProgress(int errCode)
{
  return errCode == WSAEWOULDBLOCK || errCode == WSAEINPROGRESS;
}

std::string FormatSocketError(int errCode)
{
  char * msgBuf = nullptr;
  DWORD const len =
      ::FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, static_cast<DWORD>(errCode), MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US),
                       reinterpret_cast<LPSTR>(&msgBuf), 0, nullptr);
  if (len > 0 && msgBuf != nullptr)
  {
    std::string result(msgBuf, len);
    ::LocalFree(msgBuf);
    while (!result.empty() && (result.back() == '\r' || result.back() == '\n'))
      result.pop_back();
    return result;
  }
  return "WSA error " + std::to_string(errCode);
}

int PollWriteReady(SocketHandle sock, int timeoutMs)
{
  WSAPOLLFD pfd{};
  pfd.fd = sock;
  pfd.events = POLLWRNORM;
  return ::WSAPoll(&pfd, 1, timeoutMs);
}

void ConfigurePlatformSocketOptions(SocketHandle) {}
#else
using SocketHandle = int;
constexpr SocketHandle kInvalidNativeSocket = -1;

void CloseSocket(SocketHandle sock)
{
  if (sock >= 0)
    ::close(sock);
}

bool SetSocketBlocking(SocketHandle sock, bool blocking)
{
  int const flags = ::fcntl(sock, F_GETFL, 0);
  if (flags < 0)
    return false;
  int const newFlags = blocking ? (flags & ~O_NONBLOCK) : (flags | O_NONBLOCK);
  return ::fcntl(sock, F_SETFL, newFlags) == 0;
}

int GetLastSocketErrorCode()
{
  return errno;
}

bool IsConnectInProgress(int errCode)
{
  return errCode == EINPROGRESS;
}

std::string FormatSocketError(int errCode)
{
  return std::strerror(errCode);
}

int PollWriteReady(SocketHandle sock, int timeoutMs)
{
  pollfd pfd{};
  pfd.fd = sock;
  pfd.events = POLLOUT;
  return ::poll(&pfd, 1, timeoutMs);
}

void ConfigurePlatformSocketOptions(SocketHandle sock)
{
#if defined(SO_NOSIGPIPE)
  int set = 1;
  ::setsockopt(sock, SOL_SOCKET, SO_NOSIGPIPE, &set, sizeof(set));
#else
  static_cast<void>(sock);
#endif
}
#endif

void EnsureNetworkAndLibSsh2Initialized()
{
  static std::once_flag flag;
  std::call_once(flag, []()
  {
#if defined(_WIN32)
    WSADATA wsaData{};
    int const wsaErr = ::WSAStartup(MAKEWORD(2, 2), &wsaData);
    if (wsaErr != 0)
      LOG(LERROR, ("WSAStartup failed with code:", wsaErr));
#elif !defined(SO_NOSIGPIPE)
    ::signal(SIGPIPE, SIG_IGN);
#endif
    int const rc = libssh2_init(0);
    if (rc != 0)
      LOG(LERROR, ("libssh2_init failed with code:", rc));
  });
}

SocketHandle ConnectWithTimeout(std::string const & host, uint16_t port, std::string & outError)
{
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_TCP;

  addrinfo * res = nullptr;
  std::string const portStr = std::to_string(port);
  int const gaiErr = ::getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res);
  if (gaiErr != 0 || res == nullptr)
  {
#if defined(_WIN32)
    outError = "Failed to resolve host '" + host + "': " + FormatSocketError(gaiErr);
#else
    outError = "Failed to resolve host '" + host + "': " + ::gai_strerror(gaiErr);
#endif
    return kInvalidNativeSocket;
  }

  SocketHandle connectedSock = kInvalidNativeSocket;
  std::string lastErr = "Connection failed";

  for (addrinfo * rp = res; rp != nullptr; rp = rp->ai_next)
  {
    SocketHandle sock = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
    if (sock == kInvalidNativeSocket)
    {
      lastErr = "Socket creation failed: " + FormatSocketError(GetLastSocketErrorCode());
      continue;
    }

    ConfigurePlatformSocketOptions(sock);
    SetSocketBlocking(sock, false);

    int const rc = ::connect(sock, rp->ai_addr, static_cast<int>(rp->ai_addrlen));
    if (rc == 0)
    {
      SetSocketBlocking(sock, true);
      connectedSock = sock;
      break;
    }

    int const errCode = GetLastSocketErrorCode();
    if (IsConnectInProgress(errCode))
    {
      int const pollRc = PollWriteReady(sock, kConnectTimeoutMs);
      if (pollRc > 0)
      {
        int soError = 0;
        socklen_t len = sizeof(soError);
        if (::getsockopt(sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&soError), &len) == 0 && soError == 0)
        {
          SetSocketBlocking(sock, true);
          connectedSock = sock;
          break;
        }
        lastErr = "Connect error: " + FormatSocketError(soError);
      }
      else if (pollRc == 0)
      {
        lastErr = "Connection timed out";
      }
      else
      {
        lastErr = "Poll error: " + FormatSocketError(GetLastSocketErrorCode());
      }
    }
    else
    {
      lastErr = "Connect error: " + FormatSocketError(errCode);
    }

    CloseSocket(sock);
  }

  ::freeaddrinfo(res);

  if (connectedSock == kInvalidNativeSocket)
    outError = std::move(lastErr);

  return connectedSock;
}

std::string NormalizeBasePath(std::string path)
{
  if (path.empty())
    return "/";
  while (path.size() > 1 && path.back() == '/')
    path.pop_back();
  return path;
}

std::string FormatSftpStatus(unsigned long sftpErr)
{
  switch (sftpErr)
  {
  case LIBSSH2_FX_OK: return "OK";
  case LIBSSH2_FX_EOF: return "End of file";
  case LIBSSH2_FX_NO_SUCH_FILE: return "No such file or directory";
  case LIBSSH2_FX_PERMISSION_DENIED: return "Permission denied";
  case LIBSSH2_FX_FAILURE: return "Operation failed";
  case LIBSSH2_FX_BAD_MESSAGE: return "Bad SFTP message";
  case LIBSSH2_FX_NO_CONNECTION: return "No connection";
  case LIBSSH2_FX_CONNECTION_LOST: return "Connection lost";
  case LIBSSH2_FX_OP_UNSUPPORTED: return "Operation unsupported";
  case LIBSSH2_FX_INVALID_HANDLE: return "Invalid handle";
  case LIBSSH2_FX_NO_SUCH_PATH: return "No such path";
  case LIBSSH2_FX_FILE_ALREADY_EXISTS: return "File already exists";
  case LIBSSH2_FX_WRITE_PROTECT: return "Write protected";
  case LIBSSH2_FX_NO_MEDIA: return "No media";
  case LIBSSH2_FX_NO_SPACE_ON_FILESYSTEM: return "No space left on server";
  case LIBSSH2_FX_QUOTA_EXCEEDED: return "Quota exceeded";
  default: return "SFTP error code " + std::to_string(sftpErr);
  }
}
}  // namespace

SftpExternalStorage::SftpExternalStorage(StorageProfile profile) : m_profile(std::move(profile))
{
  m_profile.remotePath = NormalizeBasePath(m_profile.remotePath);
}

SftpExternalStorage::~SftpExternalStorage()
{
  Disconnect();
}

bool SftpExternalStorage::IsConnected() const
{
  return m_socket != kInvalidSocket && m_session != nullptr && m_sftpSession != nullptr;
}

StorageResult SftpExternalStorage::Connect()
{
  if (IsConnected())
    return StorageResult::Success();

  if (m_profile.host.empty())
    return StorageResult::Error("Host is empty");

  EnsureNetworkAndLibSsh2Initialized();

  std::string netError;
  SocketHandle const sock = ConnectWithTimeout(m_profile.host, m_profile.port, netError);
  if (sock == kInvalidNativeSocket)
    return StorageResult::Error(std::move(netError));

  m_socket = static_cast<NativeSocket>(sock);

  m_session = libssh2_session_init();
  if (!m_session)
  {
    Disconnect();
    return StorageResult::Error("Failed to initialize SSH session");
  }

  libssh2_session_set_blocking(m_session, 1);
  libssh2_session_set_timeout(m_session, kSessionTimeoutMs);

  if (libssh2_session_handshake(m_session, static_cast<libssh2_socket_t>(m_socket)) != 0)
  {
    std::string err = GetLastSshError("SSH handshake failed");
    Disconnect();
    return StorageResult::Error(std::move(err));
  }

  if (libssh2_userauth_password(m_session, m_profile.username.c_str(), m_profile.password.c_str()) != 0)
  {
    std::string err = GetLastSshError("Authentication failed");
    Disconnect();
    return StorageResult::Error(std::move(err));
  }

  m_sftpSession = libssh2_sftp_init(m_session);
  if (!m_sftpSession)
  {
    std::string err = GetLastSshError("Failed to initialize SFTP subsystem");
    Disconnect();
    return StorageResult::Error(std::move(err));
  }

  char realPath[2048];
  if (libssh2_sftp_realpath(m_sftpSession, ".", realPath, sizeof(realPath)) > 0 &&
      strncmp(realPath, "/", sizeof(realPath)) != 0)
  {
    m_realRemotePath = realPath;
    if (m_profile.remotePath != "/")
      m_realRemotePath += (m_profile.remotePath.starts_with("/") ? m_profile.remotePath : ("/" + m_profile.remotePath));
  }
  else
    m_realRemotePath = m_profile.remotePath;

  return StorageResult::Success();
}

void SftpExternalStorage::Disconnect()
{
  if (m_sftpSession)
  {
    libssh2_sftp_shutdown(m_sftpSession);
    m_sftpSession = nullptr;
  }

  if (m_session)
  {
    libssh2_session_disconnect(m_session, "Normal Shutdown");
    libssh2_session_free(m_session);
    m_session = nullptr;
  }

  if (m_socket != kInvalidSocket)
  {
    CloseSocket(static_cast<SocketHandle>(m_socket));
    m_socket = kInvalidSocket;
  }
}

StorageResult SftpExternalStorage::IsStorageReadOnly(bool & outIsReadOnly)
{
  if (!IsConnected())
    return StorageResult::Error("Not connected");

  LIBSSH2_SFTP_ATTRIBUTES attrs{};
  if (libssh2_sftp_stat(m_sftpSession, m_realRemotePath.c_str(), &attrs) != 0)
    return StorageResult::Error(GetLastSftpError("Remote directory '" + m_profile.remotePath + "' error"));

  if (!LIBSSH2_SFTP_S_ISDIR(attrs.permissions))
    return StorageResult::Error("Remote path '" + m_profile.remotePath + "' is not a directory");

  std::string const probePath = BuildRemoteFilePath(".om_probe_" + kml::GenerateGuid());
  LIBSSH2_SFTP_HANDLE * handle =
      libssh2_sftp_open(m_sftpSession, probePath.c_str(), LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC,
                        LIBSSH2_SFTP_S_IRUSR | LIBSSH2_SFTP_S_IWUSR);

  if (!handle)
  {
    unsigned long const sftpErr = libssh2_sftp_last_error(m_sftpSession);
    if (sftpErr == LIBSSH2_FX_PERMISSION_DENIED || sftpErr == LIBSSH2_FX_WRITE_PROTECT)
    {
      outIsReadOnly = true;
      return StorageResult::Success();
    }
    return StorageResult::Error(GetLastSftpError("Failed to check directory write permissions"));
  }

  libssh2_sftp_close(handle);
  libssh2_sftp_unlink(m_sftpSession, probePath.c_str());

  outIsReadOnly = false;
  return StorageResult::Success();
}

StorageResult SftpExternalStorage::IsFileReadOnly(std::string const & fileName, bool & outIsReadOnly)
{
  if (!IsConnected())
    return StorageResult::Error("Not connected");

  std::string const remoteFile = BuildRemoteFilePath(fileName);
  LIBSSH2_SFTP_HANDLE * handle = libssh2_sftp_open(m_sftpSession, remoteFile.c_str(), LIBSSH2_FXF_WRITE, 0);
  if (!handle)
  {
    unsigned long const sftpErr = libssh2_sftp_last_error(m_sftpSession);
    if (sftpErr == LIBSSH2_FX_PERMISSION_DENIED || sftpErr == LIBSSH2_FX_WRITE_PROTECT)
    {
      outIsReadOnly = true;
      return StorageResult::Success();
    }
    return StorageResult::Error(GetLastSftpError("Failed to check file permissions for '" + fileName + "'"));
  }

  libssh2_sftp_close(handle);
  outIsReadOnly = false;
  return StorageResult::Success();
}

StorageResult SftpExternalStorage::TestConnection()
{
  auto res = Connect();
  if (!res)
    return res;

  bool isReadOnly = false;
  res = IsStorageReadOnly(isReadOnly);
  Disconnect();
  return res;
}

StorageResult SftpExternalStorage::FileExists(std::string const & fileName, bool & outExists)
{
  if (!IsConnected())
    return StorageResult::Error("Not connected");

  std::string const remoteFile = BuildRemoteFilePath(fileName);
  LIBSSH2_SFTP_ATTRIBUTES attrs{};
  if (libssh2_sftp_stat(m_sftpSession, remoteFile.c_str(), &attrs) == 0)
  {
    outExists = !LIBSSH2_SFTP_S_ISDIR(attrs.permissions);
    return StorageResult::Success();
  }

  unsigned long const sftpErr = libssh2_sftp_last_error(m_sftpSession);
  if (sftpErr == LIBSSH2_FX_NO_SUCH_FILE || sftpErr == LIBSSH2_FX_NO_SUCH_PATH)
  {
    outExists = false;
    return StorageResult::Success();
  }

  return StorageResult::Error(GetLastSftpError("Failed to stat '" + fileName + "'"));
}

StorageResult SftpExternalStorage::ListFiles(std::vector<std::string> & outFileNames)
{
  outFileNames.clear();
  if (!IsConnected())
    return StorageResult::Error("Not connected");

  LIBSSH2_SFTP_HANDLE * dirHandle = libssh2_sftp_opendir(m_sftpSession, m_realRemotePath.c_str());
  if (!dirHandle)
    return StorageResult::Error(GetLastSftpError("Failed to open remote directory '" + m_profile.remotePath + "'"));

  char nameBuf[512];
  LIBSSH2_SFTP_ATTRIBUTES attrs{};

  while (true)
  {
    int const rc = libssh2_sftp_readdir(dirHandle, nameBuf, sizeof(nameBuf), &attrs);
    if (rc == 0)
      break;

    if (rc < 0)
    {
      std::string err = GetLastSftpError("Failed while reading directory");
      libssh2_sftp_closedir(dirHandle);
      return StorageResult::Error(std::move(err));
    }

    std::string entryName(nameBuf, static_cast<size_t>(rc));
    if (entryName == "." || entryName == "..")
      continue;

    if (!LIBSSH2_SFTP_S_ISDIR(attrs.permissions))
      outFileNames.push_back(std::move(entryName));
  }

  libssh2_sftp_closedir(dirHandle);
  return StorageResult::Success();
}

StorageResult SftpExternalStorage::ReadFile(std::string const & fileName, std::string & outContent)
{
  outContent.clear();
  if (!IsConnected())
    return StorageResult::Error("Not connected");

  std::string const remoteFile = BuildRemoteFilePath(fileName);
  LIBSSH2_SFTP_HANDLE * handle = libssh2_sftp_open(m_sftpSession, remoteFile.c_str(), LIBSSH2_FXF_READ, 0);
  if (!handle)
    return StorageResult::Error(GetLastSftpError("Failed to open remote file '" + fileName + "' for reading"));

  std::vector<char> buffer(kIoChunkSize);
  while (true)
  {
    ssize_t const bytesRead = libssh2_sftp_read(handle, buffer.data(), buffer.size());
    if (bytesRead == 0)
      break;

    if (bytesRead < 0)
    {
      std::string err = GetLastSftpError("Failed while reading '" + fileName + "'");
      libssh2_sftp_close(handle);
      return StorageResult::Error(std::move(err));
    }

    outContent.append(buffer.data(), static_cast<size_t>(bytesRead));
  }

  libssh2_sftp_close(handle);
  return StorageResult::Success();
}

StorageResult SftpExternalStorage::WriteFile(std::string const & fileName, std::string const & content)
{
  if (!IsConnected())
    return StorageResult::Error("Not connected");

  std::string const targetPath = BuildRemoteFilePath(fileName);
  std::string const tempPath = targetPath + ".tmp";

  auto writeAllToHandle = [&](LIBSSH2_SFTP_HANDLE * handle) -> StorageResult
  {
    size_t totalWritten = 0;
    while (totalWritten < content.size())
    {
      ssize_t const written = libssh2_sftp_write(handle, content.data() + totalWritten, content.size() - totalWritten);
      if (written < 0)
        return StorageResult::Error(GetLastSftpError("Failed while writing '" + fileName + "'"));
      totalWritten += static_cast<size_t>(written);
    }
    return StorageResult::Success();
  };

  LIBSSH2_SFTP_HANDLE * tmpHandle =
      libssh2_sftp_open(m_sftpSession, tempPath.c_str(), LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC,
                        LIBSSH2_SFTP_S_IRUSR | LIBSSH2_SFTP_S_IWUSR | LIBSSH2_SFTP_S_IRGRP | LIBSSH2_SFTP_S_IROTH);

  if (tmpHandle)
  {
    auto writeRes = writeAllToHandle(tmpHandle);
    libssh2_sftp_close(tmpHandle);
    if (!writeRes)
    {
      libssh2_sftp_unlink(m_sftpSession, tempPath.c_str());
      return writeRes;
    }

    int const renameRc =
        libssh2_sftp_rename_ex(m_sftpSession, tempPath.c_str(), static_cast<unsigned int>(tempPath.size()),
                               targetPath.c_str(), static_cast<unsigned int>(targetPath.size()),
                               LIBSSH2_SFTP_RENAME_OVERWRITE | LIBSSH2_SFTP_RENAME_ATOMIC | LIBSSH2_SFTP_RENAME_NATIVE);

    if (renameRc == 0)
      return StorageResult::Success();

    libssh2_sftp_unlink(m_sftpSession, tempPath.c_str());
  }

  LIBSSH2_SFTP_HANDLE * directHandle =
      libssh2_sftp_open(m_sftpSession, targetPath.c_str(), LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC,
                        LIBSSH2_SFTP_S_IRUSR | LIBSSH2_SFTP_S_IWUSR | LIBSSH2_SFTP_S_IRGRP | LIBSSH2_SFTP_S_IROTH);

  if (!directHandle)
    return StorageResult::Error(GetLastSftpError("Failed to open remote file '" + fileName + "' for writing"));

  auto directRes = writeAllToHandle(directHandle);
  libssh2_sftp_close(directHandle);
  return directRes;
}

StorageResult SftpExternalStorage::DeleteFile(std::string const & fileName)
{
  if (!IsConnected())
    return StorageResult::Error("Not connected");

  std::string const targetPath = BuildRemoteFilePath(fileName);
  if (libssh2_sftp_unlink(m_sftpSession, targetPath.c_str()) != 0)
    return StorageResult::Error(GetLastSftpError("Failed to delete '" + fileName + "'"));

  return StorageResult::Success();
}

std::string SftpExternalStorage::BuildRemoteFilePath(std::string const & fileName) const
{
  if (m_realRemotePath == "/")
    return "/" + fileName;
  return m_realRemotePath + "/" + fileName;
}

std::string SftpExternalStorage::GetLastSshError(std::string const & prefix) const
{
  if (!m_session)
    return prefix;

  char * errMsg = nullptr;
  int errLen = 0;
  libssh2_session_last_error(m_session, &errMsg, &errLen, 0);
  if (errMsg != nullptr && errLen > 0)
    return prefix + ": " + std::string(errMsg, static_cast<size_t>(errLen));
  return prefix;
}

std::string SftpExternalStorage::GetLastSftpError(std::string const & prefix) const
{
  if (!m_sftpSession)
    return GetLastSshError(prefix);

  unsigned long const sftpErr = libssh2_sftp_last_error(m_sftpSession);
  return prefix + ": " + FormatSftpStatus(sftpErr);
}
}  // namespace storage_sync

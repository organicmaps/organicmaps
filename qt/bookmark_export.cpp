#include "qt/bookmark_export.hpp"

#include "base/logging.hpp"

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>

#include <array>
#include <filesystem>
#include <system_error>

namespace qt
{
bool SaveExportedFile(QString const & sourcePath, QString const & destinationPath)
{
  auto const reportError = [](char const * operation, QFileDevice const & file)
  {
    LOG(LWARNING, ("List export failed to", operation, file.errorString().toStdString()));
    return false;
  };

  QFile source(sourcePath);
  if (!source.open(QIODevice::ReadOnly))
    return reportError("open source:", source);

  // The selected destination can be the temporary export itself, including a path alias.
  std::error_code error;
  if (std::filesystem::equivalent(QFileInfo(source).filesystemFilePath(),
                                  QFileInfo(destinationPath).filesystemFilePath(), error))
    return true;

  QSaveFile destination(destinationPath);
  if (!destination.open(QIODevice::WriteOnly))
    return reportError("open destination:", destination);

  std::array<char, 64 * 1024> buffer;
  qint64 bytesRead;
  while ((bytesRead = source.read(buffer.data(), buffer.size())) > 0)
    if (destination.write(buffer.data(), bytesRead) != bytesRead)
      return reportError("write destination:", destination);

  if (bytesRead < 0)
    return reportError("read source:", source);
  if (!destination.commit())
    return reportError("commit destination:", destination);
  source.close();
  QFile::remove(sourcePath);
  return true;
}
}  // namespace qt

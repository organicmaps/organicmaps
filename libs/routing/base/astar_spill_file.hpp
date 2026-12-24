#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace base
{
class FileData;
}

namespace routing::astar
{
/// Temporary file with the data which a search has finished with, but may read again.
/// Only long routes need it: 300 km by bicycle has hundreds of MiB of final labels, which are rarely read.
/// It is created with the first write and deleted with the object. If a write fails or the disk
/// has little free space, the rest of the data stays in memory.
class SpillFile
{
public:
  SpillFile();
  ~SpillFile();

  /// @return false if there is no place to write to, the caller keeps the data in memory.
  bool Append(void const * data, size_t size);
  /// Can be called from several threads.
  void Read(uint64_t pos, void * data, size_t size);
  void Clear();

private:
  std::unique_ptr<base::FileData> m_writer;
  std::unique_ptr<base::FileData> m_reader;
  std::mutex m_readMutex;
  std::string m_path;
  bool m_failed = false;
};
}  // namespace routing::astar

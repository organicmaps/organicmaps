#include "routing/base/astar_spill_file.hpp"

#include "platform/platform.hpp"

#include "coding/internal/file_data.hpp"
#include "coding/writer.hpp"

#include "base/exception.hpp"
#include "base/logging.hpp"

#include "std/target_os.hpp"

#include <filesystem>
#include <system_error>

namespace routing::astar
{
namespace
{
// The file leaves this space to the other writers: a save of bookmarks, a recorded track, a map download.
uint64_t constexpr kFreeSpaceReserve = 256 << 20;

bool HasFreeSpace(uint64_t size)
{
  std::error_code ec;
  auto const space = std::filesystem::space(GetPlatform().TmpDir(), ec);
  return !ec && space.available >= size + kFreeSpaceReserve;
}
}  // namespace

SpillFile::SpillFile() = default;

SpillFile::~SpillFile()
{
  Clear();
}

bool SpillFile::Append(void const * data, size_t size)
{
  if (m_failed)
    return false;

  try
  {
    // For each chunk: the file and the other writers take the space while the search goes on.
    if (!HasFreeSpace(size))
      MYTHROW(Writer::WriteException, ("Low free space in", GetPlatform().TmpDir()));

    if (!m_writer)
    {
      m_path = GetPlatform().TmpPathForFile("astar_", ".tmp");
      m_writer = std::make_unique<base::FileData>(m_path, base::FileData::Op::WRITE_TRUNCATE);
      m_reader = std::make_unique<base::FileData>(m_path, base::FileData::Op::READ);
#ifndef OMIM_OS_WINDOWS
      // An unlinked file goes away with the process, a killed one included.
      if (base::DeleteFileX(m_path))
        m_path.clear();
#endif
    }

    m_writer->Write(data, size);
    m_writer->Flush();
    return true;
  }
  catch (RootException const & e)
  {
    // The written part stays readable, a broken tail is never addressed.
    LOG(LWARNING, ("Keeping A* labels in memory:", e.Msg()));
    m_writer.reset();
    m_failed = true;
    return false;
  }
}

void SpillFile::Read(uint64_t pos, void * data, size_t size)
{
  // A read moves the position of the file. The reads are rare.
  std::lock_guard lock(m_readMutex);
  m_reader->Read(pos, data, size);
}

void SpillFile::Clear()
{
  m_writer.reset();
  m_reader.reset();
  if (!m_path.empty())
  {
    base::DeleteFileX(m_path);
    m_path.clear();
  }
  m_failed = false;
}
}  // namespace routing::astar

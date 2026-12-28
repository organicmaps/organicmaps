#include "tracking/archival_file.hpp"

#include "base/file_name_utils.hpp"
#include "base/logging.hpp"

#include <exception>

namespace
{
char constexpr kDelimiter = '_';
}  // namespace

namespace tracking
{
namespace archival_file
{
FileInfo ParseArchiveFilename(std::string const & fileName)
{
  std::string const metaData = base::GetNameFromFullPathWithoutExt(fileName);
  size_t const indexFirstDelim = metaData.find(kDelimiter);
  size_t const indexLastDelim = metaData.rfind(kDelimiter);
  if (indexFirstDelim != 1 || indexLastDelim != 12)
  {
    LOG(LWARNING, ("Could not find delimiters in filename", fileName));
    return {};
  }

  try
  {
    FileInfo res;
    res.m_protocolVersion = static_cast<uint32_t>(std::stoul(metaData.substr(0, indexFirstDelim)));
    res.m_timestamp = std::stoul(metaData.substr(indexFirstDelim + 1, indexLastDelim - indexFirstDelim - 1));
    res.m_trackType = static_cast<routing::RouterType>(std::stoul(metaData.substr(indexLastDelim + 1)));
    return res;
  }
  catch (std::exception const & e)
  {
    LOG(LWARNING, ("Error while parsing filename", e.what()));
  }
  return {};
}
}  // namespace archival_file
}  // namespace tracking

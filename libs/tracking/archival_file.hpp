#pragma once

#include "routing/router.hpp"

#include <cstdint>
#include <limits>
#include <string>

namespace tracking
{
namespace archival_file
{
struct FileInfo
{
  uint64_t m_timestamp = 0;
  routing::RouterType m_trackType = routing::RouterType::Vehicle;
  uint32_t m_protocolVersion = std::numeric_limits<uint8_t>::max();
};

/// A one-digit protocol version, ten-digit Unix timestamp and RouterType separated by underscores,
/// e.g. 1_1577826000_0.track for a vehicle track.
FileInfo ParseArchiveFilename(std::string const & fileName);
}  // namespace archival_file
}  // namespace tracking

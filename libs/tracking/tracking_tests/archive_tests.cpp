#include "testing/testing.hpp"

#include "tracking/archival_file.hpp"

namespace archive_tests
{
UNIT_TEST(ArchiveName_Extract)
{
  auto const meta = tracking::archival_file::ParseArchiveFilename("1_1573635326_2.track");
  TEST_EQUAL(meta.m_protocolVersion, 1, ());
  TEST_EQUAL(meta.m_timestamp, 1573635326, ());
  TEST_EQUAL(meta.m_trackType, routing::RouterType::Bicycle, ());
}
}  // namespace archive_tests

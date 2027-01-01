#include "testing/testing.hpp"

#include "editor/yes_no_unknown.hpp"

UNIT_TEST(YesNoUnknown_DebugPrint)
{
  TEST_EQUAL(base::Message(osm::Unknown, osm::Yes, osm::No), "Unknown Yes No", ());
}

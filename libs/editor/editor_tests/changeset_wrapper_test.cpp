#include "testing/testing.hpp"

#include "editor/changeset_wrapper.hpp"
#include "editor/xml_feature.hpp"

#include <string>

namespace changeset_wrapper_test
{
std::string TypeFor(std::string const & tags)
{
  editor::XMLFeature const node(R"(<node id="1" lat="55.79" lon="37.47" timestamp="2015-11-27T21:13:32Z">)" + tags +
                                "</node>");
  return osm::ChangesetWrapper::GetTypeForFeature(node);
}

UNIT_TEST(ChangesetWrapper_GetTypeForFeature)
{
  TEST_EQUAL(TypeFor(R"(<tag k="amenity" v="toilets"/>)"), "toilet", ());
  TEST_EQUAL(TypeFor(R"(<tag k="shop" v="bakery"/>)"), "bakery shop", ());
  TEST_EQUAL(TypeFor(R"(<tag k="tourism" v="yes"/>)"), "tourism", ());
  TEST_EQUAL(TypeFor(R"(<tag k="building" v="apartments"/>)"), "apartment building", ());
  TEST_EQUAL(TypeFor(R"(<tag k="name" v="Corner"/>)"), "unknown object", ());
  TEST_EQUAL(TypeFor(""), "empty object", ());
}

UNIT_TEST(ChangesetWrapper_GetTypeForFeature_EmptyAndShortValues)
{
  TEST_EQUAL(TypeFor(R"(<tag k="amenity" v=""/><tag k="name" v="Corner"/>)"), "unknown object", ());
  TEST_EQUAL(TypeFor(R"(<tag k="amenity" v=""/><tag k="shop" v="bakery"/>)"), "bakery shop", ());
  TEST_EQUAL(TypeFor(R"(<tag k="shop" v=""/>)"), "unknown object", ());
  TEST_EQUAL(TypeFor(R"(<tag k="amenity" v="s"/>)"), "s", ());
  TEST_EQUAL(TypeFor(R"(<tag k="amenity" v=" "/><tag k="shop" v="bakery"/>)"), "bakery shop", ());
  TEST_EQUAL(TypeFor(R"(<tag k="shop" v="no"/><tag k="building" v="yes"/>)"), "building", ());
  TEST_EQUAL(TypeFor(R"(<tag k="historic" v="wayside_cross"/>)"), "wayside_cross", ());
  TEST_EQUAL(TypeFor(R"(<tag k="shop" v="chemist"/><tag k="amenity" v="pharmacy"/>)"), "pharmacy", ());
}
}  // namespace changeset_wrapper_test

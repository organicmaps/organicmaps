#include "testing/testing.hpp"

#include "editor/server_api.hpp"

#include <string>

#include <pugixml.hpp>

namespace server_api_test
{
osm::ServerApi06::KeyValueTags ParseChangesetTags(std::string const & xml)
{
  pugi::xml_document doc;
  TEST(doc.load_string(xml.c_str()), (xml));

  auto const changesets = doc.select_nodes("/osm/changeset");
  TEST_EQUAL(changesets.size(), 1, (xml));

  osm::ServerApi06::KeyValueTags tags;
  for (auto const & tag : changesets.first().node().children())
  {
    TEST_EQUAL(std::string(tag.name()), "tag", (xml));
    TEST(tags.emplace(tag.attribute("k").value(), tag.attribute("v").value()).second, (xml));
  }
  return tags;
}

UNIT_TEST(ServerApi06_ChangesetTagsToXML_Plain)
{
  osm::ServerApi06::KeyValueTags const tags = {{"created_by", "Organic Maps 2026.11.29"},
                                               {"comment", "Updated a cafe"}};
  TEST_EQUAL(ParseChangesetTags(osm::ServerApi06::ChangesetTagsToXML(tags)), tags, ());
}

UNIT_TEST(ServerApi06_ChangesetTagsToXML_Escaping)
{
  osm::ServerApi06::KeyValueTags const tags = {
      {"comment", "Updated a x\"/><tag k=\"hashtags\" v=\"#injected shop"},
      {"source", "Bed & Breakfast <survey> 'quoted'"},
      {"k\"<&>", "multi\nline\ttext"},
  };
  TEST_EQUAL(ParseChangesetTags(osm::ServerApi06::ChangesetTagsToXML(tags)), tags, ());
}

UNIT_TEST(ServerApi06_ChangesetTagsToXML_Empty)
{
  TEST(ParseChangesetTags(osm::ServerApi06::ChangesetTagsToXML({})).empty(), ());
}
}  // namespace server_api_test

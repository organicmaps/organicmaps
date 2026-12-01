#include "testing/testing.hpp"

#include "editor/server_api.hpp"

#include <string_view>

#include <pugixml.hpp>

namespace server_api_test
{
UNIT_TEST(ServerApi06_ChangesetTagsToXML_Escaping)
{
  osm::ServerApi06::KeyValueTags const tags = {
      {"comment", "Updated a Coffee & Tea shop; server returned:\n<osm version=\"0.6\">\n\t<node />\n</osm>"},
      {"created_by", "Organic Maps"},
  };
  auto const xml = osm::ServerApi06::ChangesetTagsToXML(tags);
  pugi::xml_document doc;
  TEST(doc.load_string(xml.c_str()), (xml));

  auto const changeset = doc.child("osm").child("changeset");
  TEST(changeset && !changeset.next_sibling(), (xml));
  osm::ServerApi06::KeyValueTags parsed;
  for (auto const & tag : changeset.children())
  {
    TEST_EQUAL(std::string_view(tag.name()), "tag", (xml));
    TEST(parsed.emplace(tag.attribute("k").value(), tag.attribute("v").value()).second, (xml));
  }
  TEST_EQUAL(parsed, tags, (xml));
}
}  // namespace server_api_test

#include "testing/testing.hpp"

#include "search-v2/name_search_index.hpp"

#include <limits>
#include <string>
#include <vector>

namespace search_v2_tests
{
namespace
{
using Leaf = search::v2::index::NamesSearchLeaf;
using Id = search::v2::FeatureID;
}  // namespace

// The leaf of a name index is an ids packet or a reference, @see indexer_tests/ids_packet_tests.cpp for
// the layouts of a packet.
UNIT_TEST(SearchV2_PostingsAndReferences)
{
  std::vector<std::vector<Id>> inputs = {{0}, {1, 1000, 1001, 1000000, std::numeric_limits<Id>::max()}};
  inputs.emplace_back();
  for (Id i = 0; i < 1024; ++i)
    inputs.back().push_back(i);

  Leaf decoded;
  std::vector<uint8_t> bytes;
  for (auto const & ids : inputs)
  {
    Leaf original;
    for (auto const id : ids)
      original.Add(id);
    original.Finalize();
    original.Save(bytes);
    decoded.Load(bytes.data(), bytes.size());
    TEST(!decoded.IsRef(), ());
    TEST_EQUAL(decoded.GetData(), ids, ());

    original.SetRef(0);
    original.Save(bytes);
    decoded.Load(bytes.data(), bytes.size());
    TEST(decoded.IsRef(), ());
    TEST_EQUAL(decoded.GetRef(), 0, ());
    TEST(decoded.GetData().empty(), ());
  }
}

// The typos of a token in the name tries, as in v1: none for a number or a token of up to 3 letters, one up to 7
// letters, two for a longer one.
UNIT_TEST(SearchV2_NameErrorsCount)
{
  auto const errors = [](std::string const & token)
  { return search::v2::index::NamesSearchIndex::GetErrorsCount(strings::MakeUniString(token)); };
  TEST_EQUAL(errors("1"), 0, ());
  TEST_EQUAL(errors("127002"), 0, ());
  TEST_EQUAL(errors("1234567890123"), 0, ());
  TEST_EQUAL(errors("bar"), 0, ());
  TEST_EQUAL(errors("5th"), 0, ());
  TEST_EQUAL(errors("main"), 1, ());
  TEST_EQUAL(errors("12ab"), 1, ());
  TEST_EQUAL(errors("улица"), 1, ());
  TEST_EQUAL(errors("london"), 1, ());
  TEST_EQUAL(errors("bahnhof"), 1, ());
  TEST_EQUAL(errors("strassen"), 2, ());
  TEST_EQUAL(errors("bahnhofst"), 2, ());
  TEST_EQUAL(errors("bahnhofstrasse"), 2, ());
}
}  // namespace search_v2_tests

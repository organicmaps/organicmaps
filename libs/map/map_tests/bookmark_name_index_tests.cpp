#include "testing/testing.hpp"

#include "map/bookmark_name_index.hpp"

#include "search/common.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace bookmark_name_index_tests
{
using Ids = kml::MarkIdCollection;
using Index = BookmarkNameIndex;

Ids Search(Index const & index, std::string_view query)
{
  Ids ids;
  auto const matches = index.Search(query);
  for (auto const & match : matches.m_candidates)
    ids.push_back(match.m_id);
  return ids;
}

UNIT_TEST(BookmarkNameIndex_OrderedWords)
{
  auto const index = Index::Update(nullptr, {{1, "West Park"}, {2, "Parker"}, {3, "Park Avenue"}, {4, "Park"}});
  TEST(index, ());
  TEST_EQUAL(Search(*index, "park"), Ids({4, 3, 2, 1}), ());
  TEST_EQUAL(Search(*index, "park "), Ids({4, 3, 1}), ());
  TEST_EQUAL(Search(*index, "park AV"), Ids({3}), ());
  for (auto const query : {"", " / ", "ark", "par ave", "park av ", "park west", "park lane"})
    TEST(Search(*index, query).empty(), (query));
}

UNIT_TEST(BookmarkNameIndex_Normalization)
{
  std::string const title = "Café de São-Miguel";
  auto const index = Index::Update(nullptr, {{1, title}, {2, "Москва — Центр"}, {3, "東京 駅"}});
  TEST(index, ());
  TEST_EQUAL(Search(*index, "CAFE de sa"), Ids({1}), ());
  TEST(Search(*index, "cafe sao").empty(), ());
  TEST_EQUAL(Search(*index, "москва цен"), Ids({2}), ());
  TEST_EQUAL(Search(*index, "駅"), Ids({3}), ());
  auto const matches = index->Search("sao / mig").m_candidates;
  TEST_EQUAL(matches.size(), 1, ());
  TEST_EQUAL(matches.front().m_key, Index::Normalize(title), ());
}

UNIT_TEST(BookmarkNameIndex_IncrementalUpdates)
{
  TEST(!Index::Update(nullptr, {{1, ""}, {2, "!!"}}), ());
  auto const first = Index::Update(nullptr, {{1, "The Bay"}, {2, "Bay Hotel"}, {3, "Park"}});
  TEST(first, ());
  auto const second = Index::Update(first, {{1, ""}, {2, "Bay Hotel"}, {3, "Bay"}, {4, "West Bay"}});
  TEST(second, ());
  TEST_EQUAL(Search(*second, "bay"), Ids({3, 2, 4}), ());
  TEST(Search(*second, "park").empty(), ());
  TEST_EQUAL(Search(*first, "bay"), Ids({2, 1}), ());
  TEST_EQUAL(Search(*first, "park"), Ids({3}), ());
  TEST(!Index::Update(second, {{2, ""}, {3, ""}, {4, ""}}), ());
}

UNIT_TEST(BookmarkNameIndex_WordOffsetsAndDuplicates)
{
  auto const index = Index::Update(
      nullptr, {{9, std::string(70000, 'x') + " Mill"}, {6, "Mill Mill Mill"}, {3, "Mill Mill Mill"}, {8, "Sawmill"}});
  TEST(index, ());
  TEST_EQUAL(Search(*index, "mill"), Ids({3, 6, 9}), ());
  TEST_EQUAL(Search(*index, "mill mill"), Ids({3, 6}), ());
}

UNIT_TEST(BookmarkNameIndex_TokenLimit)
{
  std::string title;
  for (size_t i = 1; i < search::kMaxNumTokens; ++i)
    title += "a ";
  title += "Park";
  auto const index = Index::Update(nullptr, {{1, title + " East"}});
  TEST(index, ());
  TEST_EQUAL(Search(*index, "Park"), Ids({1}), ());
  TEST_EQUAL(Search(*index, title), Ids({1}), ());
  TEST(Search(*index, "East").empty(), ());
  // Truncating the query instead of rejecting it would incorrectly match the indexed prefix.
  TEST(Search(*index, title + " West").empty(), ());
}

UNIT_TEST(BookmarkNameIndex_CandidateLimitCountsDistinctBookmarks)
{
  std::string repeated;
  for (size_t i = 0; i < search::kMaxNumTokens; ++i)
    repeated += "a ";
  Index::Changes titles{{1, repeated}, {2, repeated}};
  for (size_t id = 3; id <= Index::kMaxCandidates + 1; ++id)
    titles.emplace(id, "West A Zone");
  auto const index = Index::Update(nullptr, std::move(titles));
  TEST(index, ());
  auto const ids = Search(*index, "a ");
  TEST_EQUAL(ids.size(), Index::kMaxCandidates, ());
  for (size_t i = 0; i < ids.size(); ++i)
    TEST_EQUAL(ids[i], i + 1, ());
}

}  // namespace bookmark_name_index_tests

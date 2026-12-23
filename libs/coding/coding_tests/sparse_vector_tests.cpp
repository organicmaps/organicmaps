#include "testing/testing.hpp"

#include "coding/sparse_vector.hpp"

UNIT_TEST(SparseVector_Smoke)
{
  uint32_t const arr[] = {0, 0, 5, 0, 7, 1000, 0, 0, 1, 0};
  uint64_t const count = std::size(arr);

  coding::SparseVectorBuilder<uint32_t> builder(count);
  for (uint32_t v : arr)
    if (v == 0)
      builder.PushEmpty();
    else
      builder.PushValue(v);

  auto vec = builder.Build();

  TEST_EQUAL(vec.GetSize(), count, ());
  for (size_t i = 0; i < count; ++i)
  {
    TEST_EQUAL(vec.Has(i), (arr[i] != 0), ());
    if (arr[i] != 0)
      TEST_EQUAL(vec.Get(i), arr[i], ());
  }
}

UNIT_TEST(SparseVector_FromPairs)
{
  // Indexes on both sides of a 64-bit word, in any order.
  std::vector<std::pair<uint32_t, char>> const items = {{130, 'd'}, {0, 'a'}, {64, 'c'}, {63, 'b'}};
  auto const vec = coding::SparseVector<char>::FromPairs(items);

  TEST_EQUAL(vec.GetSize(), 131, ());
  for (auto const & [i, value] : items)
  {
    TEST(vec.Has(i), (i));
    TEST_EQUAL(vec.Get(i), value, ());
  }
  TEST(!vec.Has(1), ());
  TEST(!vec.Has(129), ());

  std::string values;
  uint64_t prev = 0;
  vec.ForEach([&](uint64_t i, char value)
  {
    TEST(values.empty() || prev < i, ());
    prev = i;
    values += value;
  });
  TEST_EQUAL(values, "abcd", ());

  coding::SparseVector<char>::FromPairs(std::vector<std::pair<uint32_t, char>>()).ForEach([](uint64_t, char) {
    TEST(false, ());
  });
}

#pragma once

#include "kml/type_utils.hpp"

#include "base/buffer_vector.hpp"
#include "base/string_utils.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Immutable snapshot of the titles shown in general search.
class BookmarkNameIndex
{
public:
  using Ptr = std::shared_ptr<BookmarkNameIndex const>;
  using Changes = std::unordered_map<kml::MarkId, std::string>;

  // Bound the number of live bookmark lookups even on a one-letter prefix.
  static size_t constexpr kMaxCandidates = 32;
  enum class Rank
  {
    Exact,
    Prefix,
    LaterWord
  };
  struct Match
  {
    kml::MarkId m_id;
    std::string_view m_key;
    Rank m_rank;
  };
  struct Matches
  {
    std::vector<strings::UniString> m_tokens;
    buffer_vector<Match, kMaxCandidates> m_candidates;
  };

  // An empty title removes the ID. An empty index is represented by nullptr.
  static Ptr Update(Ptr const & current, Changes changes);

  // The normalized titles in the matches borrow storage from this snapshot.
  Matches Search(std::string_view query) const;
  static std::string Normalize(std::string_view title);

private:
  struct Title
  {
    kml::MarkId m_id;
    std::string m_key;
  };

  struct Word
  {
    uint32_t m_title;
    uint32_t m_offset;
  };

  auto SortKey(Word word) const;

  std::vector<Title> m_titles;
  std::vector<Word> m_words;
};

#include "map/bookmark_name_index.hpp"

#include "search/common.hpp"

#include "indexer/search_string_utils.hpp"

#include "base/checked_cast.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <limits>
#include <tuple>
#include <utility>

namespace
{
std::string MakeBookmarkKey(std::vector<strings::UniString> const & tokens)
{
  std::string key;
  // The trailing space sorts an exact title first and makes "park " exclude "parker".
  for (auto const & token : tokens)
  {
    key += strings::ToUtf8(token);
    key += ' ';
  }
  return key;
}
}  // namespace

std::string BookmarkNameIndex::Normalize(std::string_view title)
{
  // Sorting every suffix of a long, repetitive imported name can take quadratic time.
  auto tokens = search::NormalizeAndTokenizeString(title);
  if (tokens.size() > search::kMaxNumTokens)
    tokens.resize(search::kMaxNumTokens);
  return MakeBookmarkKey(tokens);
}

auto BookmarkNameIndex::SortKey(Word word) const
{
  auto const & title = m_titles[word.m_title];
  return std::tuple(word.m_offset != 0, std::string_view(title.m_key).substr(word.m_offset), title.m_id);
}

BookmarkNameIndex::Ptr BookmarkNameIndex::Update(Ptr const & current, Changes changes)
{
  if (changes.empty())
    return current;

  for (auto & [id, title] : changes)
    if (!title.empty())
      title = Normalize(title);

  // Keep the relative order of unchanged words, even when their titles move to new slots.
  uint32_t constexpr kRemoved = std::numeric_limits<uint32_t>::max();
  std::vector<uint32_t> remap;
  uint32_t kept = 0;
  size_t wordCount = current ? current->m_words.size() : 0;
  if (current)
  {
    remap.reserve(current->m_titles.size());
    for (auto const & title : current->m_titles)
    {
      auto const it = changes.find(title.m_id);
      if (it != changes.end() && it->second != title.m_key)
      {
        wordCount -= std::ranges::count(title.m_key, ' ');
        remap.push_back(kRemoved);
        continue;
      }
      if (it != changes.end())
      {
        changes.erase(it);
        if (changes.empty())
          return current;
      }
      remap.push_back(kept++);
    }
  }

  std::erase_if(changes, [](auto const & change) { return change.second.empty(); });
  if (kept == remap.size() && changes.empty())
    return current;
  if (kept == 0 && changes.empty())
    return nullptr;

  auto next = std::make_shared<BookmarkNameIndex>();
  auto & titles = next->m_titles;
  auto & words = next->m_words;
  auto const titleCount = base::checked_cast<uint32_t>(kept + changes.size());
  titles.reserve(titleCount);
  for (size_t i = 0; i < remap.size(); ++i)
    if (remap[i] != kRemoved)
      titles.push_back(current->m_titles[i]);
  for (auto & [id, key] : changes)
  {
    wordCount += std::ranges::count(key, ' ');
    titles.push_back({id, std::move(key)});
  }

  words.reserve(wordCount);
  if (kept > 0)
  {
    for (auto const word : current->m_words)
      if (remap[word.m_title] != kRemoved)
        words.push_back({remap[word.m_title], word.m_offset});
  }

  auto const sorted = words.size();
  for (uint32_t slot = kept; slot < titleCount; ++slot)
  {
    auto const & key = titles[slot].m_key;
    for (size_t pos = 0; pos < key.size(); pos = key.find(' ', pos) + 1)
      words.push_back({slot, base::checked_cast<uint32_t>(pos)});
  }
  auto const less = [&next](Word a, Word b) { return next->SortKey(a) < next->SortKey(b); };
  auto const middle = words.begin() + sorted;
  std::sort(middle, words.end(), less);
  std::inplace_merge(words.begin(), middle, words.end(), less);
  return next;
}

BookmarkNameIndex::Matches BookmarkNameIndex::Search(std::string_view query) const
{
  Matches matches;
  bool const prefix = search::TokenizeStringAndCheckIfLastTokenIsPrefix(query, matches.m_tokens);
  if (matches.m_tokens.empty() || matches.m_tokens.size() > search::kMaxNumTokens)
    return matches;
  auto key = MakeBookmarkKey(matches.m_tokens);
  auto const exactSize = key.size();
  if (prefix)
    key.pop_back();

  auto & candidates = matches.m_candidates;
  for (bool later : {false, true})
  {
    auto const first = std::tuple(later, std::string_view(key), kml::MarkId{0});
    auto it = std::ranges::lower_bound(m_words, first, {}, [this](Word word) { return SortKey(word); });
    for (; it != m_words.end(); ++it)
    {
      auto const [isLater, suffix, id] = SortKey(*it);
      if (isLater != later || !suffix.starts_with(key))
        break;
      if (later && std::ranges::find(candidates, id, &Match::m_id) != candidates.end())
        continue;
      auto const rank = later ? Rank::LaterWord : suffix.size() == exactSize ? Rank::Exact : Rank::Prefix;
      candidates.push_back({id, m_titles[it->m_title].m_key, rank});
      if (candidates.size() == kMaxCandidates)
        return matches;
    }
  }
  return matches;
}

#pragma once

#include "base/buffer_vector.hpp"

#include <cstdint>
#include <string>

namespace search::v2
{

/// @note Do not change order here. Uses as array index.
enum Type
{
  POI = 0,
  STREET,
  PLACE
};

/// The kind of a parent place of a result: not told, always zero.
using PlaceTypeHolder = uint8_t;

/// The codes of the locales of CategoriesHolder which a query takes the category names of.
using CategoryLocales = buffer_vector<int8_t, 3>;

/// How the category tokens of a query name the category of a result: the words of a name of the category which the
/// tokens are, and all the words of that name. "tap" is 1 of the 2 words of "Water Tap", "place" of a French
/// address 1 of the 3 of "Place de stationnement handicapé".
struct CategoryNameMatch
{
  uint8_t m_matched = 0;
  uint8_t m_words = 0;
};

/// How the words of a query, its stop words too, begin a name: the whole name ("Gässle" of "gässle", not "Im
/// Gässle"), or its start ("Heide Park Resort" of "heide park", as a query typed char by char gets to a name).
enum class NameStart : uint8_t
{
  No,
  Start,
  Whole
};

inline std::string DebugPrint(NameStart start)
{
  switch (start)
  {
  case NameStart::No: return "No";
  case NameStart::Start: return "Start";
  case NameStart::Whole: return "Whole";
  }
  return {};
}

}  // namespace search::v2

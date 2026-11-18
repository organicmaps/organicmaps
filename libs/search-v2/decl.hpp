#pragma once

#include "base/buffer_vector.hpp"

#include <cstdint>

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

}  // namespace search::v2

#pragma once

#include "search-v2/search_set.hpp"

#include <algorithm>
#include <utility>

namespace search::v2
{

template <typename T>
inline T * CastTo(SearchSetPtr const & p)
{
  return dynamic_cast<T *>(p.get());
}

}  // namespace search::v2

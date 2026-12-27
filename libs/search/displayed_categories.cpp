#include "search/displayed_categories.hpp"

namespace search
{
DisplayedCategories::Keys const & DisplayedCategories::GetKeys() const
{
  static Keys const keys = {"category_eat",      "category_hotel",      "category_food",          "category_tourism",
                            "category_wifi",     "category_transport",  "category_fuel",          "category_parking",
                            "category_shopping", "category_secondhand", "category_atm",           "category_nightlife",
                            "category_children", "category_bank",       "category_entertainment", "category_water",
                            "category_hospital", "category_pharmacy",   "category_recycling",     "category_rv",
                            "category_police",   "category_toilet",     "category_post"};
  return keys;
}
}  // namespace search

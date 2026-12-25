#pragma once

#include "geometry/point_with_altitude.hpp"

#include <chrono>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace feature
{
class RegionData;
}

namespace kml
{
using TimestampClock = std::chrono::system_clock;
using Timestamp = std::chrono::time_point<TimestampClock>;

class TimestampMillis : public Timestamp
{
public:
  TimestampMillis() = default;
  explicit TimestampMillis(Timestamp const & ts) : Timestamp{ts} {}
  TimestampMillis & operator=(Timestamp const & ts)
  {
    if (this != &ts)
      Timestamp::operator=(ts);
    return *this;
  }
};

using TrackGeometry = std::vector<geometry::PointWithAltitude>;

// Ordered: the language order decides the KML element and KMB string table order.
using LocalizableString = std::map<int8_t, std::string>;
using LocalizableStringSubIndex = std::map<int8_t, uint32_t>;
using LocalizableStringIndex = std::vector<LocalizableStringSubIndex>;
using Properties = std::map<std::string, std::string>;

using MarkGroupId = uint64_t;
using MarkId = uint64_t;
using TrackId = uint64_t;
using AreaId = uint64_t;
using LocalId = uint8_t;

using MarkIdCollection = std::vector<MarkId>;
using TrackIdCollection = std::vector<TrackId>;
using AreaIdCollection = std::vector<AreaId>;

using MarkIdSet = std::set<MarkId, std::greater<MarkId>>;
using TrackIdSet = std::set<TrackId>;
using AreaIdSet = std::set<AreaId>;

using GroupIdCollection = std::vector<MarkGroupId>;
using GroupIdSet = std::set<MarkGroupId>;

MarkGroupId constexpr kInvalidMarkGroupId = std::numeric_limits<MarkGroupId>::max();
MarkId constexpr kInvalidMarkId = std::numeric_limits<MarkId>::max();
MarkId constexpr kDebugMarkId = kInvalidMarkId - 1;
TrackId constexpr kInvalidTrackId = std::numeric_limits<TrackId>::max();
AreaId constexpr kInvalidAreaId = std::numeric_limits<AreaId>::max();
TrackId constexpr kTempRelationTrackId = kInvalidTrackId - 1;
// The only values Organic Maps ever writes into the vestigial "Collections" slots,
// see CategoryData::m_unusedCompilationId.
uint64_t constexpr kUnusedCompilationId = std::numeric_limits<uint64_t>::max();
uint8_t constexpr kUnusedCompilationType = 0;

inline uint64_t ToSecondsSinceEpoch(Timestamp const & time)
{
  auto const s = std::chrono::duration_cast<std::chrono::seconds>(time.time_since_epoch());
  return static_cast<uint64_t>(s.count());
}

inline Timestamp FromSecondsSinceEpoch(uint64_t seconds)
{
  return Timestamp(std::chrono::seconds(seconds));
}

inline bool IsEqual(Timestamp const & ts1, Timestamp const & ts2)
{
  return ToSecondsSinceEpoch(ts1) == ToSecondsSinceEpoch(ts2);
}

uint32_t constexpr kEmptyStringId = 0;
double constexpr kMinLineWidth = 0.0;
double constexpr kMaxLineWidth = 100.0;
double constexpr kMinRating = 0.0;
double constexpr kMaxRating = 10.0;
uint8_t constexpr kDoubleBits = 30;

int8_t constexpr kDefaultLangCode = 0;

inline std::string GetDefaultStr(LocalizableString const & str)
{
  return (str.empty() || str.find(kDefaultLangCode) == str.end()) ? "" : str.at(kDefaultLangCode);
}

inline void SetDefaultStr(LocalizableString & localizableStr, std::string const & str)
{
  if (str.empty())
  {
    localizableStr.erase(kDefaultLangCode);
    return;
  }

  localizableStr[kDefaultLangCode] = str;
}

bool IsEqual(m2::PointD const & lhs, m2::PointD const & rhs);
bool IsEqual(geometry::PointWithAltitude const & lhs, geometry::PointWithAltitude const & rhs);

// Compare Mercator positions with longitude wrapping at kMwmPointAccuracy.
// At the existing export precision, rounding can bring distinct points within this tolerance.
// Losing very short sections on reload is an accepted limitation.
bool IsSameTrackPoint(m2::PointD const & lhs, m2::PointD const & rhs);

template <class T>
bool IsEqual(std::vector<T> const & lhs, std::vector<T> const & rhs)
{
  if (lhs.size() != rhs.size())
    return false;

  for (size_t i = 0; i < lhs.size(); ++i)
    if (!IsEqual(lhs[i], rhs[i]))
      return false;

  return true;
}

struct BookmarkData;
// Passing "default" selects the device-independent LocalizableString ordering used for
// serialization. The localized feature type remains the final fallback for a nameless bookmark.
std::string GetPreferredBookmarkName(BookmarkData const & bmData, std::string_view languageOrig);
std::string GetPreferredBookmarkStr(LocalizableString const & name, std::string const & languageNorm);
std::string GetPreferredBookmarkStr(LocalizableString const & name, feature::RegionData const & regionData,
                                    std::string const & languageNorm);
std::string GetLocalizedFeatureType(std::vector<uint32_t> const & types);

// Selects one device-independent value for serialization and other stable output. Prefers
// default/int_name/en; if none exists, the lowest language code wins as a deterministic last
// resort, so a non-empty localized value is never dropped. The view points into lstr.
// Note that a value picked this way is promoted to the "default" language when a KML file written
// with it is loaded back, see KmlParser::CharData.
std::string_view GetStringForExport(LocalizableString const & lstr);

// m_collectionIndex is mutable because it is filled during serialization.
/// @todo Not good design to store intermediate ser/des index inside data.

#define DECLARE_COLLECTABLE(IndexType, ...)            \
  mutable IndexType m_collectionIndex;                 \
  template <typename Collector>                        \
  void Collect(Collector & collector)                  \
  {                                                    \
    collector.Collect(m_collectionIndex, __VA_ARGS__); \
  }                                                    \
  template <typename Collector>                        \
  void Collect(Collector & collector) const            \
  {                                                    \
    collector.Collect(m_collectionIndex, __VA_ARGS__); \
  }                                                    \
  void ClearCollectionIndex() const                    \
  {                                                    \
    m_collectionIndex.clear();                         \
  }

#define VISITOR_COLLECTABLE visitor(m_collectionIndex, "collectionIndex")

#define SKIP_VISITING(Type)                        \
  void operator()(Type, char const * = nullptr) {}

inline constexpr char const * kSyncIdKey = "syncId";
inline constexpr char const * kSyncLastChangedKey = "syncLastChanged";

int64_t NowUtcMillis();
std::string GenerateGuid();
void TouchSyncProperties(Properties & props, bool updateTimestamp = true);
std::string GetSyncId(Properties const & props);
Timestamp GetSyncLastChanged(Properties const & props);

}  // namespace kml

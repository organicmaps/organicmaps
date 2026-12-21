#include "kml/serdes.hpp"
#include "kml/color_parser.hpp"

#include "indexer/classificator.hpp"

#include "coding/hex.hpp"
#include "coding/string_utf8_multilang.hpp"

#include "geometry/mercator.hpp"

#include "base/assert.hpp"
#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"
#include "base/timer.hpp"

#include <algorithm>
#include <unordered_set>
#include <utility>
#include <vector>

#include <glaze/util/zmij.hpp>

namespace kml
{
namespace
{
std::string_view constexpr kPlacemark = "Placemark";
std::string_view constexpr kStyle = "Style";
std::string_view constexpr kDocument = "Document";
std::string_view constexpr kStyleMap = "StyleMap";
std::string_view constexpr kStyleUrl = "styleUrl";
std::string_view constexpr kPair = "Pair";
std::string_view constexpr kExtendedData = "ExtendedData";
std::string_view constexpr kCompilation = "mwm:compilation";
std::string_view constexpr kExtendedDataHeader = "<ExtendedData xmlns:mwm=\"https://omaps.app\">\n";
std::string_view constexpr kExtendedDataFooter = "</ExtendedData>\n";
std::string_view constexpr kCoordinates = "coordinates";
std::string_view constexpr kXmlnsPrefix = "xmlns:";

bool IsTrack(std::string const & s)
{
  return s == "Track" || s == "gx:Track";
}

bool IsCoord(std::string_view s)
{
  return s == "coord" || s == "gx:coord";
}

bool IsWhenTag(std::string const & s)
{
  return s == "when";
}

// The prefix the parser matches for names in the namespace: none for KML, gx: and mwm: for the extensions.
std::optional<std::string_view> GetKnownPrefix(std::string_view uri)
{
  if (uri == "http://www.opengis.net/kml/2.2" || uri == "http://earth.google.com/kml/2.0" ||
      uri == "http://earth.google.com/kml/2.1" || uri == "http://earth.google.com/kml/2.2")
    return "";
  if (uri == "http://www.google.com/kml/ext/2.2")
    return "gx:";
  // Written by OM and earlier by MAPS.ME, and Google Earth Pro's placeholder for an undeclared mwm: prefix.
  if (uri == "https://omaps.app" || uri == "https://maps.me" || uri == "http://mapswith.me" ||
      uri == "http://mapswithme.com" || uri == "urn:undeclared-prefix:mwm")
    return "mwm:";
  return {};
}

std::string_view constexpr kKmlHeader =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<kml xmlns=\"http://www.opengis.net/kml/2.2\" xmlns:gx=\"http://www.google.com/kml/ext/2.2\" "
    "xmlns:om=\"https://omaps.app\">\n"
    "<Document>\n";

std::string_view constexpr kKmlFooter =
    "</Document>\n"
    "</kml>\n";

PredefinedColor ExtractPlacemarkPredefinedColor(std::string const & s)
{
  if (s == "#placemark-red")
    return PredefinedColor::Red;
  if (s == "#placemark-blue")
    return PredefinedColor::Blue;
  if (s == "#placemark-purple")
    return PredefinedColor::Purple;
  if (s == "#placemark-yellow")
    return PredefinedColor::Yellow;
  if (s == "#placemark-pink")
    return PredefinedColor::Pink;
  if (s == "#placemark-brown")
    return PredefinedColor::Brown;
  if (s == "#placemark-green")
    return PredefinedColor::Green;
  if (s == "#placemark-orange")
    return PredefinedColor::Orange;
  if (s == "#placemark-deeppurple")
    return PredefinedColor::DeepPurple;
  if (s == "#placemark-lightblue")
    return PredefinedColor::LightBlue;
  if (s == "#placemark-cyan")
    return PredefinedColor::Cyan;
  if (s == "#placemark-teal")
    return PredefinedColor::Teal;
  if (s == "#placemark-lime")
    return PredefinedColor::Lime;
  if (s == "#placemark-deeporange")
    return PredefinedColor::DeepOrange;
  if (s == "#placemark-gray")
    return PredefinedColor::Gray;
  if (s == "#placemark-bluegray")
    return PredefinedColor::BlueGray;

  // Unknown styleUrl: not a preset. The caller resolves StyleMap aliases and may read an explicit
  // custom IconStyle color; a truly colorless pin is coerced to the default preset later.
  return PredefinedColor::None;
}

constexpr std::string_view GetStyleForPredefinedColor(PredefinedColor color)
{
  switch (color)
  {
  case PredefinedColor::Red: return "placemark-red";
  case PredefinedColor::Blue: return "placemark-blue";
  case PredefinedColor::Purple: return "placemark-purple";
  case PredefinedColor::Yellow: return "placemark-yellow";
  case PredefinedColor::Pink: return "placemark-pink";
  case PredefinedColor::Brown: return "placemark-brown";
  case PredefinedColor::Green: return "placemark-green";
  case PredefinedColor::Orange: return "placemark-orange";
  case PredefinedColor::DeepPurple: return "placemark-deeppurple";
  case PredefinedColor::LightBlue: return "placemark-lightblue";
  case PredefinedColor::Cyan: return "placemark-cyan";
  case PredefinedColor::Teal: return "placemark-teal";
  case PredefinedColor::Lime: return "placemark-lime";
  case PredefinedColor::DeepOrange: return "placemark-deeporange";
  case PredefinedColor::Gray: return "placemark-gray";
  case PredefinedColor::BlueGray: return "placemark-bluegray";
  case PredefinedColor::None:
  case PredefinedColor::Count: return {};
  }
  UNREACHABLE();
}

BookmarkIcon GetIcon(std::string const & iconName)
{
  for (size_t i = 0; i < static_cast<size_t>(BookmarkIcon::Count); ++i)
  {
    auto const icon = static_cast<BookmarkIcon>(i);
    if (iconName == ToString(icon))
      return icon;
  }
  return BookmarkIcon::None;
}

void SaveColorToABGR(Writer & writer, uint32_t rgba)
{
  writer << NumToHex(static_cast<uint8_t>(rgba & 0xFF)) << NumToHex(static_cast<uint8_t>((rgba >> 8) & 0xFF))
         << NumToHex(static_cast<uint8_t>((rgba >> 16) & 0xFF)) << NumToHex(static_cast<uint8_t>((rgba >> 24) & 0xFF));
}

// Preset style: a tintable <Icon><href> plus an explicit <color> so 3rd-party viewers that honour
// IconStyle color render the right hue (the preset name in the style id keeps old OM compatible).
void SaveStyle(Writer & writer, std::string_view style, uint32_t iconColorRGBA, std::string_view const indent)
{
  if (style.empty())
    return;

  writer << indent << kIndent2 << "<Style id=\"" << style << "\">\n" << indent << kIndent4 << "<IconStyle>\n";
  writer << indent << kIndent6 << "<color>";
  SaveColorToABGR(writer, iconColorRGBA);
  writer << "</color>\n";
  writer << indent << kIndent6 << "<Icon>\n"
         << indent << kIndent8 << "<href>https://omaps.app/placemarks/" << style << ".png</href>\n"
         << indent << kIndent6 << "</Icon>\n"
         << indent << kIndent4 << "</IconStyle>\n"
         << indent << kIndent2 << "</Style>\n";
}

// Shared document-level style id for a custom (non-preset) color, referenced by every bookmark of
// that exact color via <styleUrl>.
std::string GetStyleForCustomColor(uint32_t rgba)
{
  return "placemark-" + NumToHex(rgba);
}

// One <Style> per unique custom color across all bookmarks. No <Icon><href>: there is no per-color
// asset, and a dead href makes 3rd-party viewers fall back unpredictably; the <color> alone lets
// them tint a default pin.
void SaveCustomColorStyles(Writer & writer, std::vector<BookmarkData> const & bookmarksData)
{
  std::set<uint32_t> customColors;
  for (auto const & bm : bookmarksData)
    if (IsCustomBookmarkColor(bm.m_color))
      customColors.insert(bm.m_color.m_rgba);

  for (auto const rgba : customColors)
  {
    writer << kIndent2 << "<Style id=\"" << GetStyleForCustomColor(rgba) << "\">\n" << kIndent4 << "<IconStyle>\n";
    writer << kIndent6 << "<color>";
    SaveColorToABGR(writer, rgba);
    writer << "</color>\n";
    writer << kIndent4 << "</IconStyle>\n" << kIndent2 << "</Style>\n";
  }
}

std::string TimestampToString(Timestamp const & timestamp)
{
  auto const ts = TimestampClock::to_time_t(timestamp);
  std::string strTimeStamp = base::TimestampToString(ts);
  if (strTimeStamp.size() != 20)
    MYTHROW(KmlWriter::WriteKmlException, ("We always generate fixed length UTC-format timestamp."));
  return strTimeStamp;
}

void SaveLocalizableString(Writer & writer, LocalizableString const & str, std::string const & tagName,
                           std::string_view const indent)
{
  writer << indent << "<mwm:" << tagName << ">\n";
  for (auto const & s : str)
  {
    writer << indent << kIndent2 << "<mwm:lang code=\"" << StringUtf8Multilang::GetLangByCode(s.first) << "\">";
    SaveStringWithCDATA(writer, s.second);
    writer << "</mwm:lang>\n";
  }
  writer << indent << "</mwm:" << tagName << ">\n";
}

template <class StringViewLike>
void SaveStringsArray(Writer & writer, std::vector<StringViewLike> const & stringsArray, std::string const & tagName,
                      std::string_view const indent)
{
  if (stringsArray.empty())
    return;

  writer << indent << "<mwm:" << tagName << ">\n";
  for (auto const & s : stringsArray)
  {
    writer << indent << kIndent2 << "<mwm:value>";
    // Constants from our code do not need any additional checks or escaping.
    if constexpr (std::is_same_v<StringViewLike, std::string_view>)
    {
      ASSERT_EQUAL(s.find_first_of("<&"), std::string_view::npos, ("Use std::string overload for", s));
      writer << s;
    }
    else
      SaveStringWithCDATA(writer, s);
    writer << "</mwm:value>\n";
  }
  writer << indent << "</mwm:" << tagName << ">\n";
}

// Attribute values cannot use CDATA: escape the characters which end or break them, and the whitespace
// which a reader would normalize to a space.
void SaveAttributeValue(Writer & writer, std::string_view s)
{
  std::string_view constexpr kEscaped = "&<\"\t\n\r";
  for (auto pos = s.find_first_of(kEscaped); pos != std::string_view::npos; pos = s.find_first_of(kEscaped))
  {
    writer << s.substr(0, pos);
    switch (s[pos])
    {
    case '&': writer << "&amp;"; break;
    case '<': writer << "&lt;"; break;
    case '"': writer << "&quot;"; break;
    case '\t': writer << "&#9;"; break;
    case '\n': writer << "&#10;"; break;
    default: writer << "&#13;"; break;
    }
    s.remove_prefix(pos + 1);
  }
  writer << s;
}

void SaveStringsMap(Writer & writer, std::map<std::string, std::string> const & stringsMap, std::string const & tagName,
                    std::string_view const indent)
{
  if (stringsMap.empty())
    return;

  writer << indent << "<mwm:" << tagName << ">\n";
  for (auto const & p : stringsMap)
  {
    writer << indent << kIndent2 << "<mwm:value key=\"";
    SaveAttributeValue(writer, p.first);
    writer << "\">";
    SaveStringWithCDATA(writer, p.second);
    writer << "</mwm:value>\n";
  }
  writer << indent << "</mwm:" << tagName << ">\n";
}

void SaveCategoryExtendedData(Writer & writer, CategoryData const & categoryData)
{
  writer << kIndent2 << kExtendedDataHeader;

  SaveLocalizableString(writer, categoryData.m_name, "name", kIndent4);
  SaveLocalizableString(writer, categoryData.m_annotation, "annotation", kIndent4);
  SaveLocalizableString(writer, categoryData.m_description, "description", kIndent4);

  if (!categoryData.m_imageUrl.empty())
  {
    writer << kIndent4 << "<mwm:imageUrl>";
    SaveStringWithCDATA(writer, categoryData.m_imageUrl);
    writer << "</mwm:imageUrl>\n";
  }

  if (!categoryData.m_authorId.empty() || !categoryData.m_authorName.empty())
  {
    writer << kIndent4 << "<mwm:author id=\"";
    SaveAttributeValue(writer, categoryData.m_authorId);
    writer << "\">";
    SaveStringWithCDATA(writer, categoryData.m_authorName);
    writer << "</mwm:author>\n";
  }

  if (categoryData.m_lastModified != Timestamp())
  {
    writer << kIndent4 << "<mwm:lastModified>" << TimestampToString(categoryData.m_lastModified)
           << "</mwm:lastModified>\n";
  }

  double constexpr kEps = 1e-5;
  if (fabs(categoryData.m_rating) > kEps)
    writer << kIndent4 << "<mwm:rating>" << strings::to_string(categoryData.m_rating) << "</mwm:rating>\n";

  if (categoryData.m_reviewsNumber > 0)
  {
    writer << kIndent4 << "<mwm:reviewsNumber>" << strings::to_string(categoryData.m_reviewsNumber)
           << "</mwm:reviewsNumber>\n";
  }

  writer << kIndent4 << "<mwm:accessRules>" << DebugPrint(categoryData.m_accessRules) << "</mwm:accessRules>\n";

  SaveStringsArray(writer, categoryData.m_tags, "tags", kIndent4);

  SaveStringsArray(writer, categoryData.m_toponyms, "toponyms", kIndent4);

  std::vector<std::string_view> languageCodes;
  languageCodes.reserve(categoryData.m_languageCodes.size());
  for (auto const & lang : categoryData.m_languageCodes)
    if (auto const str = StringUtf8Multilang::GetLangByCode(lang); !str.empty())
      languageCodes.push_back(str);

  SaveStringsArray(writer, languageCodes, "languageCodes", kIndent4);

  SaveStringsMap(writer, categoryData.m_properties, "properties", kIndent4);

  writer << kIndent2 << kExtendedDataFooter;
}

void SaveCategoryData(Writer & writer, CategoryData const & categoryData)
{
  for (uint8_t i = 0; i < base::Underlying(PredefinedColor::Count); ++i)
  {
    auto const color = static_cast<PredefinedColor>(i);
    SaveStyle(writer, GetStyleForPredefinedColor(color), ColorFromPredefinedColor(color).GetRGBA(), kIndent0);
  }

  // Use CDATA if we have special symbols in the name.
  if (auto const name = GetStringForExport(categoryData.m_name); !name.empty())
  {
    writer << kIndent2 << "<name>";
    SaveStringWithCDATA(writer, name);
    writer << "</name>\n";
  }

  if (auto const description = GetStringForExport(categoryData.m_description); !description.empty())
  {
    writer << kIndent2 << "<description>";
    SaveStringWithCDATA(writer, description);
    writer << "</description>\n";
  }

  writer << kIndent2 << "<visibility>" << (categoryData.m_visible ? "1" : "0") << "</visibility>\n";

  SaveCategoryExtendedData(writer, categoryData);
}

void SaveBookmarkExtendedData(Writer & writer, BookmarkData const & bookmarkData)
{
  writer << kIndent4 << kExtendedDataHeader;
  if (!bookmarkData.m_name.empty())
    SaveLocalizableString(writer, bookmarkData.m_name, "name", kIndent6);

  if (!bookmarkData.m_description.empty())
    SaveLocalizableString(writer, bookmarkData.m_description, "description", kIndent6);

  if (!bookmarkData.m_featureTypes.empty())
  {
    std::vector<std::string> types;
    types.reserve(bookmarkData.m_featureTypes.size());
    auto const & c = classif();
    for (auto const type : bookmarkData.m_featureTypes)
      types.push_back(c.GetReadableObjectName(type));

    SaveStringsArray(writer, types, "featureTypes", kIndent6);
  }

  if (!bookmarkData.m_customName.empty())
    SaveLocalizableString(writer, bookmarkData.m_customName, "customName", kIndent6);

  if (bookmarkData.m_viewportScale != 0)
  {
    auto const scale = strings::to_string(static_cast<double>(bookmarkData.m_viewportScale));
    writer << kIndent6 << "<mwm:scale>" << scale << "</mwm:scale>\n";
  }

  if (bookmarkData.m_icon != BookmarkIcon::None)
    writer << kIndent6 << "<mwm:icon>" << ToString(bookmarkData.m_icon) << "</mwm:icon>\n";

  if (!bookmarkData.m_boundTracks.empty())
  {
    std::vector<std::string> boundTracks;
    boundTracks.reserve(bookmarkData.m_boundTracks.size());
    for (auto const & t : bookmarkData.m_boundTracks)
      boundTracks.push_back(strings::to_string(static_cast<uint32_t>(t)));
    SaveStringsArray(writer, boundTracks, "boundTracks", kIndent6);
  }

  if (bookmarkData.m_modifiedTimestamp != Timestamp())
    writer << kIndent6 << "<om:modified>" << TimestampToString(bookmarkData.m_modifiedTimestamp) << "</om:modified>\n";

  if (!bookmarkData.m_nearestToponym.empty())
  {
    writer << kIndent6 << "<mwm:nearestToponym>";
    SaveStringWithCDATA(writer, bookmarkData.m_nearestToponym);
    writer << "</mwm:nearestToponym>\n";
  }

  if (bookmarkData.m_minZoom > 1)
    writer << kIndent6 << "<mwm:minZoom>" << strings::to_string(bookmarkData.m_minZoom) << "</mwm:minZoom>\n";

  SaveStringsMap(writer, bookmarkData.m_properties, "properties", kIndent6);

  writer << kIndent4 << kExtendedDataFooter;
}

void SaveBookmarkData(Writer & writer, BookmarkData const & bookmarkData)
{
  writer << kIndent2 << "<Placemark>\n";
  writer << kIndent4 << "<name>";
  SaveStringWithCDATA(writer, GetPreferredBookmarkName(bookmarkData, "default"));
  writer << "</name>\n";

  if (auto const description = GetStringForExport(bookmarkData.m_description); !description.empty())
  {
    writer << kIndent4 << "<description>";
    SaveStringWithCDATA(writer, description);
    writer << "</description>\n";
  }

  // Use the standard KML <visibility> element (default is visible, so emit only when hidden).
  if (!bookmarkData.m_visible)
    writer << kIndent4 << "<visibility>0</visibility>\n";

  if (bookmarkData.m_createdTimestamp != Timestamp())
  {
    writer << kIndent4 << "<TimeStamp><when>" << TimestampToString(bookmarkData.m_createdTimestamp)
           << "</when></TimeStamp>\n";
  }

  // Custom colors reference a shared #placemark-<rgbahex> style; presets keep #placemark-<name> so
  // old OM still matches by name. A bookmark that slipped through unnormalized as {None, 0} falls
  // back to the default preset rather than emitting an empty styleUrl.
  std::string styleUrl;
  if (IsCustomBookmarkColor(bookmarkData.m_color))
    styleUrl = GetStyleForCustomColor(bookmarkData.m_color.m_rgba);
  else if (auto const preset = GetStyleForPredefinedColor(bookmarkData.m_color.m_predefinedColor); !preset.empty())
    styleUrl = preset;
  else
    styleUrl = GetStyleForPredefinedColor(PredefinedColor::Red);

  writer << kIndent4 << "<styleUrl>#" << styleUrl << "</styleUrl>\n"
         << kIndent4 << "<Point><coordinates>" << PointToLineString(bookmarkData.m_point) << "</coordinates></Point>\n";

  SaveBookmarkExtendedData(writer, bookmarkData);

  writer << kIndent2 << "</Placemark>\n";
}

void SaveTrackLayer(Writer & writer, TrackLayer const & layer, std::string_view const indent)
{
  writer << indent << "<color>";
  SaveColorToABGR(writer, layer.m_color.m_rgba);
  writer << "</color>\n";
  writer << indent << "<width>" << strings::to_string(layer.m_lineWidth) << "</width>\n";
}

void SaveTimedTrackSection(Writer & writer, MultiGeometry::LineT const & line, MultiGeometry::TimeT const & times,
                           std::string_view indent)
{
  writer << indent << "<gx:Track>\n";
  for (auto const time : times)
    writer << indent << kIndent4 << "<when>" << base::SecondsSinceEpochToString(time) << "</when>\n";

  for (auto const & point : line)
    writer << indent << kIndent4 << "<gx:coord>" << PointToGxString(point) << "</gx:coord>\n";

  writer << indent << "</gx:Track>\n";
}

void SaveTrackGeometry(Writer & writer, MultiGeometry const & geom)
{
  ASSERT(geom.IsValid(), ());
  // gx:MultiTrack accepts only timed sections. MultiGeometry keeps mixed sections in source order.
  bool const allTimed = std::ranges::all_of(geom.m_timestamps, [](auto const & times) { return !times.empty(); });
  bool const multipleSections = geom.m_lines.size() > 1;
  std::string_view const wrapper = allTimed ? "gx:MultiTrack" : "MultiGeometry";
  auto const indent = multipleSections ? kIndent8 : kIndent4;
  if (multipleSections)
    writer << kIndent4 << "<" << wrapper << ">\n";

  for (size_t i = 0; i < geom.m_lines.size(); ++i)
  {
    auto const & line = geom.m_lines[i];
    if (auto const & times = geom.m_timestamps[i]; !times.empty())
    {
      SaveTimedTrackSection(writer, line, times, indent);
      continue;
    }

    writer << indent << "<LineString><coordinates>" << PointToLineString(line.front());
    for (size_t j = 1; j < line.size(); ++j)
      writer << " " << PointToLineString(line[j]);
    writer << "</coordinates></LineString>\n";
  }

  if (multipleSections)
    writer << kIndent4 << "</" << wrapper << ">\n";
}

void SaveTrackExtendedData(Writer & writer, TrackData const & trackData)
{
  writer << kIndent4 << kExtendedDataHeader;
  SaveLocalizableString(writer, trackData.m_name, "name", kIndent6);
  SaveLocalizableString(writer, trackData.m_description, "description", kIndent6);

  auto const localId = strings::to_string(static_cast<uint32_t>(trackData.m_localId));
  writer << kIndent6 << "<mwm:localId>" << localId << "</mwm:localId>\n";

  writer << kIndent6 << "<mwm:additionalStyle>\n";
  for (size_t i = 1 /* since second layer */; i < trackData.m_layers.size(); ++i)
  {
    writer << kIndent8 << "<mwm:additionalLineStyle>\n";
    SaveTrackLayer(writer, trackData.m_layers[i], kIndent10);
    writer << kIndent8 << "</mwm:additionalLineStyle>\n";
  }
  writer << kIndent6 << "</mwm:additionalStyle>\n";

  if (!trackData.m_routerType.empty())
  {
    writer << kIndent6 << "<mwm:routerType>";
    SaveStringWithCDATA(writer, trackData.m_routerType);
    writer << "</mwm:routerType>\n";
  }
  if (trackData.m_modifiedTimestamp != Timestamp())
    writer << kIndent6 << "<om:modified>" << TimestampToString(trackData.m_modifiedTimestamp) << "</om:modified>\n";

  if (!trackData.m_stops.empty())
  {
    writer << kIndent6 << "<mwm:stops>\n";
    for (auto const & stop : trackData.m_stops)
    {
      writer << kIndent8 << "<mwm:stop>\n";
      writer << kIndent10 << "<mwm:point>" << PointToString(stop.m_point, ',') << "</mwm:point>\n";
      if (!stop.m_name.empty())
      {
        writer << kIndent10 << "<mwm:name>";
        SaveStringWithCDATA(writer, stop.m_name);
        writer << "</mwm:name>\n";
      }
      writer << kIndent8 << "</mwm:stop>\n";
    }
    writer << kIndent6 << "</mwm:stops>\n";
  }

  SaveStringsArray(writer, trackData.m_nearestToponyms, "nearestToponyms", kIndent6);
  SaveStringsMap(writer, trackData.m_properties, "properties", kIndent6);

  writer << kIndent4 << kExtendedDataFooter;
}

void SaveTrackData(Writer & writer, TrackData const & trackData)
{
  writer << kIndent2 << "<Placemark>\n";
  if (auto const name = GetStringForExport(trackData.m_name); !name.empty())
  {
    writer << kIndent4 << "<name>";
    SaveStringWithCDATA(writer, name);
    writer << "</name>\n";
  }

  if (auto const description = GetStringForExport(trackData.m_description); !description.empty())
  {
    writer << kIndent4 << "<description>";
    SaveStringWithCDATA(writer, description);
    writer << "</description>\n";
  }

  // Use the standard KML <visibility> element (default is visible, so emit only when hidden).
  // Other KML readers honor it too, and it round-trips via the shared m_visible parse state.
  if (!trackData.m_visible)
    writer << kIndent4 << "<visibility>0</visibility>\n";

  if (trackData.m_layers.empty())
    MYTHROW(KmlWriter::WriteKmlException, ("Layers list is empty."));

  auto const & layer = trackData.m_layers.front();
  writer << kIndent4 << "<Style><LineStyle>\n";
  SaveTrackLayer(writer, layer, kIndent6);
  writer << kIndent4 << "</LineStyle></Style>\n";

  if (trackData.m_createdTimestamp != Timestamp())
  {
    writer << kIndent4 << "<TimeStamp><when>" << TimestampToString(trackData.m_createdTimestamp)
           << "</when></TimeStamp>\n";
  }

  SaveTrackGeometry(writer, trackData.m_geometry);
  SaveTrackExtendedData(writer, trackData);

  writer << kIndent2 << "</Placemark>\n";
}

void SaveAreaNumber(Writer & writer, double value)
{
  char buffer[64];
  // The standard floating-point to_chars is unavailable on older supported iOS versions.
  auto const end = glz::to_chars(buffer, value);
  writer << std::string_view(buffer, end - buffer);
}

void SaveAreaRing(Writer & writer, AreaRing const & ring, std::string_view boundary)
{
  CHECK_GREATER_OR_EQUAL(ring.size(), 3, ());
  writer << kIndent6 << "<" << boundary << "><LinearRing><coordinates>\n";
  for (size_t i = 0; i <= ring.size(); ++i)
  {
    auto const & point = ring[i % ring.size()];
    writer << kIndent8;
    SaveAreaNumber(writer, point.m_latLon.m_lon);
    writer << ",";
    SaveAreaNumber(writer, point.m_latLon.m_lat);
    if (point.m_altitude)
    {
      writer << ",";
      SaveAreaNumber(writer, *point.m_altitude);
    }
    writer << "\n";
  }
  writer << kIndent6 << "</coordinates></LinearRing></" << boundary << ">\n";
}

void SaveAreaData(Writer & writer, AreaData const & area)
{
  CHECK(!area.m_polygons.empty(), ());
  writer << kIndent2 << "<Placemark>\n";
  if (auto const name = GetStringForExport(area.m_name); !name.empty())
  {
    writer << kIndent4 << "<name>";
    SaveStringWithCDATA(writer, name);
    writer << "</name>\n";
  }
  if (!area.m_visible)
    writer << kIndent4 << "<visibility>0</visibility>\n";
  if (auto const description = GetStringForExport(area.m_description); !description.empty())
  {
    writer << kIndent4 << "<description>";
    SaveStringWithCDATA(writer, description);
    writer << "</description>\n";
  }
  if (area.m_timestamp != Timestamp{})
    writer << kIndent4 << "<TimeStamp><when>" << TimestampToString(area.m_timestamp) << "</when></TimeStamp>\n";
  writer << kIndent4 << "<Style><LineStyle><color>";
  SaveColorToABGR(writer, area.m_style.m_outlineColor);
  writer << "</color><width>";
  SaveAreaNumber(writer, area.m_style.m_outlineWidth);
  writer << "</width></LineStyle><PolyStyle><color>";
  SaveColorToABGR(writer, area.m_style.m_fillColor);
  writer << "</color><fill>" << (area.m_style.m_fill ? "1" : "0") << "</fill><outline>"
         << (area.m_style.m_outline ? "1" : "0") << "</outline></PolyStyle></Style>\n";
  writer << kIndent4 << kExtendedDataHeader;
  SaveLocalizableString(writer, area.m_name, "name", kIndent6);
  SaveLocalizableString(writer, area.m_description, "description", kIndent6);
  SaveStringsMap(writer, area.m_properties, "properties", kIndent6);
  if (area.m_isMultiPolygon)
    writer << kIndent6 << "<mwm:multiPolygon>1</mwm:multiPolygon>\n";
  if (area.m_altitudeIsWgs84)
    writer << kIndent6 << "<mwm:altitudeIsWgs84>1</mwm:altitudeIsWgs84>\n";
  writer << kIndent4 << kExtendedDataFooter;
  if (area.m_polygons.size() > 1)
    writer << kIndent4 << "<MultiGeometry>\n";
  for (auto const & polygon : area.m_polygons)
  {
    writer << kIndent4 << "<Polygon>\n";
    if (polygon.m_extrude)
      writer << kIndent6 << "<extrude>1</extrude>\n";
    if (!polygon.m_altitudeMode.empty())
    {
      auto const tag = polygon.m_altitudeMode == "relativeToSeaFloor" || polygon.m_altitudeMode == "clampToSeaFloor"
                         ? "gx:altitudeMode"
                         : "altitudeMode";
      writer << kIndent6 << "<" << tag << ">";
      SaveStringWithCDATA(writer, polygon.m_altitudeMode);
      writer << "</" << tag << ">\n";
    }
    SaveAreaRing(writer, polygon.m_outer, "outerBoundaryIs");
    for (auto const & hole : polygon.m_holes)
      SaveAreaRing(writer, hole, "innerBoundaryIs");
    writer << kIndent4 << "</Polygon>\n";
  }
  if (area.m_polygons.size() > 1)
    writer << kIndent4 << "</MultiGeometry>\n";
  writer << kIndent2 << "</Placemark>\n";
}

bool ParsePoint(std::string_view s, char const * delim, m2::PointD & pt, geometry::Altitude & altitude,
                bool singleTuple = false)
{
  // Order in string is: lon, lat, z.
  strings::SimpleTokenizer iter(s, delim);
  double lon, lat;
  if (!iter || !strings::to_double(*iter, lon) || !++iter || !strings::to_double(*iter, lat) ||
      !IsValidLatLon(lat, lon))
    return false;

  if (++iter)
  {
    auto const elevation = *iter;
    if (singleTuple && ++iter)
      return false;
    double rawAltitude;
    if (strings::to_double(elevation, rawAltitude))
      altitude = ToAltitude(rawAltitude);
  }
  pt = mercator::FromLatLon(lat, lon);
  return true;
}

bool ParsePoint(std::string_view s, char const * delim, m2::PointD & pt)
{
  geometry::Altitude dummyAltitude;
  return ParsePoint(s, delim, pt, dummyAltitude);
}

std::optional<geometry::PointWithAltitude> ParsePointWithAltitude(std::string_view s, char const * delim,
                                                                  bool singleTuple = false)
{
  geometry::Altitude altitude = geometry::kInvalidAltitude;
  m2::PointD pt;
  if (!ParsePoint(s, delim, pt, altitude, singleTuple))
    return std::nullopt;
  return geometry::PointWithAltitude(pt, altitude);
}

// Missing or nearly transparent colors need a visible fallback for track display (#5800).
uint32_t GetVisibleTrackColor(uint32_t rgba)
{
  return (rgba & 0xFF) < 10 ? kDefaultTrackColor : rgba;
}
}  // namespace

void KmlWriter::Write(FileData const & fileData)
{
  m_writer << kKmlHeader;

  // Save category.
  SaveCategoryData(m_writer, fileData.m_categoryData);

  // One shared style per unique custom bookmark color (presets are emitted by SaveCategoryData).
  SaveCustomColorStyles(m_writer, fileData.m_bookmarksData);

  // Save bookmarks.
  for (auto const & bookmarkData : fileData.m_bookmarksData)
    SaveBookmarkData(m_writer, bookmarkData);

  // Saving tracks.
  for (auto const & trackData : fileData.m_tracksData)
    SaveTrackData(m_writer, trackData);

  for (auto const & area : fileData.m_areasData)
    SaveAreaData(m_writer, area);

  m_writer << kKmlFooter;
}

KmlParser::KmlParser(FileData & data) : m_data(data), m_attrCode(StringUtf8Multilang::kUnsupportedLanguageCode)
{
  ResetPoint();
}

void KmlParser::ResetPoint()
{
  m_name.clear();
  m_description.clear();
  m_org = {};
  m_predefinedColor = PredefinedColor::None;
  m_viewportScale = 0;
  m_createdTimestamp = {};
  m_modifiedTimestamp = {};

  m_color = 0;
  m_iconColor = 0;
  m_styleId.clear();
  m_mapStyleId.clear();
  m_styleUrlKey.clear();

  m_featureTypes.clear();
  m_customName.clear();
  m_boundTracks.clear();
  m_visible = true;
  m_minZoom = 1;
  m_nearestToponym.clear();
  m_nearestToponyms.clear();
  m_properties.clear();
  m_localId = 0;
  m_trackLayers.clear();
  m_isStyleUrlLayer = false;
  m_trackWidth = kDefaultTrackWidth;
  m_icon = BookmarkIcon::None;
  m_trackStops.clear();
  m_currentTrackStopPoint.reset();
  m_currentTrackStopName.clear();
  m_trackRouterType.clear();

  m_geometry.Clear();
  m_geometryType = GEOMETRY_TYPE_UNKNOWN;
  m_polygon.reset();
  m_areaPolygons.clear();
  m_invalidArea = false;
  m_areaIsMultiPolygon = false;
  m_areaAltitudeIsWgs84 = false;
  m_areaStyle = {};
  m_inlineAreaStyle = {};
  m_areaStyleReference.clear();
}

void KmlParser::ResolveAreaStyles()
{
  for (auto const & pending : m_pendingAreaStyles)
  {
    auto & style = m_data.m_areasData[pending.m_areaIndex].m_style;
    std::string_view reference = pending.m_reference;
    std::unordered_set<std::string_view> visited;
    while (reference.starts_with('#') && visited.insert(reference).second)
    {
      auto const id = reference.substr(1);
      if (auto const it = m_areaStyles.find(id); it != m_areaStyles.end())
      {
        it->second.Apply(style);
        break;
      }
      auto const alias = m_mapStyle2Style.find(id);
      if (alias == m_mapStyle2Style.end())
        break;
      reference = alias->second;
    }
    pending.m_inline.Apply(style);
  }
}

void KmlParser::ParseAreaRing(std::string_view value, AreaRing & ring)
{
  if (!ring.empty())
    m_invalidArea = true;
  strings::Tokenize(value, " \n\r\t", [&](std::string_view tuple)
  {
    auto const comma = tuple.find(',');
    auto const altitude = comma == std::string_view::npos ? comma : tuple.find(',', comma + 1);
    AreaPoint point;
    if (comma == std::string_view::npos || !strings::to_double(tuple.substr(0, comma), point.m_latLon.m_lon) ||
        !strings::to_double(
            tuple.substr(comma + 1, altitude == std::string_view::npos ? altitude : altitude - comma - 1),
            point.m_latLon.m_lat))
    {
      m_invalidArea = true;
      return;
    }
    if (altitude != std::string_view::npos)
    {
      double z;
      if (!strings::to_double(tuple.substr(altitude + 1), z))
      {
        m_invalidArea = true;
        return;
      }
      point.m_altitude = z;
    }
    ring.push_back(point);
  });
}

void KmlParser::SetOrigin(std::string const & s)
{
  m2::PointD pt;
  if (ParsePoint(s, ", \n\r\t", pt))
  {
    m_geometryType = GEOMETRY_TYPE_POINT;
    m_org = pt;
  }
  else
    LOG(LWARNING, ("Can not parse KML point coordinates from", s));
}

void KmlParser::ParseLineString(std::string const & s)
{
  if (m_geometryType != GEOMETRY_TYPE_POINT)
    m_geometryType = GEOMETRY_TYPE_LINE;

  MultiGeometry::LineT line;
  strings::Tokenize(s, " \n\r\t", [&](std::string_view coordinates)
  {
    if (auto const point = ParsePointWithAltitude(coordinates, ","))
      line.push_back(*point);
    else
      LOG(LWARNING, ("Can not parse KML coordinates from", coordinates));
  });

  if (line.size() > 1)
  {
    m_geometry.m_lines.push_back(std::move(line));
    m_geometry.m_timestamps.emplace_back();
  }
}

bool KmlParser::MakeValid()
{
  if (GEOMETRY_TYPE_POINT == m_geometryType)
  {
    // SetOrigin() sets this type only together with a validated m_org.
    // Set default name.
    if (m_name.empty() && m_featureTypes.empty())
      m_name[kDefaultLang] = PointToLineString(m_org);

    return true;
  }
  else if (GEOMETRY_TYPE_LINE == m_geometryType)
  {
    return m_geometry.HasLines();
  }

  return false;
}

// static
bool KmlParser::ParseColor(std::string const & value, uint32_t & color)
{
  auto const fromHex = FromHex(value);
  if (fromHex.size() != 4)
    return false;

  // Color positions in HEX – aabbggrr.
  color = ToRGBA(fromHex[3], fromHex[2], fromHex[1], fromHex[0]);
  return true;
}

bool KmlParser::GetColorForStyle(std::string_view styleUrl, uint32_t & color) const
{
  if (styleUrl.empty())
    return false;

  // Remove leading '#' symbol
  auto const it = m_styleUrl2Color.find(styleUrl.substr(1));
  if (it != m_styleUrl2Color.cend())
  {
    color = it->second;
    return true;
  }
  return false;
}

bool KmlParser::GetIconColorForStyle(std::string_view styleUrl, uint32_t & color) const
{
  if (styleUrl.empty())
    return false;

  // Remove leading '#' symbol
  auto const it = m_styleUrl2IconColor.find(styleUrl.substr(1));
  if (it != m_styleUrl2IconColor.cend())
  {
    color = it->second;
    return true;
  }
  return false;
}

double KmlParser::GetTrackWidthForStyle(std::string_view styleUrl) const
{
  if (styleUrl.empty())
    return kDefaultTrackWidth;

  // Remove leading '#' symbol
  auto const it = m_styleUrl2Width.find(styleUrl.substr(1));
  if (it != m_styleUrl2Width.cend())
    return it->second;

  return kDefaultTrackWidth;
}

void KmlParser::SaveSharedStyle(std::string const & id)
{
  if (!id.empty())
  {
    m_areaStyles[id] = m_areaStyle;
    m_styleUrl2Color[id] = m_color;
    m_styleUrl2IconColor[id] = m_iconColor;
    m_styleUrl2Width[id] = m_trackWidth;
  }
  // A shared style is used by reference only: it must not affect the following placemarks.
  m_color = 0;
  m_iconColor = 0;
  m_trackWidth = kDefaultTrackWidth;
}

bool KmlParser::Push(std::string movedTag, char const * const * attrs)
{
  // Tools which rewrite KML can give its namespaces other prefixes: <kml:Placemark>, <ns0:Placemark>.
  // A prefix bound to a known namespace is replaced with the one the parser matches. Other names stay
  // as written: Expat namespace processing would reject the undeclared gx: and mwm: of older files.
  size_t const namespacesCount = m_namespaces.size();
  for (; *attrs; attrs += 2)
  {
    std::string_view const attr = *attrs;
    if (attr.starts_with(kXmlnsPrefix))
      m_namespaces.push_back({std::string(attr.substr(kXmlnsPrefix.size())), GetKnownPrefix(attrs[1]), m_tags.size()});
  }
  if (auto const colon = movedTag.find(':'); colon != std::string::npos)
  {
    std::string_view const prefix(movedTag.data(), colon);
    auto const it = std::find_if(m_namespaces.rbegin(), m_namespaces.rend(),
                                 [prefix](NamespaceBinding const & ns) { return ns.m_prefix == prefix; });
    if (it != m_namespaces.rend() && it->m_knownPrefix)
      movedTag.replace(0, colon + 1, *it->m_knownPrefix);
  }

  // Collections are not supported: returning false makes XmlParser skip the whole subtree.
  if (movedTag == kCompilation)
  {
    m_namespaces.resize(namespacesCount);
    ++m_droppedCompilations;
    return false;
  }

  // AddAttr() sets the attributes of this element: an element without text must not pass its own to the next one.
  m_attrCode = StringUtf8Multilang::kUnsupportedLanguageCode;
  m_attrKey.clear();

  m_tags.emplace_back(std::move(movedTag));

  auto const & tag = m_tags.back();
  if (tag == kStyle)
  {
    m_styleId.clear();
    m_areaStyle = {};
  }
  else if (tag == kStyleMap)
  {
    m_mapStyleId.clear();
    m_styleUrlKey.clear();
  }
  else if (tag == kPair)
    m_styleUrlKey.clear();
  if (tag == "Polygon" && m_tags.size() > 1 && (GetTagFromEnd(1) == kPlacemark || GetTagFromEnd(1) == "MultiGeometry"))
  {
    if (m_polygon)
      m_invalidArea = true;
    m_polygon.emplace();
  }
  else if (tag == "LinearRing" && m_polygon && GetTagFromEnd(1) == "innerBoundaryIs" && GetTagFromEnd(2) == "Polygon")
    m_polygon->m_holes.emplace_back();

  if (IsProcessTrackTag())
  {
    // A point before the track in MultiGeometry stays a bookmark, like in ParseLineString().
    if (m_geometryType != GEOMETRY_TYPE_POINT)
      m_geometryType = GEOMETRY_TYPE_LINE;
    m_geometry.m_lines.emplace_back();
    m_geometry.m_timestamps.emplace_back();
    m_skippedTrackCoordinates.clear();
  }
  else if (IsProcessTrackTag(1))
  {
    if (IsCoord(tag))
      m_trackCoordinate.reset();
    else if (IsWhenTag(tag))
      m_geometry.m_timestamps.back().push_back(base::INVALID_TIME_STAMP);
  }
  return true;
}

void KmlParser::AddAttr(std::string attr, std::string value)
{
  strings::AsciiToLower(attr);

  if (IsValidAttribute(kStyle, value, attr))
    m_styleId = value;
  else if (IsValidAttribute(kStyleMap, value, attr))
    m_mapStyleId = value;

  if (attr == "code")
    m_attrCode = StringUtf8Multilang::GetLangIndex(value);
  else if (attr == "key")
    m_attrKey = value;
  // Read with the start tag: the author can have an id without a name.
  else if (attr == "id" && m_tags.size() > 2 && GetTagFromEnd(0) == "mwm:author" && GetTagFromEnd(1) == kExtendedData &&
           GetTagFromEnd(2) == kDocument)
    m_data.m_categoryData.m_authorId = value;
}

bool KmlParser::IsValidAttribute(std::string_view type, std::string const & value,
                                 std::string const & attrInLowerCase) const
{
  return (GetTagFromEnd(0) == type && !value.empty() && attrInLowerCase == "id");
}

std::string const & KmlParser::GetTagFromEnd(size_t n) const
{
  ASSERT_LESS(n, m_tags.size(), ());
  return m_tags[m_tags.size() - n - 1];
}

bool KmlParser::IsProcessTrackTag(size_t offset) const
{
  if (m_tags.size() < offset + 3 || !IsTrack(GetTagFromEnd(offset)))
    return false;
  auto const & parent = GetTagFromEnd(offset + 1);
  return parent == kPlacemark || (GetTagFromEnd(offset + 2) == kPlacemark &&
                                  (parent == "MultiGeometry" || parent == "MultiTrack" || parent == "gx:MultiTrack"));
}

void KmlParser::FinishTrackSection()
{
  auto & line = m_geometry.m_lines.back();
  if (line.size() < 2)
  {
    m_geometry.m_lines.pop_back();
    m_geometry.m_timestamps.pop_back();
    return;
  }

  auto & times = m_geometry.m_timestamps.back();
  size_t const coordinateCount = line.size() + m_skippedTrackCoordinates.size();
  if (!times.empty() && times.size() != coordinateCount)
  {
    LOG(LWARNING, ("KML track timestamp count does not match coordinates", GetDefaultStr(m_name)));
    times.clear();
  }
  else if (!times.empty() && !m_skippedTrackCoordinates.empty())
  {
    auto skipped = m_skippedTrackCoordinates.begin();
    size_t kept = 0;
    for (size_t i = 0; i < coordinateCount; ++i)
      if (skipped != m_skippedTrackCoordinates.end() && i == *skipped)
        ++skipped;
      else
        times[kept++] = times[i];
    times.resize(kept);
  }
}

void KmlParser::Pop(std::string_view)
{
  ASSERT(!m_tags.empty(), ());
  auto const & tag = m_tags.back();

  if (tag == kPlacemark)
  {
    if (!m_areaPolygons.empty())
    {
      if (!m_invalidArea && NormalizeAreaGeometry(m_areaPolygons))
      {
        AreaData area;
        area.m_name = m_name;
        area.m_description = m_description;
        area.m_visible = m_visible;
        area.m_timestamp = m_createdTimestamp;
        area.m_properties = m_properties;
        area.m_polygons = std::move(m_areaPolygons);
        area.m_isMultiPolygon = m_areaIsMultiPolygon;
        area.m_altitudeIsWgs84 = m_areaAltitudeIsWgs84;
        m_pendingAreaStyles.push_back({m_data.m_areasData.size(), m_areaStyleReference, m_inlineAreaStyle});
        m_data.m_areasData.push_back(std::move(area));
      }
      else
        LOG(LWARNING, ("Ignoring invalid KML polygon", m_name));
    }
    if (MakeValid())
    {
      if (GEOMETRY_TYPE_POINT == m_geometryType)
      {
        BookmarkData data;
        data.m_name = std::move(m_name);
        data.m_description = std::move(m_description);
        // The custom bookmark color is the IconStyle color, never the LineStyle color used for
        // tracks. Normalize enforces the invariant: forces a custom color opaque, and an unset
        // {None, 0} falls back to the default preset.
        data.m_color = NormalizeBookmarkColorData({m_predefinedColor, m_iconColor});
        data.m_icon = m_icon;
        data.m_viewportScale = m_viewportScale;
        data.m_createdTimestamp = m_createdTimestamp;
        data.m_modifiedTimestamp = m_modifiedTimestamp;
        data.m_point = m_org;
        data.m_featureTypes = std::move(m_featureTypes);
        data.m_customName = std::move(m_customName);
        data.m_boundTracks = std::move(m_boundTracks);
        data.m_visible = m_visible;
        data.m_nearestToponym = std::move(m_nearestToponym);
        data.m_minZoom = m_minZoom;
        data.m_properties = std::move(m_properties);

        // Here we set custom name from 'name' field for KML-files exported from 3rd-party services.
        if (data.m_name.size() == 1 && data.m_name.begin()->first == kDefaultLangCode && data.m_customName.empty() &&
            data.m_featureTypes.empty())
        {
          data.m_customName = data.m_name;
        }

        m_data.m_bookmarksData.push_back(std::move(data));

        // There is a track stored inside a bookmark
        if (m_geometry.HasLines())
        {
          BookmarkData const & bookmarkData = m_data.m_bookmarksData.back();
          TrackData trackData;
          trackData.m_localId = m_localId;
          trackData.m_name = bookmarkData.m_name;
          trackData.m_description = bookmarkData.m_description;
          trackData.m_layers = std::move(m_trackLayers);
          trackData.m_createdTimestamp = m_createdTimestamp;
          trackData.m_modifiedTimestamp = m_modifiedTimestamp;
          trackData.m_geometry = std::move(m_geometry);
          trackData.m_visible = m_visible;
          trackData.m_nearestToponyms = std::move(m_nearestToponyms);
          trackData.m_properties = bookmarkData.m_properties;
          trackData.m_stops = std::move(m_trackStops);
          trackData.m_routerType = std::move(m_trackRouterType);
          m_data.m_tracksData.push_back(std::move(trackData));
        }
      }
      else if (GEOMETRY_TYPE_LINE == m_geometryType)
      {
        TrackData data;
        data.m_localId = m_localId;
        data.m_name = std::move(m_name);
        data.m_description = std::move(m_description);
        data.m_layers = std::move(m_trackLayers);
        data.m_createdTimestamp = m_createdTimestamp;
        data.m_modifiedTimestamp = m_modifiedTimestamp;
        data.m_geometry = std::move(m_geometry);
        data.m_visible = m_visible;
        data.m_nearestToponyms = std::move(m_nearestToponyms);
        data.m_properties = std::move(m_properties);
        data.m_stops = std::move(m_trackStops);
        data.m_routerType = std::move(m_trackRouterType);
        m_data.m_tracksData.push_back(std::move(data));
      }
    }
    ResetPoint();
  }
  else if (tag == "Polygon" && m_polygon)
  {
    m_areaPolygons.push_back(std::move(*m_polygon));
    m_polygon.reset();
  }
  else if (tag == kStyle && m_tags.size() > 1)
  {
    auto const & parent = GetTagFromEnd(1);
    bool const isPairStyle = m_tags.size() > 3 && parent == kPair && GetTagFromEnd(2) == kStyleMap;
    bool const isNormalPairStyle = isPairStyle && m_styleUrlKey == "normal";
    // Document-level styles are shared. A StyleMap is used by its normal style, the highlight one is dropped.
    if (parent == kDocument)
      SaveSharedStyle(m_styleId);
    else if (isPairStyle && GetTagFromEnd(3) == kDocument)
      SaveSharedStyle(isNormalPairStyle ? m_mapStyleId : std::string());
    else if (parent == kPlacemark || (isNormalPairStyle && GetTagFromEnd(3) == kPlacemark))
      m_areaStyle.Apply(m_inlineAreaStyle);
    m_areaStyle = {};
  }
  else if ((tag == "LineStyle" && m_tags.size() > 2 && GetTagFromEnd(2) == kPlacemark) ||
           (tag == "mwm:additionalLineStyle" && m_tags.size() > 3 && GetTagFromEnd(3) == kPlacemark))
  {
    // Placemark LineStyle and additionalLineStyle elements contribute track layers.
    TrackLayer layer;
    layer.m_lineWidth = m_trackWidth;
    layer.m_color.m_rgba = GetVisibleTrackColor(m_color);
    // An inline LineStyle overrides the style referenced by styleUrl, it is not one more layer.
    if (m_isStyleUrlLayer && tag == "LineStyle")
      m_trackLayers.back() = layer;
    else
      m_trackLayers.push_back(layer);
    m_isStyleUrlLayer = false;

    m_trackWidth = kDefaultTrackWidth;
    m_color = 0;
  }
  else if (IsProcessTrackTag())
  {
    FinishTrackSection();
  }
  else if (IsCoord(tag) && IsProcessTrackTag(1))
  {
    // Each gx:coord consumes one source timestamp index.
    auto & line = m_geometry.m_lines.back();
    if (m_trackCoordinate)
      line.push_back(*m_trackCoordinate);
    else
      m_skippedTrackCoordinates.push_back(line.size() + m_skippedTrackCoordinates.size());
  }
  else if (tag == "mwm:stop" && m_tags.size() >= 4 && GetTagFromEnd(1) == "mwm:stops" &&
           GetTagFromEnd(2) == kExtendedData && GetTagFromEnd(3) == kPlacemark)
  {
    // A malformed stop (without a valid point) is skipped, the track itself is kept.
    if (m_currentTrackStopPoint)
      m_trackStops.push_back({*m_currentTrackStopPoint, std::move(m_currentTrackStopName)});
    m_currentTrackStopPoint.reset();
    m_currentTrackStopName.clear();
  }

  m_tags.pop_back();
  while (!m_namespaces.empty() && m_namespaces.back().m_depth == m_tags.size())
    m_namespaces.pop_back();
}

void KmlParser::CharData(std::string & value)
{
  strings::Trim(value);

  size_t const count = m_tags.size();
  if (count > 1 && !value.empty())
  {
    using namespace std;
    string const & currTag = m_tags[count - 1];
    string const & prevTag = m_tags[count - 2];
    string_view const ppTag = count > 2 ? m_tags[count - 3] : string_view{};
    string_view const pppTag = count > 3 ? m_tags[count - 4] : string_view{};
    string_view const ppppTag = count > 4 ? m_tags[count - 5] : string_view{};

    if (m_polygon)
    {
      if (currTag == kCoordinates && prevTag == "LinearRing")
      {
        if (ppTag == "outerBoundaryIs")
          ParseAreaRing(value, m_polygon->m_outer);
        else if (ppTag == "innerBoundaryIs" && !m_polygon->m_holes.empty())
          ParseAreaRing(value, m_polygon->m_holes.back());
        return;
      }
      if (prevTag == "Polygon")
      {
        if (currTag == "altitudeMode" || currTag == "gx:altitudeMode")
          m_polygon->m_altitudeMode = value;
        if (currTag == "extrude")
          m_polygon->m_extrude = value == "1" || value == "true";
        return;
      }
    }
    if (prevTag == "PolyStyle")
    {
      uint32_t color;
      if (currTag == "color" && ParseColor(value, color))
        m_areaStyle.m_fillColor = color;
      if (value == "0" || value == "false" || value == "1" || value == "true")
      {
        if (currTag == "fill")
          m_areaStyle.m_fill = value == "1" || value == "true";
        if (currTag == "outline")
          m_areaStyle.m_outline = value == "1" || value == "true";
      }
      return;
    }

    if (IsProcessTrackTag(1))
    {
      if (IsWhenTag(currTag))
        m_geometry.m_timestamps.back().back() = base::StringToTimestamp(value);
      else if (IsCoord(currTag))
      {
        m_trackCoordinate = ParsePointWithAltitude(value, " \n\r\t", true /* singleTuple */);
        if (!m_trackCoordinate)
          LOG(LWARNING, ("Can not parse KML track coordinates from", value));
      }
      return;
    }

    if (prevTag == kDocument)
    {
      if (currTag == "name")
        m_data.m_categoryData.m_name[kDefaultLang] = value;
      else if (currTag == "description")
        m_data.m_categoryData.m_description[kDefaultLang] = value;
      else if (currTag == "visibility")
        m_data.m_categoryData.m_visible = value != "0" && value != "false";
    }
    else if (prevTag == kExtendedData && ppTag == kDocument)
    {
      if (currTag == "mwm:author")
        m_data.m_categoryData.m_authorName = value;
      else if (currTag == "mwm:lastModified")
      {
        auto const ts = base::StringToTimestamp(value);
        if (ts != base::INVALID_TIME_STAMP)
          m_data.m_categoryData.m_lastModified = TimestampClock::from_time_t(ts);
      }
      else if (currTag == "mwm:accessRules")
      {
        // 'Private' is here for back-compatibility.
        if (value == "Private" || value == "Local")
          m_data.m_categoryData.m_accessRules = AccessRules::Local;
        else if (value == "DirectLink")
          m_data.m_categoryData.m_accessRules = AccessRules::DirectLink;
        else if (value == "P2P")
          m_data.m_categoryData.m_accessRules = AccessRules::P2P;
        else if (value == "Paid")
          m_data.m_categoryData.m_accessRules = AccessRules::Paid;
        else if (value == "Public")
          m_data.m_categoryData.m_accessRules = AccessRules::Public;
        else if (value == "AuthorOnly")
          m_data.m_categoryData.m_accessRules = AccessRules::AuthorOnly;
      }
      else if (currTag == "mwm:imageUrl")
      {
        m_data.m_categoryData.m_imageUrl = value;
      }
      else if (currTag == "mwm:rating")
      {
        if (!strings::to_double(value, m_data.m_categoryData.m_rating))
          m_data.m_categoryData.m_rating = 0.0;
      }
      else if (currTag == "mwm:reviewsNumber")
      {
        if (!strings::to_uint(value, m_data.m_categoryData.m_reviewsNumber))
          m_data.m_categoryData.m_reviewsNumber = 0;
      }
    }
    else if (pppTag == kDocument && ppTag == kExtendedData && currTag == "mwm:lang")
    {
      if (prevTag == "mwm:name" && m_attrCode >= 0)
        m_data.m_categoryData.m_name[m_attrCode] = value;
      else if (prevTag == "mwm:description" && m_attrCode >= 0)
        m_data.m_categoryData.m_description[m_attrCode] = value;
      else if (prevTag == "mwm:annotation" && m_attrCode >= 0)
        m_data.m_categoryData.m_annotation[m_attrCode] = value;
    }
    else if (pppTag == kDocument && ppTag == kExtendedData && currTag == "mwm:value")
    {
      if (prevTag == "mwm:tags")
      {
        m_data.m_categoryData.m_tags.push_back(value);
      }
      else if (prevTag == "mwm:toponyms")
      {
        m_data.m_categoryData.m_toponyms.push_back(value);
      }
      else if (prevTag == "mwm:languageCodes")
      {
        auto const lang = StringUtf8Multilang::GetLangIndex(value);
        if (lang != StringUtf8Multilang::kUnsupportedLanguageCode)
          m_data.m_categoryData.m_languageCodes.push_back(lang);
      }
      else if (prevTag == "mwm:properties" && !m_attrKey.empty())
        m_data.m_categoryData.m_properties[m_attrKey] = value;
    }
    else if (prevTag == kPlacemark)
    {
      if (currTag == "name")
      {
        // We always prefer extended data. There is the following logic of "name" data usage:
        // 1. We have read extended data.
        //   1.1. There is "default" language in extended data (m_name is not empty).
        //        The condition protects us from name rewriting.
        //   1.2. There is no "default" language in extended data. Data from "name" are merged
        //        with extended data. It helps us in the case when we did not save "default"
        //        language in extended data.
        // 2. We have NOT read extended data yet (or at all). In this case m_name must be empty.
        // If extended data will be read, it can rewrite "default" language, since we prefer extended data.
        //
        // Plain KML elements are interoperability projections and carry no provenance that lets the
        // parser distinguish a projected value from an explicit default. A round trip therefore
        // retains the projected value as default while preserving translations from ExtendedData.
        if (m_name.find(kDefaultLang) == m_name.end())
          m_name[kDefaultLang] = value;
      }
      else if (currTag == "visibility")
      {
        // Placemark visibility is retained independently of category visibility for all saved geometry kinds.
        m_visible = value != "0" && value != "false";
      }
      else if (currTag == kStyleUrl)
      {
        m_areaStyleReference = value;
        // Bookmark draw style. Resolve a StyleMap alias to its target style first, so a StyleMap
        // that points at a preset (#placemark-red) is still classified as that preset.
        std::string effectiveStyle = value;
        m_predefinedColor = ExtractPlacemarkPredefinedColor(effectiveStyle);
        if (m_predefinedColor == PredefinedColor::None)
        {
          auto const it = m_mapStyle2Style.find(value.substr(1));
          if (it != m_mapStyle2Style.end() && !it->second.empty())
          {
            effectiveStyle = it->second;
            m_predefinedColor = ExtractPlacemarkPredefinedColor(effectiveStyle);
          }
        }

        // Here we support old-style hotel placemarks.
        if (effectiveStyle == "#placemark-hotel")
        {
          m_predefinedColor = PredefinedColor::Blue;
          m_icon = BookmarkIcon::Hotel;
        }

        // Only a non-preset style carries an explicit custom bookmark color in its IconStyle; for a
        // preset we ignore the style color (presets now also emit <color> for 3rd-party fidelity).
        if (m_predefinedColor == PredefinedColor::None)
          GetIconColorForStyle(effectiveStyle, m_iconColor);

        // Track draw style (line color and width) of the same resolved style, independently of the
        // icon color above. An inline LineStyle starts from these values.
        GetColorForStyle(effectiveStyle, m_color);
        m_trackWidth = GetTrackWidthForStyle(effectiveStyle);
        TrackLayer layer;
        layer.m_lineWidth = m_trackWidth;
        layer.m_color.m_predefinedColor = PredefinedColor::None;
        layer.m_color.m_rgba = GetVisibleTrackColor(m_color);
        m_trackLayers.push_back(std::move(layer));
        m_isStyleUrlLayer = true;
      }
      else if (currTag == "description")
      {
        m_description[kDefaultLang] = value;
      }
    }
    else if (prevTag == "LineStyle" || prevTag == "mwm:additionalLineStyle")
    {
      if (currTag == "color")
      {
        if (ParseColor(value, m_color) && prevTag == "LineStyle")
          m_areaStyle.m_outlineColor = m_color;
      }
      else if (currTag == "width")
      {
        double val;
        if (strings::to_double(value, val))
        {
          m_trackWidth = val;
          if (prevTag == "LineStyle" && val >= 0)
            m_areaStyle.m_outlineWidth = std::min(val, kMaxLineWidth);
        }
      }
    }
    else if (prevTag == "IconStyle")
    {
      // Both document-level (<Style id><IconStyle><color>) and inline placemark IconStyle colors
      // land here: doc-level is stored into m_styleUrl2IconColor on Pop(kStyle); an inline color
      // stays on m_iconColor and is consumed when the placemark is popped.
      if (currTag == "color")
        ParseColor(value, m_iconColor);
    }
    else if (ppTag == kStyleMap && prevTag == kPair && currTag == kStyleUrl && m_styleUrlKey == "normal")
    {
      if (pppTag == kPlacemark)
        m_areaStyleReference = value;
      else if (!m_mapStyleId.empty())
        m_mapStyle2Style[m_mapStyleId] = value;
    }
    else if (ppTag == kStyleMap && prevTag == kPair && currTag == "key")
    {
      m_styleUrlKey = value;
    }
    else if (ppTag == kPlacemark)
    {
      if (prevTag == "Point")
      {
        if (currTag == kCoordinates)
          SetOrigin(value);
      }
      else if (prevTag == "LineString")
      {
        if (currTag == kCoordinates)
          ParseLineString(value);
      }
      else if (prevTag == kExtendedData)
      {
        if (currTag == "mwm:multiPolygon")
          m_areaIsMultiPolygon = value == "1";
        else if (currTag == "mwm:altitudeIsWgs84")
          m_areaAltitudeIsWgs84 = value == "1";
        else if (currTag == "mwm:scale")
        {
          double scale;
          if (!strings::to_double(value, scale))
            scale = 0.0;
          m_viewportScale = static_cast<uint8_t>(scale);
        }
        else if (currTag == "mwm:localId")
        {
          uint32_t localId;
          if (!strings::to_uint(value, localId))
            localId = 0;
          m_localId = static_cast<LocalId>(localId);
        }
        else if (currTag == "mwm:icon")
        {
          m_icon = GetIcon(value);
        }
        else if (currTag == "mwm:nearestToponym")
        {
          m_nearestToponym = value;
        }
        else if (currTag == "mwm:minZoom")
        {
          if (!strings::to_int(value, m_minZoom) || m_minZoom < 1)
            m_minZoom = 1;
          else if (m_minZoom > 19)
            m_minZoom = 19;
        }
        else if (currTag == "mwm:routerType")
        {
          m_trackRouterType = value;
        }
        else if (currTag == "om:modified")
        {
          auto const ts = base::StringToTimestamp(value);
          if (ts != base::INVALID_TIME_STAMP)
            m_modifiedTimestamp = TimestampClock::from_time_t(ts);
        }
      }
      else if (prevTag == "TimeStamp")
      {
        if (IsWhenTag(currTag))
        {
          auto const ts = base::StringToTimestamp(value);
          if (ts != base::INVALID_TIME_STAMP)
            m_createdTimestamp = TimestampClock::from_time_t(ts);
        }
      }
      else if (currTag == kStyleUrl)
      {
        GetColorForStyle(value, m_color);
      }
    }
    else if (ppTag == "MultiGeometry")
    {
      if (prevTag == "Point")
      {
        if (currTag == kCoordinates)
          SetOrigin(value);
      }
      else if (prevTag == "LineString")
      {
        if (currTag == kCoordinates)
          ParseLineString(value);
      }
    }
    else if (pppTag == kPlacemark)
    {
      if (ppTag == kExtendedData)
      {
        if (currTag == "mwm:lang")
        {
          if (prevTag == "mwm:name" && m_attrCode >= 0)
            m_name[m_attrCode] = value;
          else if (prevTag == "mwm:description" && m_attrCode >= 0)
            m_description[m_attrCode] = value;
          else if (prevTag == "mwm:customName" && m_attrCode >= 0)
            m_customName[m_attrCode] = value;
        }
        else if (currTag == "mwm:value")
        {
          uint32_t i;
          if (prevTag == "mwm:featureTypes")
          {
            auto const & cl = classif();
            auto const type = cl.GetTypeByReadableObjectName(value);
            if (type != Classificator::INVALID_TYPE && type != cl.GetStubType())
              m_featureTypes.push_back(type);
          }
          else if (prevTag == "mwm:boundTracks" && strings::to_uint(value, i))
          {
            m_boundTracks.push_back(static_cast<LocalId>(i));
          }
          else if (prevTag == "mwm:nearestToponyms")
          {
            m_nearestToponyms.push_back(value);
          }
          else if (prevTag == "mwm:properties" && !m_attrKey.empty())
            m_properties[m_attrKey] = value;
        }
      }
    }
    else if (ppppTag == kPlacemark && pppTag == kExtendedData && ppTag == "mwm:stops" && prevTag == "mwm:stop")
    {
      if (currTag == "mwm:point")
      {
        m2::PointD pt;
        if (ParsePoint(value, ", \n\r\t", pt))
          m_currentTrackStopPoint = pt;
      }
      else if (currTag == "mwm:name")
      {
        m_currentTrackStopName = value;
      }
    }
  }
}

DeserializerKml::DeserializerKml(FileData & fileData) : m_fileData(fileData)
{
  m_fileData = {};
}
}  // namespace kml

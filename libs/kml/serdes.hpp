#pragma once

#include "kml/serdes_common.hpp"
#include "kml/types.hpp"

#include "coding/parse_xml.hpp"
#include "coding/reader.hpp"
#include "coding/writer.hpp"

#include "geometry/point2d.hpp"

#include "base/exception.hpp"

#include <optional>
#include <string>

namespace kml
{
class KmlWriter
{
public:
  DECLARE_EXCEPTION(WriteKmlException, RootException);

  explicit KmlWriter(Writer & writer) : m_writer(writer) {}

  void Write(FileData const & fileData);

private:
  Writer & m_writer;
};

class SerializerKml
{
public:
  DECLARE_EXCEPTION(SerializeException, RootException);

  explicit SerializerKml(FileData const & fileData) : m_fileData(fileData) {}

  template <typename Sink>
  void Serialize(Sink & sink)
  {
    KmlWriter kmlWriter(sink);
    kmlWriter.Write(m_fileData);
  }

private:
  FileData const & m_fileData;
};

class KmlParser
{
public:
  explicit KmlParser(FileData & data);

  /// @name Parser callback functions.
  /// @{
  bool Push(std::string name, char const * const * attrs);
  void AddAttr(std::string attr, std::string value);
  void Pop(std::string_view);
  void CharData(std::string & value);
  /// @}

  bool IsValidAttribute(std::string_view type, std::string const & value, std::string const & attrInLowerCase) const;

  size_t GetDroppedCompilationsCount() const { return m_droppedCompilations; }
  void ResolveAreaStyles();

private:
  std::string const & GetTagFromEnd(size_t n) const;
  bool IsProcessTrackTag(size_t offset = 0) const;
  void FinishTrackSection();

  enum GeometryType
  {
    GEOMETRY_TYPE_UNKNOWN,
    GEOMETRY_TYPE_POINT,
    GEOMETRY_TYPE_LINE
  };

  void ResetPoint();
  void SetOrigin(std::string const & s);
  void ParseLineString(std::string const & s);

  bool MakeValid();
  static bool ParseColor(std::string const & value, uint32_t & color);
  bool GetColorForStyle(std::string_view styleUrl, uint32_t & color) const;
  // Icon color is kept separate from line color so a <Style> with both IconStyle and LineStyle does
  // not leak a bookmark color into a track or vice versa.
  bool GetIconColorForStyle(std::string_view styleUrl, uint32_t & color) const;
  double GetTrackWidthForStyle(std::string_view styleUrl) const;
  // Keeps the current document-level style under the id (if any) and resets the style state.
  void SaveSharedStyle(std::string const & id);

  struct AreaStylePatch
  {
    std::optional<uint32_t> m_fillColor;
    std::optional<uint32_t> m_outlineColor;
    std::optional<double> m_outlineWidth;
    std::optional<bool> m_fill;
    std::optional<bool> m_outline;
    template <typename Style>
    void Apply(Style & style) const
    {
      if (m_fillColor)
        style.m_fillColor = *m_fillColor;
      if (m_outlineColor)
        style.m_outlineColor = *m_outlineColor;
      if (m_outlineWidth)
        style.m_outlineWidth = *m_outlineWidth;
      if (m_fill)
        style.m_fill = *m_fill;
      if (m_outline)
        style.m_outline = *m_outline;
    }
  };
  struct PendingAreaStyle
  {
    size_t m_areaIndex;
    std::string m_reference;
    AreaStylePatch m_inline;
  };
  void ParseAreaRing(std::string_view value, AreaRing & ring);

  std::optional<AreaPolygon> m_polygon;
  std::vector<AreaPolygon> m_areaPolygons;
  bool m_invalidArea = false;
  bool m_areaIsMultiPolygon = false;
  bool m_areaAltitudeIsWgs84 = false;
  // A shared style or highlight must not replace accumulated placemark overrides.
  AreaStylePatch m_areaStyle;
  AreaStylePatch m_inlineAreaStyle;
  std::string m_areaStyleReference;
  std::map<std::string, AreaStylePatch, std::less<>> m_areaStyles;
  std::vector<PendingAreaStyle> m_pendingAreaStyles;

  FileData & m_data;

  std::vector<std::string> m_tags;
  // Namespace declarations in scope, see Push().
  struct NamespaceBinding
  {
    std::string m_prefix;
    // The prefix the parser matches for the namespace, if the namespace is known.
    std::optional<std::string_view> m_knownPrefix;
    // Index in m_tags of the declaring element.
    size_t m_depth;
  };
  std::vector<NamespaceBinding> m_namespaces;
  GeometryType m_geometryType;

  MultiGeometry m_geometry;
  std::optional<geometry::PointWithAltitude> m_trackCoordinate;
  std::vector<size_t> m_skippedTrackCoordinates;

  uint32_t m_color;      // current LineStyle color (tracks)
  uint32_t m_iconColor;  // current IconStyle color (custom bookmark color)

  std::string m_styleId;
  std::string m_mapStyleId;
  std::string m_styleUrlKey;
  std::map<std::string, uint32_t, std::less<>> m_styleUrl2Color;
  std::map<std::string, uint32_t, std::less<>> m_styleUrl2IconColor;
  std::map<std::string, double, std::less<>> m_styleUrl2Width;
  std::map<std::string, std::string, std::less<>> m_mapStyle2Style;

  int8_t m_attrCode;
  std::string m_attrKey;

  LocalizableString m_name;
  LocalizableString m_description;
  PredefinedColor m_predefinedColor;
  Timestamp m_createdTimestamp;
  Timestamp m_modifiedTimestamp;
  m2::PointD m_org;
  uint8_t m_viewportScale;
  ClassifierTypes m_featureTypes;
  LocalizableString m_customName;
  std::vector<LocalId> m_boundTracks;
  LocalId m_localId;
  BookmarkIcon m_icon;
  std::vector<TrackLayer> m_trackLayers;
  // The last layer is the style referenced by styleUrl.
  bool m_isStyleUrlLayer = false;
  bool m_visible;
  std::string m_nearestToponym;
  std::vector<std::string> m_nearestToponyms;
  int m_minZoom = 1;
  kml::Properties m_properties;
  double m_trackWidth;
  // Collections are not supported, see Push(). Counted here to log them once instead of per element.
  size_t m_droppedCompilations = 0;
  std::vector<TrackStopData> m_trackStops;
  // <mwm:stop> being parsed; the point stays unset until it parses successfully (see CharData).
  std::optional<m2::PointD> m_currentTrackStopPoint;
  std::string m_currentTrackStopName;
  std::string m_trackRouterType;
};

class DeserializerKml
{
public:
  DECLARE_EXCEPTION(DeserializeException, RootException);

  explicit DeserializerKml(FileData & fileData);

  template <typename ReaderType>
  void Deserialize(ReaderType const & reader)
  {
    NonOwningReaderSource src(reader);
    KmlParser parser(m_fileData);
    if (!ParseXML(src, parser, true))
    {
      // Print corrupted KML file for debug and restore purposes.
      std::string kmlText;
      reader.ReadAsString(kmlText);
      if (!kmlText.empty() && kmlText[0] == '<')
        LOG(LWARNING, (kmlText));
      MYTHROW(DeserializeException, ("Could not parse KML."));
    }

    parser.ResolveAreaStyles();
    if (auto const count = parser.GetDroppedCompilationsCount(); count > 0)
      LOG(LWARNING, ("Ignored", count, "unsupported collections in a KML file"));
  }

private:
  FileData & m_fileData;
};
}  // namespace kml

#include "generator/cycling_junctions.hpp"

#include "generator/feature_builder.hpp"
#include "generator/final_processor_utils.hpp"
#include "generator/osm_element.hpp"

#include "coding/file_reader.hpp"
#include "coding/internal/file_data.hpp"
#include "coding/read_write_utils.hpp"

#include "indexer/classificator.hpp"
#include "platform/platform.hpp"

#include "base/file_name_utils.hpp"
#include "base/geo_object_id.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <set>
#include <unordered_set>

namespace generator
{
namespace cycling_junctions_detail
{
enum class RecordKind : uint8_t
{
  BlockedNode,
  Road,
  Connector,
  Crossing
};
struct Record
{
  std::string m_country;
  RecordKind m_kind = RecordKind::Road;
  CyclingWay m_way;
};

bool Accessible(OsmElement const & element)
{
  auto const bicycle = element.GetTag("bicycle");
  if (bicycle == "no" || bicycle == "private" || bicycle == "dismount" || bicycle == "use_sidepath")
    return false;
  auto const access = element.GetTag("access");
  return (access != "no" && access != "private") || bicycle == "yes" || bicycle == "designated" ||
         bicycle == "official" || bicycle == "permissive";
}

bool Dedicated(OsmElement const & element)
{
  auto const highway = element.GetTag("highway");
  auto const bicycle = element.GetTag("bicycle");
  return highway == "cycleway" ||
         ((highway == "path" || highway == "footway") && (bicycle == "designated" || bicycle == "official"));
}

template <typename Sink>
void WriteRecord(Sink & sink, Record const & record)
{
  rw::Write(sink, record.m_country);
  WriteToSink(sink, record.m_kind);
  auto const & way = record.m_way;
  WriteToSink(sink, way.m_id);
  rw::Write(sink, way.m_layer);
  rw::Write(sink, way.m_level);
  rw::Write(sink, way.m_sides);
  WriteToSink(sink, uint8_t(way.m_reversed));
  WriteToSink(sink, static_cast<uint32_t>(way.m_nodes.size()));
  for (auto const & node : way.m_nodes)
  {
    WriteToSink(sink, node.m_id);
    WriteToSink(sink, std::bit_cast<uint64_t>(node.m_point.x));
    WriteToSink(sink, std::bit_cast<uint64_t>(node.m_point.y));
  }
}

template <typename Source>
Record ReadRecord(Source & source)
{
  Record record;
  rw::Read(source, record.m_country);
  record.m_kind = static_cast<RecordKind>(ReadPrimitiveFromSource<uint8_t>(source));
  CHECK_LESS_OR_EQUAL(static_cast<uint8_t>(record.m_kind), static_cast<uint8_t>(RecordKind::Crossing), ());
  auto & way = record.m_way;
  way.m_isCrossing = record.m_kind == RecordKind::Crossing;
  way.m_id = ReadPrimitiveFromSource<uint64_t>(source);
  rw::Read(source, way.m_layer);
  rw::Read(source, way.m_level);
  rw::Read(source, way.m_sides);
  way.m_reversed = ReadPrimitiveFromSource<uint8_t>(source) != 0;
  auto const count = ReadPrimitiveFromSource<uint32_t>(source);
  CHECK_LESS_OR_EQUAL(count, source.Size() / 24, ());
  way.m_nodes.reserve(count);
  for (uint32_t i = 0; i < count; ++i)
  {
    auto const id = ReadPrimitiveFromSource<uint64_t>(source);
    double const x = std::bit_cast<double>(ReadPrimitiveFromSource<uint64_t>(source));
    double const y = std::bit_cast<double>(ReadPrimitiveFromSource<uint64_t>(source));
    way.m_nodes.push_back({id, {x, y}});
  }
  return record;
}

std::string Grade(OsmElement const & element, char const * key)
{
  auto value = element.GetTag(key);
  return value.empty() ? "0" : value;
}

struct Incident
{
  CyclingWay const * m_way;
  m2::PointD m_point;
};

template <typename Nodes>
auto IndexApproaches(std::vector<CyclingWay> const & connectors, Nodes const & wanted)
{
  std::map<uint64_t, std::vector<Incident>> incidents;
  for (auto const & connector : connectors)
    for (size_t i = 0; i < connector.m_nodes.size(); ++i)
    {
      auto const id = connector.m_nodes[i].m_id;
      if (!wanted.contains(id))
        continue;
      if (i > 0)
        incidents[id].push_back({&connector, connector.m_nodes[i - 1].m_point});
      if (i + 1 < connector.m_nodes.size())
        incidents[id].push_back({&connector, connector.m_nodes[i + 1].m_point});
    }
  return incidents;
}

int ApproachSide(CyclingWay const & road, size_t i, CyclingWay const & connector, m2::PointD const & approach)
{
  if (connector.m_id == road.m_id || connector.m_layer != road.m_layer || connector.m_level != road.m_level)
    return 0;
  auto const tangent =
      road.m_nodes[std::min(i + 1, road.m_nodes.size() - 1)].m_point - road.m_nodes[i == 0 ? 0 : i - 1].m_point;
  auto const ray = approach - road.m_nodes[i].m_point;
  double const norm = tangent.Length() * ray.Length();
  double const cross = CrossProduct(tangent, ray);
  if (norm == 0 || std::abs(cross) < 0.15 * norm)
    return 0;
  return (cross > 0) != road.m_reversed ? -1 : 1;
}

bool HasOppositeApproach(CyclingWay const & road, size_t i, std::vector<Incident> const & incidents, int side)
{
  // Two ways ending at the same road node can be the two halves of one crossing.
  return std::any_of(incidents.begin(), incidents.end(), [&](auto const & incident)
  { return ApproachSide(road, i, *incident.m_way, incident.m_point) == -side; });
}
}  // namespace cycling_junctions_detail

std::map<uint64_t, cycling::Sides> FindCyclingJunctions(std::vector<CyclingWay> const & roads,
                                                        std::vector<CyclingWay> const & connectors,
                                                        std::function<bool(uint64_t)> const & blocked)
{
  using namespace cycling_junctions_detail;
  std::unordered_set<uint64_t> wanted;
  for (auto const & road : roads)
    for (auto const & node : road.m_nodes)
      wanted.insert(node.m_id);
  auto const incidents = IndexApproaches(connectors, wanted);
  std::map<uint64_t, cycling::Sides> result;
  std::set<uint64_t> conflictingRoads;
  for (auto const & road : roads)
  {
    auto sides = cycling::Decode(road.m_sides);
    if (!sides || road.m_nodes.size() < 2)
      continue;
    sides->m_left.m_junctions.clear();
    sides->m_right.m_junctions.clear();
    sides->m_left.m_approaches.clear();
    sides->m_right.m_approaches.clear();
    std::map<std::pair<int, uint64_t>, size_t> seen;
    for (size_t i = 0; i < road.m_nodes.size(); ++i)
    {
      auto const & node = road.m_nodes[i];
      auto const found = incidents.find(node.m_id);
      if (found == incidents.end() || blocked(node.m_id))
        continue;
      for (auto const & incident : found->second)
      {
        if (incident.m_way->m_isCrossing)
          continue;
        int const sign = ApproachSide(road, i, *incident.m_way, incident.m_point);
        if (sign == 0 || HasOppositeApproach(road, i, found->second, sign))
          continue;
        auto & side = sign < 0 ? sides->m_left : sides->m_right;
        if (side.m_kind != cycling::Kind::Track && side.m_kind != cycling::Kind::Lane)
          continue;
        auto const key = std::make_pair(sign, node.m_id);
        auto entry = seen.find(key);
        if (entry == seen.end())
        {
          if (side.m_junctions.size() == cycling::kMaxJunctionsPerSide)
            continue;
          entry = seen.emplace(key, side.m_junctions.size()).first;
          side.m_junctions.push_back(node.m_point);
          side.m_approaches.emplace_back();
        }
        auto & approaches = side.m_approaches[entry->second];
        // One excess entry marks unknown geometry on encoding, without unbounded growth.
        if (approaches.size() <= cycling::kMaxApproachesPerJunction &&
            std::find(approaches.begin(), approaches.end(), incident.m_point) == approaches.end())
          approaches.push_back(incident.m_point);
      }
    }
    for (auto * side : {&sides->m_left, &sides->m_right})
      for (auto & approaches : side->m_approaches)
      {
        std::sort(approaches.begin(), approaches.end(),
                  [](auto const & a, auto const & b) { return a.x == b.x ? a.y < b.y : a.x < b.x; });
        approaches.erase(std::unique(approaches.begin(), approaches.end()), approaches.end());
      }
    auto [entry, inserted] = result.try_emplace(road.m_id, std::move(*sides));
    if (!inserted && cycling::Encode(entry->second) != cycling::Encode(*sides))
      conflictingRoads.insert(road.m_id);
  }
  for (auto id : conflictingRoads)
    result.erase(id);
  return result;
}

std::map<uint64_t, std::vector<cycling::ConnectorContact>> FindCyclingConnectorContacts(
    std::vector<CyclingWay> const & roads, std::vector<CyclingWay> const & connectors,
    std::map<uint64_t, uint32_t> const & roadTypes, std::function<bool(uint64_t)> const & blocked)
{
  using namespace cycling_junctions_detail;
  std::map<uint64_t, std::vector<std::pair<CyclingWay const *, size_t>>> nodes;
  {
    std::unordered_set<uint64_t> endpoints;
    for (auto const & connector : connectors)
      if (!connector.m_isCrossing && connector.m_nodes.size() >= 2)
      {
        endpoints.insert(connector.m_nodes.front().m_id);
        endpoints.insert(connector.m_nodes.back().m_id);
      }
    for (auto const & road : roads)
      if (road.m_nodes.size() >= 2 && roadTypes.contains(road.m_id))
        for (size_t i = 0; i < road.m_nodes.size(); ++i)
          if (endpoints.contains(road.m_nodes[i].m_id))
            nodes[road.m_nodes[i].m_id].emplace_back(&road, i);
  }
  // Interior and crossing incidents at these endpoints still veto an unsafe join.
  auto const incidents = IndexApproaches(connectors, nodes);
  std::map<uint64_t, std::vector<cycling::ConnectorContact>> result;
  std::set<uint64_t> overflow;
  for (auto const & connector : connectors)
  {
    if (connector.m_isCrossing || connector.m_nodes.size() < 2)
      continue;
    for (size_t end : {size_t{0}, connector.m_nodes.size() - 1})
    {
      auto const & node = connector.m_nodes[end];
      auto const found = nodes.find(node.m_id);
      if (found == nodes.end() || blocked(node.m_id))
        continue;
      auto const & approach = connector.m_nodes[end == 0 ? 1 : end - 1].m_point;
      for (auto const & [road, i] : found->second)
      {
        int const sign = ApproachSide(*road, i, connector, approach);
        if (sign == 0 || HasOppositeApproach(*road, i, incidents.at(node.m_id), sign))
          continue;
        auto const sides = cycling::Decode(road->m_sides);
        if (!sides)
          continue;
        auto const kind = sign < 0 ? sides->m_left.m_kind : sides->m_right.m_kind;
        if (kind != cycling::Kind::Track && kind != cycling::Kind::Lane)
          continue;
        cycling::ConnectorContact contact;
        contact.m_junction = node.m_point;
        contact.m_roadType = roadTypes.at(road->m_id);
        contact.m_kind = kind;
        contact.m_side = sign;
        // Two neighbors on each side preserve the renderer's endpoint miters.
        for (size_t j = i > 1 ? i - 2 : 0; j < std::min(i + 3, road->m_nodes.size()); ++j)
          contact.m_roadPath.push_back(road->m_nodes[j].m_point);
        if (road->m_reversed)
          std::reverse(contact.m_roadPath.begin(), contact.m_roadPath.end());
        if (!overflow.contains(connector.m_id))
          result[connector.m_id].push_back(std::move(contact));
      }
    }
    auto & contacts = result[connector.m_id];
    auto const key = [](auto const & contact)
    {
      cycling::Sides data;
      data.m_contacts.push_back(contact);
      return cycling::Encode(data);
    };
    std::sort(contacts.begin(), contacts.end(), [&](auto const & a, auto const & b) { return key(a) < key(b); });
    contacts.erase(
        std::unique(contacts.begin(), contacts.end(), [&](auto const & a, auto const & b) { return key(a) == key(b); }),
        contacts.end());
    if (contacts.size() > cycling::kMaxConnectorContacts)
    {
      contacts.clear();
      overflow.insert(connector.m_id);
    }
  }
  return result;
}

CyclingJunctionCollector::CyclingJunctionCollector(std::string const & filename, AffiliationInterfacePtr affiliation)
  : CollectorInterface(filename)
  , m_affiliation(std::move(affiliation))
  , m_writer(std::make_unique<FileWriter>(GetTmpFilename()))
{}

std::shared_ptr<CollectorInterface> CyclingJunctionCollector::Clone(IDRInterfacePtr const &) const
{
  return std::make_shared<CyclingJunctionCollector>(GetFilename(), m_affiliation);
}

void CyclingJunctionCollector::Collect(OsmElement const & element)
{
  if (!element.IsNode())
    return;
  if (!cycling_junctions_detail::Accessible(element) ||
      element.GetTag("highway") == "crossing" ||
      std::any_of(element.m_tags.begin(), element.m_tags.end(),
                  [](auto const & tag) { return tag.m_key == "barrier"; }))
  {
    cycling_junctions_detail::Record record;
    record.m_kind = cycling_junctions_detail::RecordKind::BlockedNode;
    record.m_way.m_id = element.m_id;
    cycling_junctions_detail::WriteRecord(*m_writer, record);
  }
}

void CyclingJunctionCollector::CollectFeature(feature::FeatureBuilder const & fb, OsmElement const & element)
{
  if (!element.IsWay() || !fb.IsLine() || !cycling_junctions_detail::Accessible(element) ||
      element.GetTag("area") == "yes")
    return;
  auto const highway = element.GetTag("highway");
  if (highway.empty() || highway == "construction" || highway == "proposed")
    return;
  // Keep a crossing as topology evidence, but never move its own endpoint.
  bool const isCrossing = element.GetTag("cycleway") == "crossing" || element.GetTag("footway") == "crossing" ||
                          element.GetTag("path") == "crossing";
  cycling_junctions_detail::Record record;
  using cycling_junctions_detail::RecordKind;
  if (isCrossing)
    record.m_kind = RecordKind::Crossing;
  else if (cycling_junctions_detail::Dedicated(element))
    record.m_kind = RecordKind::Connector;
  else
    record.m_kind = RecordKind::Road;
  // Match the tested junction opt-in boundary. Modifier-only side facilities
  // keep their side rendering, but do not acquire new inferred tapers here.
  if (record.m_kind == cycling_junctions_detail::RecordKind::Road && !element.HasTag("cycleway:left") &&
      !element.HasTag("cycleway:right") && !element.HasTag("cycleway:both"))
    return;
  auto & way = record.m_way;
  way.m_sides = fb.GetParams().GetCyclingInfrastructure();
  if (record.m_kind == cycling_junctions_detail::RecordKind::Road && way.m_sides.empty())
    return;
  auto points = fb.GetOuterGeometry();
  way.m_reversed = fb.GetParams().GetReversedGeometry();
  if (way.m_reversed)
    std::reverse(points.begin(), points.end());
  if (points.size() != element.m_nodes.size())
    return;
  way.m_id = element.m_id;
  way.m_layer = cycling_junctions_detail::Grade(element, "layer");
  way.m_level = cycling_junctions_detail::Grade(element, "level");
  if (way.m_layer.size() > 64 || way.m_level.size() > 64)
    return;
  for (size_t i = 0; i < points.size(); ++i)
    way.m_nodes.push_back({element.m_nodes[i], points[i]});
  for (auto const & country : m_affiliation->GetAffiliations(fb))
  {
    record.m_country = country;
    cycling_junctions_detail::WriteRecord(*m_writer, record);
  }
}

void CyclingJunctionCollector::Finish()
{
  m_writer.reset();
}

void CyclingJunctionCollector::MergeInto(CyclingJunctionCollector & other) const
{
  CHECK(!m_writer && !other.m_writer, ("Finish() must precede merging"));
  base::AppendFileToFile(GetTmpFilename(), other.GetTmpFilename());
}

void CyclingJunctionCollector::Save()
{
  CHECK(!m_writer, ("Finish() must precede saving"));
  auto const directory = GetFilename() + ".regions";
  CHECK(Platform::MkDirChecked(directory), (directory));
  std::map<std::string, std::unique_ptr<FileWriter>> writers;
  std::set<std::string> countries;
  std::vector<uint64_t> blocked;
  FileReader input(GetTmpFilename());
  ReaderSource source(input);
  while (source.Size() != 0)
  {
    auto record = cycling_junctions_detail::ReadRecord(source);
    if (record.m_kind == cycling_junctions_detail::RecordKind::BlockedNode)
    {
      blocked.push_back(record.m_way.m_id);
      continue;
    }
    if (writers.size() >= 64 && !writers.contains(record.m_country))
      writers.clear();
    auto & writer = writers[record.m_country];
    if (!writer)
    {
      bool const first = countries.insert(record.m_country).second;
      writer = std::make_unique<FileWriter>(base::JoinPath(directory, record.m_country),
                                            first ? FileWriter::OP_WRITE_TRUNCATE : FileWriter::OP_APPEND);
    }
    cycling_junctions_detail::WriteRecord(*writer, record);
  }
  writers.clear();
  base::SortUnique(blocked);
  FileWriter manifest(GetFilename());
  WriteToSink(manifest, uint32_t(1));
  WriteToSink(manifest, static_cast<uint32_t>(countries.size()));
  for (auto const & country : countries)
    rw::Write(manifest, country);
  WriteToSink(manifest, static_cast<uint64_t>(blocked.size()));
  for (uint64_t id : blocked)
    WriteToSink(manifest, id);
}

void ApplyCountryCyclingJunctions(std::string const & filename, std::string const & country,
                                  std::string const & rawFeaturesPath)
{
  if (filename.empty() || !Platform::IsFileExistsByFullPath(filename))
    return;
  FileReader manifest(filename);
  ReaderSource source(manifest);
  CHECK_EQUAL(ReadPrimitiveFromSource<uint32_t>(source), 1, ());
  auto const countryCount = ReadPrimitiveFromSource<uint32_t>(source);
  bool present = false;
  for (uint32_t i = 0; i < countryCount; ++i)
  {
    std::string name;
    rw::Read(source, name);
    present |= name == country;
  }
  if (!present)
    return;  // The manifest also prevents reading stale shards from older runs.
  uint64_t const blockedCount = ReadPrimitiveFromSource<uint64_t>(source);
  uint64_t const blockedOffset = source.Pos();
  CHECK_LESS_OR_EQUAL(blockedCount, source.Size() / sizeof(uint64_t), ());
  auto const isBlocked = [&](uint64_t id)
  {
    uint64_t low = 0, high = blockedCount;
    while (low < high)
    {
      auto const mid = low + (high - low) / 2;
      ReaderSource row(manifest);
      row.Skip(blockedOffset + mid * sizeof(uint64_t));
      auto const candidate = ReadPrimitiveFromSource<uint64_t>(row);
      if (candidate < id)
        low = mid + 1;
      else if (candidate > id)
        high = mid;
      else
        return true;
    }
    return false;
  };
  FileReader shard(base::JoinPath(filename + ".regions", country));
  std::vector<CyclingWay> roads, connectors;
  ReaderSource rows(shard);
  while (rows.Size() != 0)
  {
    auto record = cycling_junctions_detail::ReadRecord(rows);
    CHECK_EQUAL(record.m_country, country, ());
    if (record.m_kind == cycling_junctions_detail::RecordKind::Road)
      roads.push_back(std::move(record.m_way));
    else if (record.m_kind == cycling_junctions_detail::RecordKind::Connector ||
             record.m_kind == cycling_junctions_detail::RecordKind::Crossing)
      connectors.push_back(std::move(record.m_way));
  }
  auto const junctions = FindCyclingJunctions(roads, connectors, isBlocked);
  // Only roads collected for cycling can be referenced by a connector.
  std::map<uint64_t, uint32_t> roadTypes;
  for (auto const & road : roads)
    roadTypes.try_emplace(road.m_id, Classificator::INVALID_TYPE);
  auto const highway = classif().GetTypeByPath({"highway"});
  feature::ForEachFeatureRawFormat<feature::serialization_policy::MaxAccuracy>(
      rawFeaturesPath, [&](feature::FeatureBuilder && fb, uint64_t)
  {
    if (!fb.IsLine() || !fb.HasOsmIds())
      return;
    auto const road = roadTypes.find(fb.GetMostGenericOsmId().GetSerialId());
    if (road == roadTypes.end())
      return;
    for (auto type : fb.GetParams().m_types)
      if (ftype::Trunc(type, 1) == highway)
        road->second = ftype::Trunc(type, 2);
  });
  std::erase_if(roadTypes, [](auto const & road) { return road.second == Classificator::INVALID_TYPE; });
  auto const contacts = FindCyclingConnectorContacts(roads, connectors, roadTypes, isBlocked);
  feature::FeatureBuilderWriter<feature::serialization_policy::MaxAccuracy> writer(rawFeaturesPath, true);
  feature::ForEachFeatureRawFormat<feature::serialization_policy::MaxAccuracy>(
      rawFeaturesPath, [&](feature::FeatureBuilder && fb, uint64_t)
  {
    if (fb.IsLine() && fb.HasOsmIds())
    {
      auto const id = fb.GetMostGenericOsmId();
      if (id.GetType() == base::GeoObjectId::Type::OsmWay || id.GetType() == base::GeoObjectId::Type::ObsoleteOsmWay)
      {
        auto const found = junctions.find(id.GetSerialId());
        if (found != junctions.end())
          fb.GetParams().SetCyclingInfrastructure(cycling::Encode(found->second));
        auto const joined = contacts.find(id.GetSerialId());
        if (joined != contacts.end() && !joined->second.empty())
        {
          auto data = cycling::Decode(fb.GetParams().GetCyclingInfrastructure()).value_or(cycling::Sides{});
          data.m_contacts = joined->second;
          fb.GetParams().SetCyclingInfrastructure(cycling::Encode(data));
        }
      }
    }
    writer.Write(fb);
  });
}
}  // namespace generator

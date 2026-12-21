#include "testing/testing.hpp"

#include "kml/kml_tests/tests_data.hpp"

#include "kml/serdes.hpp"
#include "kml/serdes_binary.hpp"
#include "kml/serdes_binary_v8.hpp"
#include "kml/serdes_common.hpp"

#include "coding/text_storage.hpp"

#include "indexer/classificator_loader.hpp"

#include "geometry/mercator.hpp"

#include "platform/platform.hpp"

#include "coding/file_reader.hpp"
#include "coding/file_writer.hpp"
#include "coding/hex.hpp"
#include "coding/reader.hpp"
#include "coding/string_utf8_multilang.hpp"
#include "coding/writer.hpp"

#include "base/file_name_utils.hpp"
#include "base/scope_guard.hpp"

#include <cstring>
#include <functional>
#include <limits>
#include <sstream>
#include <utility>
#include <vector>

namespace
{
// This function can be used to generate textual representation of vector<uint8_t> like you see above.
std::string FormatBytesFromBuffer(std::vector<uint8_t> const & buffer)
{
  std::stringstream ss;
  for (size_t i = 1; i <= buffer.size(); i++)
  {
    ss << "0x" << NumToHex(buffer[i - 1]) << ", ";
    if (i % 16 == 0)
      ss << "\n";
  }
  return ss.str();
}

auto const kDefaultLang = StringUtf8Multilang::kDefaultCode;
auto const kEnLang = StringUtf8Multilang::kEnglishCode;
auto const kRuLang = static_cast<int8_t>(8);

kml::FileData GenerateKmlFileData()
{
  kml::FileData result;
  result.m_deviceId = "AAAA";

  result.m_categoryData.m_name[kDefaultLang] = "Test category";
  result.m_categoryData.m_name[kRuLang] = "Тестовая категория";
  result.m_categoryData.m_description[kDefaultLang] = "Test description";
  result.m_categoryData.m_description[kRuLang] = "Тестовое описание";
  result.m_categoryData.m_annotation[kDefaultLang] = "Test annotation";
  result.m_categoryData.m_annotation[kEnLang] = "Test annotation";
  result.m_categoryData.m_imageUrl = "https://localhost/123.png";
  result.m_categoryData.m_visible = true;
  result.m_categoryData.m_authorName = "Organic Maps";
  result.m_categoryData.m_authorId = "12345";
  result.m_categoryData.m_rating = 8.9;
  result.m_categoryData.m_reviewsNumber = 567;
  result.m_categoryData.m_lastModified = kml::TimestampClock::from_time_t(1000);
  result.m_categoryData.m_accessRules = kml::AccessRules::Public;
  result.m_categoryData.m_tags = {"mountains", "ski", "snowboard"};
  result.m_categoryData.m_toponyms = {"12345", "54321"};
  result.m_categoryData.m_languageCodes = {1, 2, 8};
  result.m_categoryData.m_properties = {{"property1", "value1"}, {"property2", "value2"}};

  kml::BookmarkData bookmarkData1;
  bookmarkData1.m_name[kDefaultLang] = "Test bookmark";
  bookmarkData1.m_name[kRuLang] = "Тестовая метка";
  bookmarkData1.m_description[kDefaultLang] = "Test bookmark description";
  bookmarkData1.m_description[kRuLang] = "Тестовое описание метки";

  auto const & cl = classif();
  bookmarkData1.m_featureTypes = {cl.GetTypeByPath({"historic", "castle"}), cl.GetTypeByPath({"historic", "memorial"})};

  bookmarkData1.m_customName[kDefaultLang] = "Мое любимое место";
  bookmarkData1.m_customName[kEnLang] = "My favorite place";
  bookmarkData1.m_color = {kml::PredefinedColor::Blue, 0};
  bookmarkData1.m_icon = kml::BookmarkIcon::None;
  bookmarkData1.m_viewportScale = 15;
  bookmarkData1.m_createdTimestamp = kml::TimestampClock::from_time_t(800);
  bookmarkData1.m_point = m2::PointD(45.9242, 56.8679);
  bookmarkData1.m_boundTracks = {0};
  bookmarkData1.m_visible = false;
  bookmarkData1.m_nearestToponym = "12345";
  bookmarkData1.m_minZoom = 10;
  bookmarkData1.m_properties = {{"bm_property1", "value1"}, {"bm_property2", "value2"}, {"score", "5"}};
  result.m_bookmarksData.emplace_back(std::move(bookmarkData1));

  kml::BookmarkData bookmarkData2;
  bookmarkData2.m_name[kDefaultLang] = "Miami Beach";
  bookmarkData2.m_name[kRuLang] = "Маями";
  bookmarkData2.m_description[kDefaultLang] = "Nice place to tan";
  bookmarkData2.m_description[kRuLang] = "Отличное место для солнечных ванн";
  bookmarkData2.m_featureTypes = {cl.GetTypeByPath({"leisure", "beach_resort"})};
  bookmarkData2.m_customName[kDefaultLang] = "Хочу побывать";
  bookmarkData2.m_customName[kEnLang] = "Place I want to visit";
  bookmarkData2.m_color = {kml::PredefinedColor::Red, 0};
  bookmarkData2.m_icon = kml::BookmarkIcon::None;
  bookmarkData2.m_viewportScale = 15;
  bookmarkData2.m_createdTimestamp = kml::TimestampClock::from_time_t(1600);
  bookmarkData2.m_modifiedTimestamp = kml::TimestampClock::from_time_t(2400);
  bookmarkData2.m_point = m2::PointD(-80.12702, 26.709375);
  bookmarkData2.m_boundTracks = {0};
  bookmarkData2.m_visible = true;
  bookmarkData2.m_nearestToponym = "Miami";
  bookmarkData2.m_minZoom = 10;
  bookmarkData2.m_properties = {{"om_property1", "value1"}, {"om_property2", "value2"}, {"score", "A"}};
  result.m_bookmarksData.emplace_back(std::move(bookmarkData2));

  kml::TrackData trackData;
  trackData.m_localId = 0;
  trackData.m_name[kDefaultLang] = "Test track";
  trackData.m_name[kRuLang] = "Тестовый трек";
  trackData.m_description[kDefaultLang] = "Test track description";
  trackData.m_description[kRuLang] = "Тестовое описание трека";
  trackData.m_layers = {{6.0, {kml::PredefinedColor::None, 0xff0000ff}},
                        {7.0, {kml::PredefinedColor::None, 0x00ff00ff}}};
  trackData.m_createdTimestamp = kml::TimestampClock::from_time_t(900);
  trackData.m_modifiedTimestamp = kml::TimestampClock::from_time_t(1200);

  trackData.m_geometry.AddLine({{{45.9242, 56.8679}, 1}, {{45.2244, 56.2786}, 2}, {{45.1964, 56.9832}, 3}});
  trackData.m_geometry.AddTimestamps({});

  trackData.m_visible = false;
  trackData.m_nearestToponyms = {"12345", "54321", "98765"};
  trackData.m_properties = {{"tr_property1", "value1"}, {"tr_property2", "value2"}};
  result.m_tracksData.emplace_back(std::move(trackData));

  return result;
}

kml::FileData GenerateKmlFileDataForTrackWithoutTimestamps()
{
  auto data = GenerateKmlFileData();
  auto & trackData = data.m_tracksData[0];
  trackData.m_geometry.Clear();
  trackData.m_geometry.AddLine({{{45.9242, 56.8679}, 1}, {{45.2244, 56.2786}, 2}, {{45.1964, 56.9832}, 3}});
  trackData.m_geometry.AddTimestamps({});
  return data;
}

kml::FileData GenerateKmlFileDataForTrackWithTimestamps()
{
  auto data = GenerateKmlFileData();
  auto & trackData = data.m_tracksData[0];
  trackData.m_geometry.Clear();

  trackData.m_geometry.AddLine({{{45.9242, 56.8679}, 1}, {{45.2244, 56.2786}, 2}, {{45.1964, 56.9832}, 3}});
  trackData.m_geometry.AddTimestamps({0, 1, 2});

  trackData.m_geometry.AddLine({{{45.9242, 56.8679}, 1}, {{45.2244, 56.2786}, 2}, {{45.1964, 56.9832}, 3}});
  trackData.m_geometry.AddTimestamps({0, 1, 2});

  trackData.m_geometry.AddLine({{{45.9242, 56.8679}, 1}, {{45.2244, 56.2786}, 2}});
  trackData.m_geometry.AddTimestamps({0, 1});
  return data;
}
}  // namespace

// 1. Check text and binary deserialization from the prepared sources in memory.
UNIT_TEST(Kml_Deserialization_Text_Bin_Memory)
{
  classificator::Load();
  UNUSED_VALUE(FormatBytesFromBuffer({}));

  kml::FileData dataFromText;
  TEST_NO_THROW(
      {
        kml::DeserializerKml des(dataFromText);
        MemReader reader(kTextKml, strlen(kTextKml));
        des.Deserialize(reader);
      },
      ());

  // TODO: uncomment to output bytes to the log.
  //  std::vector<uint8_t> buffer;
  //  {
  //    kml::binary::SerializerKml ser(dataFromText);
  //    MemWriter<decltype(buffer)> sink(buffer);
  //    ser.Serialize(sink);
  //  }
  //  LOG(LINFO, (FormatBytesFromBuffer(buffer)));

  kml::FileData dataFromBin;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKml.data(), kBinKml.size());
        kml::binary::DeserializerKml des(dataFromBin);
        des.Deserialize(reader);
      },
      ());

  TEST_EQUAL(dataFromText, dataFromBin, ());
}

// 2. Check text serialization to the memory blob and compare with prepared data.
UNIT_TEST(Kml_Serialization_Text_Memory)
{
  kml::FileData data;
  {
    kml::DeserializerKml des(data);
    MemReader reader(kTextKml, strlen(kTextKml));
    des.Deserialize(reader);
  }

  std::string resultBuffer;
  {
    MemWriter<decltype(resultBuffer)> sink(resultBuffer);
    kml::SerializerKml ser(data);
    ser.Serialize(sink);
  }

  kml::FileData data2;
  {
    kml::DeserializerKml des(data2);
    MemReader reader(resultBuffer.c_str(), resultBuffer.length());
    des.Deserialize(reader);
  }

  TEST_EQUAL(data, data2, ());
}

// 3. Check binary serialization to the memory blob and compare with prepared data.
UNIT_TEST(Kml_Serialization_Bin_Memory)
{
  classificator::Load();

  kml::FileData data;
  {
    kml::binary::DeserializerKml des(data);
    MemReader reader(kBinKml.data(), kBinKml.size());
    des.Deserialize(reader);
  }

  std::vector<uint8_t> buffer;
  {
    kml::binary::SerializerKml ser(data);
    MemWriter<decltype(buffer)> sink(buffer);
    ser.Serialize(sink);
  }

  TEST_EQUAL(kBinKml, buffer, ());

  kml::FileData data2;
  {
    kml::binary::DeserializerKml des(data2);
    MemReader reader(buffer.data(), buffer.size());
    des.Deserialize(reader);
  }

  TEST_EQUAL(data, data2, ());
}

UNIT_TEST(Kml_Serialization_Bin_V8_Memory)
{
  classificator::Load();

  kml::FileData data;
  kml::binary::DeserializerKml(data).Deserialize(MemReader(kBinKmlV8.data(), kBinKmlV8.size()));

  std::vector<uint8_t> buffer;
  MemWriter sink(buffer);
  kml::binary::SerializerKmlV8(data).Serialize(sink);

  kml::FileData reloaded;
  kml::binary::DeserializerKml(reloaded).Deserialize(MemReader(buffer.data(), buffer.size()));
  TEST_EQUAL(reloaded, data, ());
}

// 4. Check deserialization from the text file.
UNIT_TEST(Kml_Deserialization_Text_File)
{
  std::string const kmlFile = base::JoinPath(GetPlatform().TmpDir(), "tmp.kml");
  SCOPE_GUARD(fileGuard, std::bind(&FileWriter::DeleteFileX, kmlFile));
  TEST_NO_THROW(
      {
        FileWriter file(kmlFile);
        file.Write(kTextKml, strlen(kTextKml));
      },
      ());

  kml::FileData dataFromFile;
  TEST_NO_THROW(
      {
        kml::DeserializerKml des(dataFromFile);
        FileReader reader(kmlFile);
        des.Deserialize(reader);
      },
      ());

  kml::FileData dataFromText;
  TEST_NO_THROW(
      {
        kml::DeserializerKml des(dataFromText);
        MemReader reader(kTextKml, strlen(kTextKml));
        des.Deserialize(reader);
      },
      ());
  TEST_EQUAL(dataFromFile, dataFromText, ());
}

// 5. Check deserialization from the binary file.
UNIT_TEST(Kml_Deserialization_Bin_File)
{
  classificator::Load();

  std::string const kmbFile = base::JoinPath(GetPlatform().TmpDir(), "tmp.kmb");
  SCOPE_GUARD(fileGuard, std::bind(&FileWriter::DeleteFileX, kmbFile));
  TEST_NO_THROW(
      {
        FileWriter file(kmbFile);
        file.Write(kBinKml.data(), kBinKml.size());
      },
      ());

  kml::FileData dataFromFile;
  TEST_NO_THROW(
      {
        kml::binary::DeserializerKml des(dataFromFile);
        FileReader reader(kmbFile);
        des.Deserialize(reader);
      },
      ());

  kml::FileData dataFromBin;
  TEST_NO_THROW(
      {
        kml::binary::DeserializerKml des(dataFromBin);
        MemReader reader(kBinKml.data(), kBinKml.size());
        des.Deserialize(reader);
      },
      ());

  TEST_EQUAL(dataFromFile, dataFromBin, ());
}

// 6. Check serialization to the binary file. Here we use generated data.
// The data in RAM must be completely equal to the data in binary file.
UNIT_TEST(Kml_Serialization_Bin_File)
{
  classificator::Load();
  auto data = GenerateKmlFileData();
  // KMB format doesn't have 'm_modifiedTimestamp' field. Let's erase this field.
  for (auto & bookmark : data.m_bookmarksData)
    bookmark.m_modifiedTimestamp = kml::Timestamp();
  for (auto & track : data.m_tracksData)
    track.m_modifiedTimestamp = kml::Timestamp();

  std::string const kmbFile = base::JoinPath(GetPlatform().TmpDir(), "tmp.kmb");
  SCOPE_GUARD(fileGuard, std::bind(&FileWriter::DeleteFileX, kmbFile));
  TEST_NO_THROW(
      {
        kml::binary::SerializerKml ser(data);
        FileWriter writer(kmbFile);
        ser.Serialize(writer);
      },
      ());

  kml::FileData dataFromFile;
  TEST_NO_THROW(
      {
        kml::binary::DeserializerKml des(dataFromFile);
        FileReader reader(kmbFile);
        des.Deserialize(reader);
      },
      ());

  TEST_EQUAL(data, dataFromFile, ());
}

// 7. Check serialization to the text file. Here we use generated data.
// The text in the file can be not equal to the original generated data, because
// text representation does not support all features, e.g. we do not store ids for
// bookmarks and tracks.
UNIT_TEST(Kml_Serialization_Text_File_Track_Without_Timestamps)
{
  classificator::Load();

  auto const data = GenerateKmlFileDataForTrackWithoutTimestamps();

  std::string const kmlFile = base::JoinPath(GetPlatform().TmpDir(), "tmp.kml");
  SCOPE_GUARD(fileGuard, std::bind(&FileWriter::DeleteFileX, kmlFile));
  TEST_NO_THROW(
      {
        kml::SerializerKml ser(data);
        FileWriter sink(kmlFile);
        ser.Serialize(sink);
      },
      ());

  // TODO: uncomment to output KML to the log.
  //  std::string buffer;
  //  {
  //    kml::SerializerKml ser(data);
  //    MemWriter<decltype(buffer)> sink(buffer);
  //    ser.Serialize(sink);
  //  }
  //  LOG(LINFO, (buffer));

  kml::FileData dataFromGeneratedFile;
  TEST_NO_THROW(
      {
        kml::DeserializerKml des(dataFromGeneratedFile);
        FileReader reader(kmlFile);
        des.Deserialize(reader);
      },
      ());
  TEST_EQUAL(dataFromGeneratedFile, data, ());

  kml::FileData dataFromFile;
  TEST_NO_THROW(
      {
        kml::DeserializerKml des(dataFromFile);
        FileReader reader(GetPlatform().TestsDataPathForFile("test_data/kml/generated.kml"));
        des.Deserialize(reader);
      },
      ());
  TEST_EQUAL(dataFromFile, data, ());

  std::string dataFromFileBuffer;
  {
    MemWriter sink(dataFromFileBuffer);
    kml::SerializerKml ser(dataFromFile);
    ser.Serialize(sink);
  }
  std::string dataFromGeneratedFileBuffer;
  {
    MemWriter sink(dataFromGeneratedFileBuffer);
    kml::SerializerKml ser(dataFromGeneratedFile);
    ser.Serialize(sink);
  }
  std::string generatedText;
  FileReader(kmlFile).ReadAsString(generatedText);
  TEST_EQUAL(generatedText, dataFromGeneratedFileBuffer, ());
  TEST(dataFromFileBuffer.find("mwm:serverId") == std::string::npos, ());
  TEST(dataFromFileBuffer.find("mwm:stop") == std::string::npos, ());
  TEST(dataFromFileBuffer.find("mwm:routerType") == std::string::npos, ());
}

UNIT_TEST(Kml_Serialization_Text_File_Tracks_With_Timestamps)
{
  classificator::Load();

  auto const data = GenerateKmlFileDataForTrackWithTimestamps();

  std::string const kmlFile = base::JoinPath(GetPlatform().TmpDir(), "tmp.kml");
  SCOPE_GUARD(fileGuard, std::bind(&FileWriter::DeleteFileX, kmlFile));
  TEST_NO_THROW(
      {
        kml::SerializerKml ser(data);
        FileWriter sink(kmlFile);
        ser.Serialize(sink);
      },
      ());

  kml::FileData dataFromGeneratedFile;
  TEST_NO_THROW(
      {
        kml::DeserializerKml des(dataFromGeneratedFile);
        FileReader reader(kmlFile);
        des.Deserialize(reader);
      },
      ());
  TEST_EQUAL(dataFromGeneratedFile, data, ());

  kml::FileData dataFromFile;
  TEST_NO_THROW(
      {
        kml::DeserializerKml des(dataFromFile);
        FileReader reader(GetPlatform().TestsDataPathForFile("test_data/kml/generated_mixed_tracks.kml"));
        des.Deserialize(reader);
      },
      ());
  kml::NormalizeImportedTracks(dataFromFile);
  auto expectedMixed = data;
  expectedMixed.m_tracksData.front().m_geometry.m_timestamps.front().clear();
  TEST_EQUAL(dataFromFile, expectedMixed, ());
}

namespace
{
std::string WrapKmlDoc(std::string const & body)
{
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
         "<kml xmlns=\"http://earth.google.com/kml/2.2\"><Document>" +
         body + "</Document></kml>";
}

kml::FileData ParseKmlText(std::string const & text)
{
  kml::FileData data;
  kml::DeserializerKml des(data);
  MemReader reader(text.c_str(), text.length());
  des.Deserialize(reader);
  return data;
}

std::string SerializeKmlText(kml::FileData & data)
{
  std::string buffer;
  MemWriter<decltype(buffer)> sink(buffer);
  kml::SerializerKml ser(data);
  ser.Serialize(sink);
  return buffer;
}
}  // namespace

// Route stops and the router type stored in a track survive the KML text round-trip. The '&' in
// the values (cannot come from routing::ToString, but KML files are edited by hand) checks that
// both fields are escaped on write, so the KML stays well-formed.
UNIT_TEST(Kml_Serialization_Text_Track_With_Stops)
{
  classificator::Load();

  auto data = GenerateKmlFileDataForTrackWithoutTimestamps();
  auto & trackData = data.m_tracksData[0];
  trackData.m_routerType = "vehicle & bicycle";
  trackData.m_properties = {{"custom", "A & B"}};
  trackData.m_stops = {
      {m2::PointD(45.5, 56.5), "Stop 1"}, {m2::PointD(45.3, 56.7), "Кафе «Ёлки» & Co"}, {m2::PointD(45.3, 56.7), ""}};

  auto const buffer = SerializeKmlText(data);
  kml::FileData dataFromText;
  TEST_NO_THROW(dataFromText = ParseKmlText(buffer), ());
  TEST_EQUAL(dataFromText, data, ());
}

// A stop with an unparseable point is skipped, the track itself and its other stops are kept.
UNIT_TEST(Kml_Deserialization_Track_With_Malformed_Stop)
{
  std::string const input = WrapKmlDoc(
      "<Placemark>"
      "<name>Track</name>"
      "<Style><LineStyle><color>ff0000ff</color></LineStyle></Style>"
      "<LineString><coordinates>45.0,56.0 45.5,56.5 46.0,57.0</coordinates></LineString>"
      "<ExtendedData xmlns:mwm=\"https://omaps.app\">"
      "<mwm:routerType>pedestrian</mwm:routerType>"
      "<mwm:stops>"
      "<mwm:stop><mwm:point>broken</mwm:point><mwm:name>Broken</mwm:name></mwm:stop>"
      "<mwm:stop><mwm:point>45.5,56.5</mwm:point><mwm:name>Good</mwm:name></mwm:stop>"
      "</mwm:stops>"
      "</ExtendedData>"
      "</Placemark>");

  kml::FileData data;
  TEST_NO_THROW(data = ParseKmlText(input), ());

  TEST_EQUAL(data.m_tracksData.size(), 1, ());
  auto const & track = data.m_tracksData[0];
  TEST_EQUAL(track.m_routerType, "pedestrian", ());
  TEST_EQUAL(track.m_stops, (std::vector<kml::TrackStopData>{{mercator::FromLatLon(56.5, 45.5), "Good"}}), ());
}

// 8. Check binary deserialization of v.3 format.
UNIT_TEST(Kml_Deserialization_From_Bin_V3_And_V4)
{
  kml::FileData dataFromBinV3;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKmlV3.data(), kBinKmlV3.size());
        kml::binary::DeserializerKml des(dataFromBinV3);
        des.Deserialize(reader);
      },
      ());

  kml::FileData dataFromBinV4;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKmlV4.data(), kBinKmlV4.size());
        kml::binary::DeserializerKml des(dataFromBinV4);
        des.Deserialize(reader);
      },
      ());
  TEST_EQUAL(dataFromBinV3, dataFromBinV4, ());
}

UNIT_TEST(Kml_Deserialization_From_Bin_V6_And_V7)
{
  kml::FileData dataFromBinV6;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKmlV6.data(), kBinKmlV6.size());
        kml::binary::DeserializerKml des(dataFromBinV6);
        des.Deserialize(reader);
      },
      ());

  kml::FileData dataFromBinV7;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKmlV7.data(), kBinKmlV7.size());
        kml::binary::DeserializerKml des(dataFromBinV7);
        des.Deserialize(reader);
      },
      ());
  auto const & v6Line = dataFromBinV6.m_tracksData.front().m_geometry.m_lines.front();
  auto & v7Line = dataFromBinV7.m_tracksData.front().m_geometry.m_lines.front();
  TEST_EQUAL(v6Line.size(), v7Line.size(), ());
  for (size_t i = 0; i < v6Line.size(); ++i)
  {
    TEST_EQUAL(v6Line[i].GetAltitude(), geometry::kInvalidAltitude, (i));
    TEST_EQUAL(v7Line[i].GetAltitude(), 0, (i));
    v7Line[i].SetAltitude(geometry::kInvalidAltitude);
  }
  TEST_EQUAL(dataFromBinV6, dataFromBinV7, ());
}

namespace
{
std::string PointPlacemark(std::string const & styleInner)
{
  return "<Placemark>" + styleInner + "<Point><coordinates>27.55,53.89</coordinates></Point></Placemark>";
}

void TestBinaryCollectionsDropped(std::vector<uint8_t> const & legacyData)
{
  classificator::Load();

  kml::FileData data;
  TEST_NO_THROW(
      {
        MemReader reader(legacyData.data(), legacyData.size());
        kml::binary::DeserializerKml des(data);
        des.Deserialize(reader);
      },
      ());

  TEST_EQUAL(kml::GetDefaultStr(data.m_categoryData.m_name), "Category", ());
  TEST_EQUAL(kml::GetDefaultStr(data.m_categoryData.m_description), "Category description", ());
  TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
  TEST_EQUAL(kml::GetDefaultStr(data.m_bookmarksData[0].m_name), "Bookmark", ());
  TEST_EQUAL(data.m_categoryData.m_unusedCompilationId, kml::kUnusedCompilationId, ());
  TEST_EQUAL(data.m_categoryData.m_unusedCompilationType, kml::kUnusedCompilationType, ());
  TEST(data.m_bookmarksData[0].m_unusedCompilations.empty(), ());

  std::vector<uint8_t> serializedData;
  TEST_NO_THROW(
      {
        MemWriter sink(serializedData);
        kml::binary::SerializerKml ser(data);
        ser.Serialize(sink);
      },
      ());
  TEST_LESS(serializedData.size(), legacyData.size(), ());

  kml::FileData roundTrippedData;
  TEST_NO_THROW(
      {
        MemReader reader(serializedData.data(), serializedData.size());
        kml::binary::DeserializerKml des(roundTrippedData);
        des.Deserialize(reader);
      },
      ());
  TEST_EQUAL(roundTrippedData, data, ());
  TEST_EQUAL(roundTrippedData.m_categoryData.m_unusedCompilationId, kml::kUnusedCompilationId, ());
  TEST_EQUAL(roundTrippedData.m_categoryData.m_unusedCompilationType, kml::kUnusedCompilationType, ());
  TEST(roundTrippedData.m_bookmarksData[0].m_unusedCompilations.empty(), ());
}
}  // namespace

// Collections (a MAPS.ME-only feature) are dropped on import: their content must not leak into the
// enclosing category, and the bookmarks that referenced them must survive untouched.
UNIT_TEST(Kml_Deserialization_Text_Drops_Collections)
{
  std::string const kmlWithCollections = WrapKmlDoc(
      "<name>Category</name>"
      "<description>Category description</description>"
      "<visibility>1</visibility>"
      "<ExtendedData xmlns:mwm=\"https://omaps.app\">"
      "<mwm:name><mwm:lang code=\"default\">Category</mwm:lang></mwm:name>"
      "<mwm:accessRules>Local</mwm:accessRules>"
      "<mwm:tags><mwm:value>category tag</mwm:value></mwm:tags>"
      "<mwm:compilation id=\"1\" type=\"Collection\">"
      "<mwm:name><mwm:lang code=\"default\">Test collection</mwm:lang></mwm:name>"
      "<mwm:accessRules>Public</mwm:accessRules>"
      "<mwm:tags><mwm:value>collection tag</mwm:value></mwm:tags>"
      "</mwm:compilation>"
      "<mwm:compilation id=\"2\" type=\"Category\">"
      "<mwm:name><mwm:lang code=\"default\">Test subcategory</mwm:lang></mwm:name>"
      "</mwm:compilation>"
      "</ExtendedData>"
      "<Placemark>"
      "<name>Bookmark</name>"
      "<Point><coordinates>27.5,53.9</coordinates></Point>"
      "<ExtendedData xmlns:mwm=\"https://omaps.app\">"
      "<mwm:compilations>1,2</mwm:compilations>"
      "</ExtendedData>"
      "</Placemark>");

  kml::FileData data;
  TEST_NO_THROW(data = ParseKmlText(kmlWithCollections), ());

  TEST_EQUAL(kml::GetDefaultStr(data.m_categoryData.m_name), "Category", ());
  TEST_EQUAL(data.m_categoryData.m_accessRules, kml::AccessRules::Local, ());
  TEST_EQUAL(data.m_categoryData.m_tags, std::vector<std::string>({"category tag"}), ());
  TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
  TEST_EQUAL(kml::GetDefaultStr(data.m_bookmarksData[0].m_name), "Bookmark", ());
  TEST(data.m_bookmarksData[0].m_unusedCompilations.empty(), ());
}

UNIT_TEST(Kml_Deserialization_Bin_Drops_Collections)
{
  TestBinaryCollectionsDropped(kBinKmlV8WithCollections);
  TestBinaryCollectionsDropped(kBinKmlV9WithCollections);
}

UNIT_TEST(Kml_Deserialization_From_Bin_V7_And_V8)
{
  kml::FileData dataFromBinV7;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKmlV7.data(), kBinKmlV7.size());
        kml::binary::DeserializerKml des(dataFromBinV7);
        des.Deserialize(reader);
      },
      ());

  kml::FileData dataFromBinV8;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKmlV8.data(), kBinKmlV8.size());
        kml::binary::DeserializerKml des(dataFromBinV8);
        des.Deserialize(reader);
      },
      ());
  TEST_EQUAL(dataFromBinV7, dataFromBinV8, ());
}

UNIT_TEST(Kml_Deserialization_From_Bin_V8_And_V8MM)
{
  kml::FileData dataFromBinV8;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKmlV8.data(), kBinKmlV8.size());
        kml::binary::DeserializerKml des(dataFromBinV8);
        des.Deserialize(reader);
      },
      ());

  kml::FileData dataFromBinV8MM;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKmlV8MM.data(), kBinKmlV8MM.size());
        kml::binary::DeserializerKml des(dataFromBinV8MM);
        des.Deserialize(reader);
      },
      ());

  // Can't compare dataFromBinV8.m_categoryData and dataFromBinV8MM.m_categoryData directly
  // because new format has less properties and different m_id. Compare some properties here:
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_name, dataFromBinV8MM.m_categoryData.m_name, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_description, dataFromBinV8MM.m_categoryData.m_description, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_annotation, dataFromBinV8MM.m_categoryData.m_annotation, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_accessRules, dataFromBinV8MM.m_categoryData.m_accessRules, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_visible, dataFromBinV8MM.m_categoryData.m_visible, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_rating, dataFromBinV8MM.m_categoryData.m_rating, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_reviewsNumber, dataFromBinV8MM.m_categoryData.m_reviewsNumber, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_tags, dataFromBinV8MM.m_categoryData.m_tags, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_properties, dataFromBinV8MM.m_categoryData.m_properties, ());

  TEST_EQUAL(dataFromBinV8.m_bookmarksData, dataFromBinV8MM.m_bookmarksData, ());
  TEST_EQUAL(dataFromBinV8.m_tracksData, dataFromBinV8MM.m_tracksData, ());
}

UNIT_TEST(Kml_Deserialization_From_KMB_V8_And_V9MM)
{
  kml::FileData dataFromBinV8;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKmlV8.data(), kBinKmlV8.size());
        kml::binary::DeserializerKml des(dataFromBinV8);
        des.Deserialize(reader);
      },
      ());

  kml::FileData dataFromBinV9MM;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKmlV9MM.data(), kBinKmlV9MM.size());
        kml::binary::DeserializerKml des(dataFromBinV9MM);
        des.Deserialize(reader);
      },
      ());

  // Can't compare dataFromBinV8.m_categoryData and dataFromBinV9MM.m_categoryData directly
  // because new format has less properties and different m_id. Compare some properties here:
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_name, dataFromBinV9MM.m_categoryData.m_name, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_description, dataFromBinV9MM.m_categoryData.m_description, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_annotation, dataFromBinV9MM.m_categoryData.m_annotation, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_accessRules, dataFromBinV9MM.m_categoryData.m_accessRules, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_visible, dataFromBinV9MM.m_categoryData.m_visible, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_rating, dataFromBinV9MM.m_categoryData.m_rating, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_reviewsNumber, dataFromBinV9MM.m_categoryData.m_reviewsNumber, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_tags, dataFromBinV9MM.m_categoryData.m_tags, ());
  TEST_EQUAL(dataFromBinV8.m_categoryData.m_properties, dataFromBinV9MM.m_categoryData.m_properties, ());

  dataFromBinV8.m_bookmarksData[0].m_id =
      dataFromBinV9MM.m_bookmarksData[0].m_id;  // V8 and V9MM bookmarks have different IDs. Fix ID value manually.
  TEST_EQUAL(dataFromBinV8.m_bookmarksData, dataFromBinV9MM.m_bookmarksData, ());

  dataFromBinV8.m_tracksData[0].m_id =
      dataFromBinV9MM.m_tracksData[0].m_id;  // V8 and V9MM tracks have different IDs. Fix ID value manually.
  TEST_EQUAL(dataFromBinV8.m_tracksData, dataFromBinV9MM.m_tracksData, ());
}

UNIT_TEST(Kml_DecodeMaybeMillisSinceEpoch_Heuristic)
{
  using kml::binary::DecodeMaybeMillisSinceEpoch;

  // Zero round-trips as zero (below 10^9 band -> /1000 -> 0).
  TEST_EQUAL(DecodeMaybeMillisSinceEpoch(0), 0u, ());

  // Small test-fixture values: 800 seconds stored as 800000 ms should decode back to 800 s.
  TEST_EQUAL(DecodeMaybeMillisSinceEpoch(800000u), 800u, ());
  TEST_EQUAL(DecodeMaybeMillisSinceEpoch(1000u), 1u, ("Below 10^9 -> treat as ms"));

  // Real-world post-2001 seconds (10^9 .. 10^12): Portugal.kmb bookmark 0 -> 2018-11-02.
  constexpr uint64_t kBookmarkAsSeconds = 1541183839ULL;
  TEST_EQUAL(DecodeMaybeMillisSinceEpoch(kBookmarkAsSeconds), kBookmarkAsSeconds, ());

  // Real-world post-2001 milliseconds (>= 10^12): Portugal.kmb bookmark 800 -> 2024-06-08.
  constexpr uint64_t kBookmarkAsMillis = 1717852356329ULL;
  TEST_EQUAL(DecodeMaybeMillisSinceEpoch(kBookmarkAsMillis), kBookmarkAsMillis / 1000, ());

  // Boundary values. 10^9 is treated as seconds; 10^9 - 1 as ms.
  TEST_EQUAL(DecodeMaybeMillisSinceEpoch(1'000'000'000ULL), 1'000'000'000ULL, ());
  TEST_EQUAL(DecodeMaybeMillisSinceEpoch(999'999'999ULL), 999'999ULL, ());

  // 10^12 is treated as ms; 10^12 - 1 as seconds.
  TEST_EQUAL(DecodeMaybeMillisSinceEpoch(1'000'000'000'000ULL), 1'000'000'000ULL, ());
  TEST_EQUAL(DecodeMaybeMillisSinceEpoch(999'999'999'999ULL), 999'999'999'999ULL, ());
}

UNIT_TEST(Kml_Deserialization_From_KMB_V9MM_With_MultiGeometry)
{
  kml::FileData dataFromBinV9MM;
  TEST_NO_THROW(
      {
        MemReader reader(kBinKmlMultiGeometryV9MM.data(), kBinKmlMultiGeometryV9MM.size());
        kml::binary::DeserializerKml des(dataFromBinV9MM);
        des.Deserialize(reader);
      },
      ());

  TEST_EQUAL(dataFromBinV9MM.m_tracksData.size(), 1, ());

  // Verify that geometry has two lines
  auto lines = dataFromBinV9MM.m_tracksData[0].m_geometry.m_lines;
  TEST_EQUAL(lines.size(), 2, ());

  // Verify that each line has 3 points
  auto line1 = lines[0];
  auto line2 = lines[1];

  TEST_EQUAL(line1.size(), 3, ());
  TEST_EQUAL(line2.size(), 3, ());
}

UNIT_TEST(Kml_Ver_2_3)
{
  std::string_view constexpr data = R"(<?xml version="1.0" encoding="UTF-8"?>
    <kml xmlns="http://www.opengis.net/kml/2.2" version="2.3">
      <Placemark id="PM005">
        <Track>
          <when>2010-05-28T02:02:09Z</when>
          <when>2010-05-28T02:02:35Z</when>
          <when>2010-05-28T02:02:44Z</when>
          <when>2010-05-28T02:02:53Z</when>
          <when>2010-05-28T02:02:54Z</when>
          <when>2010-05-28T02:02:55Z</when>
          <when>2010-05-28T02:02:56Z</when>
          <coord>-122.207881 37.371915 156.000000</coord>
          <coord>-122.205712 37.373288 152.000000</coord>
          <coord>-122.204678 37.373939 147.000000</coord>
          <coord>-122.203572 37.374630 142.199997</coord>
          <coord>-122.203451 37.374706 141.800003</coord>
          <coord>-122.203329 37.374780 141.199997</coord>
          <coord>-122.203207 37.374857 140.199997</coord>
        </Track>
        <gx:MultiTrack>
          <altitudeMode>absolute</altitudeMode>
          <gx:interpolate>0</gx:interpolate>
          <gx:Track>
            <gx:coord>9.42666332 52.94270656 95</gx:coord>
            <when>2022-12-25T13:12:01.914Z</when>
            <gx:coord>9.42682572 52.94270115 94</gx:coord>
            <when>2022-12-25T13:12:36Z</when>
            <gx:coord>9.42699411 52.94269624 94</gx:coord>
            <when>2022-12-25T13:12:38Z</when>
            <gx:coord>9.42716915 52.94268793 95</gx:coord>
            <when>2022-12-25T13:12:40Z</when>
            <gx:coord>9.42736231 52.94266046 95</gx:coord>
            <when>2022-12-25T13:12:42Z</when>
            <gx:coord>9.42757536 52.94266963 96</gx:coord>
            <when>2022-12-25T13:12:44Z</when>
            <ExtendedData>
              <SchemaData schemaUrl="#geotrackerTrackSchema">
                <gx:SimpleArrayData name="speed">
                  <gx:value>0</gx:value>
                  <gx:value>3.71</gx:value>
                  <gx:value>5.22</gx:value>
                  <gx:value>6.16</gx:value>
                  <gx:value>7.1</gx:value>
                  <gx:value>7.28</gx:value>
                </gx:SimpleArrayData>
                <gx:SimpleArrayData name="course">
                  <gx:value />
                  <gx:value>1.57</gx:value>
                  <gx:value>1.62</gx:value>
                  <gx:value>1.64</gx:value>
                  <gx:value>1.69</gx:value>
                  <gx:value>1.56</gx:value>
                </gx:SimpleArrayData>
              </SchemaData>
            </ExtendedData>
          </gx:Track>
        </gx:MultiTrack>
      </Placemark>
    </kml>)";

  kml::FileData fData;
  TEST_NO_THROW({ kml::DeserializerKml(fData).Deserialize(MemReader(data)); }, ());

  TEST_EQUAL(fData.m_tracksData.size(), 1, ());
  auto const & geom = fData.m_tracksData[0].m_geometry;
  auto const & lines = geom.m_lines;
  auto const & timestamps = geom.m_timestamps;
  TEST_EQUAL(lines.size(), 2, ());
  TEST_EQUAL(lines[0].size(), 7, ());
  TEST_EQUAL(lines[1].size(), 6, ());
  TEST(geom.HasTimestamps(), ());
  TEST_EQUAL(timestamps.size(), 2, ());
  TEST_EQUAL(timestamps[0].size(), 7, ());
  TEST_EQUAL(timestamps[1].size(), 6, ());
}

UNIT_TEST(Kml_Placemark_contains_both_Bookmark_and_Track_data)
{
  std::string_view constexpr input = R"(<?xml version="1.0" encoding="UTF-8"?>
<kml xmlns="http://www.opengis.net/kml/2.2" xmlns:gx="http://www.google.com/kml/ext/2.2">
  <Placemark>
    <MultiGeometry>
      <Point>
        <coordinates>28.968447783842,41.009030507129,0</coordinates>
      </Point>
      <LineString>
        <coordinates>28.968447783842,41.009030507129,0 28.965858,41.018449,0</coordinates>
      </LineString>
    </MultiGeometry>
  </Placemark>
  <Placemark>
  <MultiGeometry>
    <LineString>
      <coordinates>28.968447783842,41.009030507129,0 28.965858,41.018449,0</coordinates>
    </LineString>
    <Point>
      <coordinates>28.968447783842,41.009030507129,0</coordinates>
    </Point>
  </MultiGeometry>
</Placemark>
  <Placemark>
    <MultiGeometry>
      <Point>
        <coordinates>28.968447783842,41.009030507129,0</coordinates>
      </Point>
      <gx:Track>
        <gx:coord>28.968447783842 41.009030507129 0</gx:coord>
        <gx:coord>28.965858 41.018449 0</gx:coord>
      </gx:Track>
    </MultiGeometry>
  </Placemark>
</kml>)";

  kml::FileData fData;
  TEST_NO_THROW({ kml::DeserializerKml(fData).Deserialize(MemReader(input)); }, ());

  TEST_EQUAL(fData.m_bookmarksData.size(), 3, ());
  TEST_EQUAL(fData.m_tracksData.size(), 3, ());

  TEST(!fData.m_tracksData[0].m_geometry.HasTimestamps(), ());
  TEST(!fData.m_tracksData[1].m_geometry.HasTimestamps(), ());
}

// See https://github.com/organicmaps/organicmaps/issues/5800
UNIT_TEST(Fix_Invisible_Color_Bug_In_Gpx_Tracks)
{
  std::string_view constexpr input = R"(<?xml version="1.0" encoding="UTF-8"?>
<kml xmlns="http://earth.google.com/kml/2.2">
<Document>
  <name>2023-08-20 Malente Radtour</name>
  <visibility>1</visibility>
  <Placemark>
    <name>2023-08-20 Malente Radtour</name>
    <Style><LineStyle>
      <color>01000000</color>
      <width>3</width>
    </LineStyle></Style>
    <LineString><coordinates>10.565979,54.16597,26 10.565956,54.165997,26</coordinates></LineString>
  </Placemark>
  <Placemark>
    <name>Test default colors and width</name>
    <LineString><coordinates>10.465979,54.16597,26 10.465956,54.165997,26</coordinates></LineString>
  </Placemark>
</Document>
</kml>)";

  kml::FileData fData;
  TEST_NO_THROW({ kml::DeserializerKml(fData).Deserialize(MemReader(input)); }, ());

  TEST_EQUAL(fData.m_tracksData.size(), 2, ());
  TEST_EQUAL(fData.m_tracksData[0].m_layers.size(), 1, ());
  auto const & layer = fData.m_tracksData[0].m_layers[0];
  TEST_EQUAL(layer.m_color.m_rgba, kml::kDefaultTrackColor, ("Wrong transparency should be fixed"));
  TEST_EQUAL(layer.m_lineWidth, 3, ());
}

UNIT_TEST(Kml_Tracks_With_Different_Points_And_Timestamps_Order)
{
  kml::FileData dataFromFile;
  TEST_NO_THROW(
      {
        kml::DeserializerKml des(dataFromFile);
        FileReader reader(
            GetPlatform().TestsDataPathForFile("test_data/kml/track_with_timestams_different_orders.kml"));
        des.Deserialize(reader);
      },
      ());

  TEST_EQUAL(dataFromFile.m_tracksData.size(), 1, ());
  auto const & geom = dataFromFile.m_tracksData[0].m_geometry;
  TEST_EQUAL(geom.m_lines.size(), 4, ());
  TEST_EQUAL(geom.m_timestamps.size(), 4, ());
  TEST_EQUAL(geom.m_lines[0], geom.m_lines[1], ());
  TEST_EQUAL(geom.m_lines[0], geom.m_lines[2], ());
  TEST_EQUAL(geom.m_lines[0], geom.m_lines[3], ());
  TEST_EQUAL(geom.m_timestamps[0], geom.m_timestamps[1], ());
  TEST_EQUAL(geom.m_timestamps[0], geom.m_timestamps[2], ());
  TEST_EQUAL(geom.m_timestamps[0], geom.m_timestamps[3], ());
}

UNIT_TEST(Kml_Track_Points_And_Timestamps_Sizes_Mismatch)
{
  kml::FileData dataFromFile;
  TEST_NO_THROW(
      {
        kml::DeserializerKml des(dataFromFile);
        FileReader reader(GetPlatform().TestsDataPathForFile("test_data/kml/track_with_timestamps_mismatch.kml"));
        des.Deserialize(reader);
      },
      ());
  TEST_EQUAL(dataFromFile.m_tracksData.size(), 1, ());
  auto const & geometry = dataFromFile.m_tracksData.front().m_geometry;
  TEST(!geometry.m_lines.empty(), ());
  TEST(!geometry.HasTimestamps(), ());
}

UNIT_TEST(Kml_Track_With_Non_Monotonic_Timestamps)
{
  std::string_view constexpr input = R"(<?xml version="1.0" encoding="UTF-8"?>
<kml xmlns="http://www.opengis.net/kml/2.2" xmlns:gx="http://www.google.com/kml/ext/2.2">
  <Placemark>
    <name>Unordered</name>
    <gx:Track>
      <when>2001-06-02T00:18:15Z</when>
      <when>2001-11-28T21:05:28Z</when>
      <when>2001-06-02T03:26:55Z</when>
      <gx:coord>-71.107628 42.430950 23</gx:coord>
      <gx:coord>-71.109236 42.431240 27</gx:coord>
      <gx:coord>-71.109942 42.434980 45</gx:coord>
    </gx:Track>
  </Placemark>
</kml>)";

  kml::FileData fData;
  TEST_NO_THROW({ kml::DeserializerKml(fData).Deserialize(MemReader(input)); }, ());
  kml::NormalizeImportedTracks(fData);

  TEST_EQUAL(fData.m_tracksData.size(), 1, ());
  auto const & geom = fData.m_tracksData[0].m_geometry;
  TEST_EQUAL(geom.m_lines.size(), 1, ());
  TEST_EQUAL(geom.m_lines[0].size(), 3, ());
  TEST(!geom.HasTimestamps(), ("Non-monotonic timestamps should be dropped"));
}

// https://github.com/organicmaps/organicmaps/issues/9290
UNIT_TEST(Kml_Import_OpenTracks)
{
  std::string_view constexpr input = R"(<?xml version="1.0" encoding="UTF-8"?>
<kml xmlns="http://earth.google.com/kml/2.2">
    <Placemark>
      <Track>
        <when/>
        <when>2010-05-28T01:02:01Z</when>
        <when>2010-05-28T01:02:59Z</when>
        <when>2010-05-28T01:02:03Z</when>
        <when>2010-05-28T01:02:04Z</when>
        <coord/>
        <coord>-122.205712 37.373288 152.000000</coord>
        <coord>Abra-cadabra</coord>
        <coord>-122.203572 37.374630 142.199997</coord>
        <coord/>
      </Track>
    </Placemark>
</kml>)";

  kml::FileData fData;
  TEST_NO_THROW({ kml::DeserializerKml(fData).Deserialize(MemReader(input)); }, ());

  {
    TEST_EQUAL(fData.m_tracksData.size(), 1, ());
    auto const & geom = fData.m_tracksData[0].m_geometry;
    TEST_EQUAL(geom.m_lines.size(), 1, ());
    TEST_EQUAL(geom.m_lines.size(), geom.m_timestamps.size(), ());
    TEST_EQUAL(geom.m_lines[0].size(), 2, ());
    TEST_EQUAL(geom.m_lines[0].size(), geom.m_timestamps[0].size(), ());
    TEST_EQUAL(geom.m_timestamps[0][0], base::StringToTimestamp("2010-05-28T01:02:01Z"), ());
    TEST_EQUAL(geom.m_timestamps[0][1], base::StringToTimestamp("2010-05-28T01:02:03Z"), ());
  }

  fData = {};
  TEST_NO_THROW(
      {
        kml::DeserializerKml des(fData);
        FileReader reader(GetPlatform().TestsDataPathForFile("test_data/kml/track_from_OpenTracks.kml"));
        des.Deserialize(reader);
      },
      ());

  {
    TEST_EQUAL(fData.m_tracksData.size(), 1, ());
    auto const & geom = fData.m_tracksData[0].m_geometry;
    TEST_EQUAL(geom.m_lines.size(), 1, ());
    TEST_EQUAL(geom.m_lines.size(), geom.m_timestamps.size(), ());
    TEST_GREATER(geom.m_lines[0].size(), 10, ());
  }
}

UNIT_TEST(Kml_BadTracks)
{
  std::string_view constexpr input = R"(<?xml version="1.0" encoding="UTF-8"?>
<kml xmlns="http://earth.google.com/kml/2.2">
    <Placemark>
      <Track>
        <when>2010-05-28T01:02:00Z</when>
        <coord>-122.205712 37.373288 152.000000</coord>
      </Track>
      <gx:Track>
        <gx:coord>9.42666332 52.94270656 95</gx:coord>
        <when>2022-12-25T13:12:01.914Z</when>
      </gx:Track>
      <gx:Track>
        <gx:coord>9.42666332 52.94270656 95</gx:coord>
        <when>2022-12-25T13:12:01.914Z</when>
        <gx:coord>9.42682572 52.94270115 94</gx:coord>
        <when>2022-12-25T13:12:36Z</when>
      </gx:Track>
    </Placemark>
</kml>)";

  kml::FileData fData;
  TEST_NO_THROW({ kml::DeserializerKml(fData).Deserialize(MemReader(input)); }, ());

  {
    TEST_EQUAL(fData.m_tracksData.size(), 1, ());
    auto const & geom = fData.m_tracksData[0].m_geometry;
    TEST_EQUAL(geom.m_lines.size(), 1, ());
    TEST_EQUAL(geom.m_lines.size(), geom.m_timestamps.size(), ());
    TEST_EQUAL(geom.m_lines[0].size(), 2, ());
    TEST_EQUAL(geom.m_lines[0].size(), geom.m_timestamps[0].size(), ());
  }
}

UNIT_TEST(Kml_InvalidTrackBeforeValidTrack)
{
  std::string_view constexpr input = R"(<?xml version="1.0" encoding="UTF-8"?>
<kml xmlns="http://www.opengis.net/kml/2.2" xmlns:gx="http://www.google.com/kml/ext/2.2">
  <Placemark>
    <gx:MultiTrack>
      <gx:Track>
        <when>2026-01-01T00:00:00Z</when>
        <gx:coord>181 47 0</gx:coord>
      </gx:Track>
      <gx:Track>
        <when>2026-01-01T00:00:01Z</when>
        <gx:coord>8 47 0</gx:coord>
        <when>2026-01-01T00:00:02Z</when>
        <gx:coord>8.1 47.1 0</gx:coord>
      </gx:Track>
    </gx:MultiTrack>
  </Placemark>
</kml>)";

  kml::FileData data;
  TEST_NO_THROW({ kml::DeserializerKml(data).Deserialize(MemReader(input)); }, ());
  TEST_EQUAL(data.m_tracksData.size(), 1, ());
  auto const & geometry = data.m_tracksData[0].m_geometry;
  TEST_EQUAL(geometry.m_lines.size(), 1, ());
  TEST_EQUAL(geometry.m_lines[0].size(), 2, ());
  TEST_EQUAL(geometry.m_timestamps[0].size(), 2, ());
}

// Google Earth Pro qualifies KML elements with a "kml:" prefix and binds mwm: to a namespace of its own.
UNIT_TEST(Kml_PrefixedKmlNamespace)
{
  std::string_view constexpr text = R"(<?xml version="1.0" encoding="UTF-8"?>
<kml:kml xmlns:kml="http://www.opengis.net/kml/2.2" xmlns:gx="http://www.google.com/kml/ext/2.2" xmlns:mwm="urn:undeclared-prefix:mwm">
  <kml:Document>
    <kml:Style id="s">
      <kml:IconStyle>
        <kml:color>FF5634F2</kml:color>
      </kml:IconStyle>
    </kml:Style>
    <kml:Placemark>
      <kml:name>Pin</kml:name>
      <kml:styleUrl>#s</kml:styleUrl>
      <kml:Point>
        <kml:coordinates>8,47</kml:coordinates>
      </kml:Point>
    </kml:Placemark>
    <kml:Placemark>
      <kml:name>Aurice</kml:name>
      <kml:ExtendedData>
        <mwm:localId>7</mwm:localId>
      </kml:ExtendedData>
      <gx:Track>
        <kml:when>2026-11-28T08:00:40Z</kml:when>
        <kml:when>2026-11-28T08:02:47Z</kml:when>
        <gx:coord>-0.603538 43.815213 74</gx:coord>
        <gx:coord>-0.603663 43.815239 72</gx:coord>
      </gx:Track>
    </kml:Placemark>
  </kml:Document>
</kml:kml>)";

  kml::FileData data;
  TEST_NO_THROW({ kml::DeserializerKml(data).Deserialize(MemReader(text)); }, ());

  TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
  auto const & bookmark = data.m_bookmarksData[0];
  TEST_EQUAL(kml::GetDefaultStr(bookmark.m_name), "Pin", ());
  TEST_EQUAL(bookmark.m_point, mercator::FromLatLon(47, 8), ());
  TEST_EQUAL(bookmark.m_color.m_predefinedColor, kml::PredefinedColor::None, ());
  TEST_EQUAL(bookmark.m_color.m_rgba, 0xF23456FFu, ());

  TEST_EQUAL(data.m_tracksData.size(), 1, ());
  auto const & track = data.m_tracksData[0];
  TEST_EQUAL(kml::GetDefaultStr(track.m_name), "Aurice", ());
  TEST_EQUAL(track.m_localId, 7, ());
  auto const & geometry = track.m_geometry;
  TEST_EQUAL(geometry.m_lines.size(), 1, ());
  TEST_EQUAL(geometry.m_lines[0].size(), 2, ());
  TEST_EQUAL(geometry.m_lines[0][1].GetPoint(), mercator::FromLatLon(43.815239, -0.603663), ());
  TEST_EQUAL(geometry.m_lines[0][1].GetAltitude(), 72, ());
  TEST_EQUAL(geometry.m_timestamps[0].size(), 2, ());
  TEST_EQUAL(geometry.m_timestamps[0][1], base::StringToTimestamp("2026-11-28T08:02:47Z"), ());

  // A rewrite by Python's ElementTree renames mwm: and keeps the placeholder namespace.
  std::string renamed(text);
  TEST(strings::ReplaceFirst(renamed, "xmlns:mwm=", "xmlns:ns1="), ());
  for (auto pos = renamed.find("mwm:"); pos != std::string::npos; pos = renamed.find("mwm:", pos))
    renamed.replace(pos, 4, "ns1:");
  kml::FileData renamedData;
  TEST_NO_THROW({ kml::DeserializerKml(renamedData).Deserialize(MemReader(renamed)); }, ());
  TEST_EQUAL(renamedData, data, ());
}

// Python's ElementTree writes every namespace with its own prefix: ns0 for KML, ns1 for mwm, ns2 for gx.
UNIT_TEST(Kml_RenamedNamespacePrefixes)
{
  // The inner ns0 is bound to another namespace: that element is not a placemark. The skipped compilation
  // must not leave its binding of ns0 behind.
  std::string_view constexpr text = R"(<?xml version="1.0" encoding="UTF-8"?>
<ns0:kml xmlns:ns0="http://www.opengis.net/kml/2.2" xmlns:ns1="https://omaps.app" xmlns:ns2="http://www.google.com/kml/ext/2.2">
  <ns0:Document>
    <ns0:ExtendedData>
      <ns1:compilation xmlns:ns0="urn:survey"/>
    </ns0:ExtendedData>
    <ns0:Placemark>
      <ns0:name>Depot</ns0:name>
      <ns0:ExtendedData>
        <ns0:Placemark xmlns:ns0="urn:survey"/>
        <ns1:minZoom>15</ns1:minZoom>
      </ns0:ExtendedData>
      <ns0:Point>
        <ns0:coordinates>8,47</ns0:coordinates>
      </ns0:Point>
    </ns0:Placemark>
    <ns0:Placemark>
      <ns0:name>Trip</ns0:name>
      <ns2:Track>
        <ns0:when>2026-11-28T08:00:40Z</ns0:when>
        <ns0:when>2026-11-28T08:02:47Z</ns0:when>
        <ns2:coord>-0.603538 43.815213 74</ns2:coord>
        <ns2:coord>-0.603663 43.815239 72</ns2:coord>
      </ns2:Track>
    </ns0:Placemark>
  </ns0:Document>
</ns0:kml>)";

  kml::FileData data;
  TEST_NO_THROW({ kml::DeserializerKml(data).Deserialize(MemReader(text)); }, ());

  TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
  auto const & bookmark = data.m_bookmarksData[0];
  TEST_EQUAL(kml::GetDefaultStr(bookmark.m_name), "Depot", ());
  TEST_EQUAL(bookmark.m_point, mercator::FromLatLon(47, 8), ());
  TEST_EQUAL(bookmark.m_minZoom, 15, ());

  TEST_EQUAL(data.m_tracksData.size(), 1, ());
  auto const & track = data.m_tracksData[0];
  TEST_EQUAL(kml::GetDefaultStr(track.m_name), "Trip", ());
  TEST_EQUAL(track.m_geometry.m_lines.size(), 1, ());
  TEST_EQUAL(track.m_geometry.m_lines[0].size(), 2, ());
  TEST_EQUAL(track.m_geometry.m_timestamps[0].size(), 2, ());
}

UNIT_TEST(Kml_OriginPointWithInvalidLine)
{
  std::string_view constexpr input = R"(<?xml version="1.0" encoding="UTF-8"?>
<kml xmlns="http://www.opengis.net/kml/2.2">
  <Placemark>
    <name>origin</name>
    <MultiGeometry>
      <Point><coordinates>0,0</coordinates></Point>
      <LineString><coordinates>181,47 182,48</coordinates></LineString>
    </MultiGeometry>
  </Placemark>
</kml>)";

  kml::FileData data;
  TEST_NO_THROW({ kml::DeserializerKml(data).Deserialize(MemReader(input)); }, ());
  TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
  TEST_EQUAL(data.m_bookmarksData[0].m_point, mercator::FromLatLon(0, 0), ());
}

UNIT_TEST(Kml_ToAltitude)
{
  std::pair<double, geometry::Altitude> constexpr kCases[] = {
      {0.0, 0},           {0.5, 1},           {-0.5, -1},     {12.4, 12},       {12.5, 13},       {12.6, 13},
      {-12.4, -12},       {-12.5, -13},       {-12.6, -13},   {32767.4, 32767}, {32767.6, 32767}, {-32767.4, -32767},
      {-32767.6, -32767}, {-32768.0, -32767}, {1e300, 32767}, {-1e300, -32767}};
  for (auto const & [altitude, expected] : kCases)
    TEST_EQUAL(kml::ToAltitude(altitude), expected, (altitude));
}

UNIT_TEST(Kml_AltitudeClamping)
{
  std::string_view constexpr input = R"(<?xml version="1.0" encoding="UTF-8"?>
<kml xmlns="http://www.opengis.net/kml/2.2">
  <Placemark>
    <LineString><coordinates>8.0,47.0,1e300 8.1,47.1,-1e300</coordinates></LineString>
  </Placemark>
</kml>)";

  kml::FileData data;
  TEST_NO_THROW({ kml::DeserializerKml(data).Deserialize(MemReader(input)); }, ());
  TEST_EQUAL(data.m_tracksData.size(), 1, ());
  auto const & line = data.m_tracksData[0].m_geometry.m_lines[0];
  TEST_EQUAL(line[0].GetAltitude(), std::numeric_limits<geometry::Altitude>::max(), ());
  TEST_EQUAL(line[1].GetAltitude(), geometry::kInvalidAltitude + 1, ());
}

UNIT_TEST(Kml_InvalidPointCoordinates)
{
  // Only placemarks with valid WGS84 coordinates produce bookmarks.
  std::string_view constexpr input = R"(<?xml version="1.0" encoding="UTF-8"?>
<kml xmlns="http://www.opengis.net/kml/2.2">
  <Placemark><name>far</name><Point><coordinates>181.0,47.0</coordinates></Point></Placemark>
  <Placemark><name>north</name><Point><coordinates>8.0,91.0</coordinates></Point></Placemark>
  <Placemark><name>ok</name><Point><coordinates>8.0,47.0</coordinates></Point></Placemark>
</kml>)";

  kml::FileData data;
  TEST_NO_THROW({ kml::DeserializerKml(data).Deserialize(MemReader(input)); }, ());
  TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
  TEST_EQUAL(kml::GetDefaultStr(data.m_bookmarksData[0].m_name), "ok", ());
  TEST_EQUAL(data.m_bookmarksData[0].m_point, mercator::FromLatLon(47.0, 8.0), ());
}

namespace
{
std::string WriteCDATA(std::string const & input)
{
  std::string buf;
  MemWriter<std::string> writer(buf);
  kml::SaveStringWithCDATA(writer, input);
  return buf;
}
}  // namespace

UNIT_TEST(SaveStringWithCDATA_EmptyString)
{
  TEST_EQUAL(WriteCDATA(""), "", ());
}

UNIT_TEST(SaveStringWithCDATA_PlainText)
{
  TEST_EQUAL(WriteCDATA("Hello World"), "Hello World", ());
}

UNIT_TEST(SaveStringWithCDATA_SpecialCharsWrappedInCDATA)
{
  TEST_EQUAL(WriteCDATA("a < b"), "<![CDATA[a < b]]>", ());
  TEST_EQUAL(WriteCDATA("Tom & Jerry"), "<![CDATA[Tom & Jerry]]>", ());
  TEST_EQUAL(WriteCDATA("<tag>"), "<![CDATA[<tag>]]>", ());
}

UNIT_TEST(SaveStringWithCDATA_TerminatorRoundTrip)
{
  TEST_EQUAL(WriteCDATA("a]]>b"), "<![CDATA[a]]]]><![CDATA[>b]]>", ());
  TEST_EQUAL(WriteCDATA("]]]>"), "<![CDATA[]]]]]><![CDATA[>]]>", ());
  TEST_EQUAL(WriteCDATA("]]>]]>"), "<![CDATA[]]]]><![CDATA[>]]]]><![CDATA[>]]>", ());
  for (std::string const name : {"]]>", "a]]>b", "]]]>", "]]>]]>", "<tag> & ]]> inside", "]]> & ]]>"})
  {
    kml::FileData data;
    TEST_NO_THROW(data = ParseKmlText(WrapKmlDoc(PointPlacemark("<name>" + WriteCDATA(name) + "</name>"))), ());
    TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
    TEST_EQUAL(kml::GetDefaultStr(data.m_bookmarksData.front().m_name), name, ());
  }
}

UNIT_TEST(SaveStringWithCDATA_InvalidXmlCharsStripped)
{
  // Control characters below 0x20 (except \t, \n, \r) should be removed.
  TEST_EQUAL(WriteCDATA(std::string("ab\x01\x02"
                                    "cd")),
             "abcd", ());
  TEST_EQUAL(WriteCDATA(std::string("\x03\x04\x05")), "", ());
}

UNIT_TEST(SaveStringWithCDATA_AllowedControlChars)
{
  // Tab (0x09), newline (0x0a), carriage return (0x0d) are valid XML 1.0 characters.
  TEST_EQUAL(WriteCDATA("a\tb\nc\rd"), "a\tb\nc\rd", ());
}

UNIT_TEST(SaveStringWithCDATA_MixedInvalidAndSpecial)
{
  // Invalid XML chars stripped, then <& triggers CDATA wrapping.
  TEST_EQUAL(WriteCDATA(std::string("\x01"
                                    "a < b")),
             "<![CDATA[a < b]]>", ());
}

UNIT_TEST(SaveStringWithCDATA_Utf8Preserved)
{
  TEST_EQUAL(WriteCDATA("Тестовая категория"), "Тестовая категория", ());
  TEST_EQUAL(WriteCDATA("日本語テスト"), "日本語テスト", ());
}

UNIT_TEST(SaveStringWithCDATA_AllInvalidBecomesEmpty)
{
  // String of only invalid chars becomes empty after stripping.
  TEST_EQUAL(WriteCDATA(std::string("\x01\x02\x03\x1F")), "", ());
}

UNIT_TEST(ExportStringLanguageFallbacks)
{
  auto const kDeLang = StringUtf8Multilang::GetLangIndex("de");
  auto const kRuLang = StringUtf8Multilang::GetLangIndex("ru");

  kml::LocalizableString value{{kRuLang, "Русский"}, {kDeLang, "Deutsch"}};
  TEST_EQUAL(kml::GetStringForExport(value), "Deutsch", ());

  value[StringUtf8Multilang::kEnglishCode] = "English";
  TEST_EQUAL(kml::GetStringForExport(value), "English", ());

  value[StringUtf8Multilang::kInternationalCode] = "International";
  TEST_EQUAL(kml::GetStringForExport(value), "International", ());

  value[StringUtf8Multilang::kDefaultCode] = "Default";
  TEST_EQUAL(kml::GetStringForExport(value), "Default", ());

  // Empty preferred entries do not hide a usable lower-priority value.
  value[StringUtf8Multilang::kDefaultCode].clear();
  TEST_EQUAL(kml::GetStringForExport(value), "International", ());

  // alt_name/old_name are OSM pseudo-names: a real language wins even with a higher code.
  kml::LocalizableString const pseudo{{StringUtf8Multilang::kOldNameCode, "Old"},
                                      {StringUtf8Multilang::kAltNameCode, "Alt"},
                                      {StringUtf8Multilang::GetLangIndex("hi"), "हिन्दी"}};
  TEST_EQUAL(kml::GetStringForExport(pseudo), "हिन्दी", ());

  // ...but they are still better than exporting nothing.
  kml::LocalizableString const onlyPseudo{{StringUtf8Multilang::kOldNameCode, "Old"},
                                          {StringUtf8Multilang::kAltNameCode, "Alt"}};
  TEST_EQUAL(kml::GetStringForExport(onlyPseudo), "Alt", ());
}

UNIT_TEST(DefaultLanguageBookmarkCustomNameFallback)
{
  auto const kDeLang = StringUtf8Multilang::GetLangIndex("de");
  auto const kRuLang = StringUtf8Multilang::GetLangIndex("ru");

  kml::BookmarkData bookmark;
  bookmark.m_name[kml::kDefaultLang] = "Original name";
  bookmark.m_customName[kRuLang] = "Любимое место";
  bookmark.m_customName[kDeLang] = "Lieblingsort";
  TEST_EQUAL(kml::GetPreferredBookmarkName(bookmark, "default"), "Lieblingsort", ());
}

namespace
{
// Round-trips a one-bookmark file with the given color through text KML and returns the re-parsed
// bookmark color.
kml::ColorData RoundTripBookmarkColor(kml::ColorData const & color)
{
  kml::FileData data;
  kml::BookmarkData bm;
  bm.m_point = mercator::FromLatLon(53.89, 27.55);
  bm.m_color = color;
  data.m_bookmarksData.push_back(std::move(bm));

  auto const text = SerializeKmlText(data);
  auto const parsed = ParseKmlText(text);
  TEST_EQUAL(parsed.m_bookmarksData.size(), 1, ());
  return parsed.m_bookmarksData.front().m_color;
}
}  // namespace

UNIT_TEST(Kml_LegacyStreamType)
{
  classificator::Load();
  auto data =
      ParseKmlText(WrapKmlDoc(PointPlacemark("<name>Saved stream</name>"
                                             "<ExtendedData xmlns:mwm=\"https://omaps.app\"><mwm:featureTypes>"
                                             "<mwm:value>waterway-stream-ephemeral</mwm:value>"
                                             "<mwm:value>waterway-stream-unknown</mwm:value>"
                                             "</mwm:featureTypes></ExtendedData>")));
  std::vector<uint32_t> const expectedTypes = {classif().GetTypeByPath({"waterway", "stream", "intermittent"})};
  TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
  TEST_EQUAL(data.m_bookmarksData.front().m_featureTypes, expectedTypes, ());

  auto const text = SerializeKmlText(data);
  TEST(text.find("waterway-stream-intermittent") != std::string::npos, ());
  TEST(text.find("waterway-stream-ephemeral") == std::string::npos, ());
  auto const parsed = ParseKmlText(text);
  TEST_EQUAL(parsed.m_bookmarksData.size(), 1, ());
  TEST_EQUAL(parsed.m_bookmarksData.front().m_featureTypes, expectedTypes, ());
}

UNIT_TEST(Kml_Export_NameWithoutPreferredLanguage)
{
  kml::FileData data;
  kml::BookmarkData bookmark;
  bookmark.m_point = mercator::FromLatLon(53.89, 27.55);
  bookmark.m_name[StringUtf8Multilang::GetLangIndex("ru")] = "Эрмитаж";
  bookmark.m_name[StringUtf8Multilang::GetLangIndex("de")] = "Eremitage";
  data.m_bookmarksData.push_back(std::move(bookmark));

  TEST(SerializeKmlText(data).find("<name>Eremitage</name>") != std::string::npos, ());
}

UNIT_TEST(Kml_RoundTrip_PromotesFallbackToDefaultLanguage)
{
  auto const kDeLang = StringUtf8Multilang::GetLangIndex("de");
  auto const kRuLang = StringUtf8Multilang::GetLangIndex("ru");

  kml::FileData data;
  data.m_categoryData.m_name[kDeLang] = "Kategorie";
  data.m_categoryData.m_name[kRuLang] = "Категория";
  data.m_categoryData.m_description[kDeLang] = "Kategoriebeschreibung";
  data.m_categoryData.m_description[kRuLang] = "Описание категории";

  kml::BookmarkData bookmark;
  bookmark.m_point = mercator::FromLatLon(53.89, 27.55);
  bookmark.m_name[kDeLang] = "Lesezeichen";
  bookmark.m_name[kRuLang] = "Метка";
  bookmark.m_description[kDeLang] = "Lesezeichenbeschreibung";
  bookmark.m_description[kRuLang] = "Описание метки";
  data.m_bookmarksData.push_back(std::move(bookmark));

  kml::TrackData track;
  track.m_name[kDeLang] = "Strecke";
  track.m_name[kRuLang] = "Трек";
  track.m_description[kDeLang] = "Streckenbeschreibung";
  track.m_description[kRuLang] = "Описание трека";
  track.m_layers.emplace_back();
  track.m_geometry.AddLine({{{45.9242, 56.8679}, 1}, {{45.2244, 56.2786}, 2}});
  track.m_geometry.AddTimestamps({});
  data.m_tracksData.push_back(std::move(track));

  auto const parsed = ParseKmlText(SerializeKmlText(data));
  TEST_EQUAL(parsed.m_bookmarksData.size(), 1, ());
  TEST_EQUAL(parsed.m_tracksData.size(), 1, ());

  // Plain KML elements have no metadata that distinguishes a deterministic projection from an
  // explicit default. The parser retains that projection as default and preserves both translations.
  auto const promoted =
      [=](kml::LocalizableString const & s, std::string const & expectedDe, std::string const & expectedRu)
  {
    TEST_EQUAL(s.size(), 3, ());
    TEST_EQUAL(kml::GetDefaultStr(s), expectedDe, ());
    TEST_EQUAL(s.at(kDeLang), expectedDe, ());
    TEST_EQUAL(s.at(kRuLang), expectedRu, ());
  };
  promoted(parsed.m_categoryData.m_name, "Kategorie", "Категория");
  promoted(parsed.m_categoryData.m_description, "Kategoriebeschreibung", "Описание категории");
  promoted(parsed.m_bookmarksData.front().m_name, "Lesezeichen", "Метка");
  promoted(parsed.m_bookmarksData.front().m_description, "Lesezeichenbeschreibung", "Описание метки");
  promoted(parsed.m_tracksData.front().m_name, "Strecke", "Трек");
  promoted(parsed.m_tracksData.front().m_description, "Streckenbeschreibung", "Описание трека");
}

UNIT_TEST(Kml_BookmarkColor_CustomRoundTrip)
{
  auto const custom = kml::MakeCustomBookmarkColorData(dp::Color(0x12, 0x34, 0x56, 0xFF));
  auto const result = RoundTripBookmarkColor(custom);
  TEST_EQUAL(result.m_predefinedColor, kml::PredefinedColor::None, ());
  TEST_EQUAL(result.m_rgba, custom.m_rgba, ());
}

UNIT_TEST(Kml_BookmarkColor_PresetStaysPreset)
{
  // Presets now also emit <color> in their <Style>; the reader must still treat them as presets.
  auto const result = RoundTripBookmarkColor({kml::PredefinedColor::Green, 0});
  TEST_EQUAL(result.m_predefinedColor, kml::PredefinedColor::Green, ());
  TEST_EQUAL(result.m_rgba, 0u, ());
}

UNIT_TEST(Kml_BookmarkColor_SharedCustomStyle)
{
  // Two bookmarks of the same custom color must share a single document-level <Style>.
  kml::FileData data;
  for (int i = 0; i < 2; ++i)
  {
    kml::BookmarkData bm;
    bm.m_point = mercator::FromLatLon(53.89 + i * 0.01, 27.55);
    bm.m_color = kml::MakeCustomBookmarkColorData(dp::Color(0x12, 0x34, 0x56, 0xFF));
    data.m_bookmarksData.push_back(std::move(bm));
  }
  auto const text = SerializeKmlText(data);

  std::string const styleId = "id=\"placemark-" + NumToHex(uint32_t{0x123456FF}) + "\"";
  size_t count = 0;
  for (size_t pos = text.find(styleId); pos != std::string::npos; pos = text.find(styleId, pos + 1))
    ++count;
  TEST_EQUAL(count, 1, ("A custom color must emit exactly one shared <Style>"));

  auto const parsed = ParseKmlText(text);
  TEST_EQUAL(parsed.m_bookmarksData.size(), 2, ());
  for (auto const & bm : parsed.m_bookmarksData)
  {
    TEST_EQUAL(bm.m_color.m_predefinedColor, kml::PredefinedColor::None, ());
    TEST_EQUAL(bm.m_color.m_rgba, 0x123456FFu, ());
  }
}

UNIT_TEST(Kml_BookmarkColor_OldFormatPresetImport)
{
  // Old OM / 3rd-party KML: styleUrl to a preset, no <color>.
  auto const data = ParseKmlText(WrapKmlDoc(PointPlacemark("<styleUrl>#placemark-blue</styleUrl>")));
  TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
  TEST_EQUAL(data.m_bookmarksData.front().m_color.m_predefinedColor, kml::PredefinedColor::Blue, ());
  TEST_EQUAL(data.m_bookmarksData.front().m_color.m_rgba, 0u, ());
}

UNIT_TEST(Kml_BookmarkColor_CustomImportVariants)
{
  uint32_t const kExpected = 0xF23456FFu;  // <color>FF5634F2</color> read as aabbggrr

  // Inline placemark IconStyle, no styleUrl.
  {
    auto const data =
        ParseKmlText(WrapKmlDoc(PointPlacemark("<Style><IconStyle><color>FF5634F2</color></IconStyle></Style>")));
    auto const & c = data.m_bookmarksData.front().m_color;
    TEST_EQUAL(c.m_predefinedColor, kml::PredefinedColor::None, ());
    TEST_EQUAL(c.m_rgba, kExpected, ());
  }

  // Document-level custom style referenced by styleUrl.
  {
    auto const data = ParseKmlText(WrapKmlDoc("<Style id=\"c\"><IconStyle><color>FF5634F2</color></IconStyle></Style>" +
                                              PointPlacemark("<styleUrl>#c</styleUrl>")));
    auto const & c = data.m_bookmarksData.front().m_color;
    TEST_EQUAL(c.m_predefinedColor, kml::PredefinedColor::None, ());
    TEST_EQUAL(c.m_rgba, kExpected, ());
  }

  // StyleMap -> custom IconStyle style.
  {
    auto const data =
        ParseKmlText(WrapKmlDoc("<Style id=\"c\"><IconStyle><color>FF5634F2</color></IconStyle></Style>"
                                "<StyleMap id=\"m\"><Pair><key>normal</key><styleUrl>#c</styleUrl></Pair></StyleMap>" +
                                PointPlacemark("<styleUrl>#m</styleUrl>")));
    auto const & c = data.m_bookmarksData.front().m_color;
    TEST_EQUAL(c.m_predefinedColor, kml::PredefinedColor::None, ());
    TEST_EQUAL(c.m_rgba, kExpected, ());
  }

  // StyleMap -> preset must remain a preset.
  {
    auto const data = ParseKmlText(
        WrapKmlDoc("<StyleMap id=\"m\"><Pair><key>normal</key><styleUrl>#placemark-red</styleUrl></Pair></StyleMap>" +
                   PointPlacemark("<styleUrl>#m</styleUrl>")));
    auto const & c = data.m_bookmarksData.front().m_color;
    TEST_EQUAL(c.m_predefinedColor, kml::PredefinedColor::Red, ());
    TEST_EQUAL(c.m_rgba, 0u, ());
  }
}

UNIT_TEST(Kml_BookmarkColor_NoIconLineColorBleed)
{
  // A single style with BOTH IconStyle and LineStyle. A point bookmark must read the icon color
  // (not the line color); a track must read the line color (not the icon color).
  std::string const styles =
      "<Style id=\"both\"><IconStyle><color>FF0000FF</color></IconStyle>"
      "<LineStyle><color>FF00FF00</color></LineStyle></Style>";
  std::string const pointBm = PointPlacemark("<styleUrl>#both</styleUrl>");
  std::string const track =
      "<Placemark><styleUrl>#both</styleUrl>"
      "<LineString><coordinates>27.55,53.89 27.56,53.90</coordinates></LineString></Placemark>";
  auto const data = ParseKmlText(WrapKmlDoc(styles + pointBm + track));

  TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
  auto const & bmColor = data.m_bookmarksData.front().m_color;
  TEST_EQUAL(bmColor.m_predefinedColor, kml::PredefinedColor::None, ());
  TEST_EQUAL(bmColor.m_rgba, 0xFF0000FFu, ("Bookmark must use the icon color, not the line color"));

  TEST_EQUAL(data.m_tracksData.size(), 1, ());
  TEST(!data.m_tracksData.front().m_layers.empty(), ());
  TEST_EQUAL(data.m_tracksData.front().m_layers.front().m_color.m_rgba, 0x00FF00FFu,
             ("Track must use the line color, not the icon color"));
}

UNIT_TEST(Kml_BookmarkColor_ForcedOpaqueAndTransparent)
{
  // Alpha < FF is forced opaque.
  {
    auto const data =
        ParseKmlText(WrapKmlDoc(PointPlacemark("<Style><IconStyle><color>0A0000FF</color></IconStyle></Style>")));
    auto const & c = data.m_bookmarksData.front().m_color;
    TEST_EQUAL(c.m_predefinedColor, kml::PredefinedColor::None, ());
    TEST_EQUAL(c.m_rgba, 0xFF0000FFu, ());
  }
  // Fully transparent zero => no custom color => default preset.
  {
    auto const data =
        ParseKmlText(WrapKmlDoc(PointPlacemark("<Style><IconStyle><color>00000000</color></IconStyle></Style>")));
    auto const & c = data.m_bookmarksData.front().m_color;
    TEST_EQUAL(c.m_predefinedColor, kml::PredefinedColor::Red, ());
    TEST_EQUAL(c.m_rgba, 0u, ());
  }
}

UNIT_TEST(Kml_BookmarkColor_KmbCustomRoundTrip)
{
  classificator::Load();
  kml::FileData data;
  kml::BookmarkData bm;
  bm.m_point = mercator::FromLatLon(53.89, 27.55);
  bm.m_color = kml::MakeCustomBookmarkColorData(dp::Color(0x12, 0x34, 0x56, 0xFF));
  data.m_bookmarksData.push_back(std::move(bm));

  std::vector<uint8_t> buffer;
  {
    kml::binary::SerializerKml ser(data);
    MemWriter<decltype(buffer)> sink(buffer);
    ser.Serialize(sink);
  }
  kml::FileData parsed;
  {
    kml::binary::DeserializerKml des(parsed);
    MemReader reader(buffer.data(), buffer.size());
    des.Deserialize(reader);
  }
  TEST_EQUAL(parsed.m_bookmarksData.size(), 1, ());
  TEST_EQUAL(parsed.m_bookmarksData.front().m_color.m_predefinedColor, kml::PredefinedColor::None, ());
  TEST_EQUAL(parsed.m_bookmarksData.front().m_color.m_rgba, 0x123456FFu, ());
}

UNIT_TEST(Kml_VisibilityFalse)
{
  // KML booleans are xsd:boolean: "false" is hidden like "0".
  auto const data =
      ParseKmlText(WrapKmlDoc("<visibility>false</visibility>" + PointPlacemark("<visibility>false</visibility>")));
  TEST(!data.m_categoryData.m_visible, ());
  TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
  TEST(!data.m_bookmarksData[0].m_visible, ());
}

UNIT_TEST(Kml_MinZoomOfOnePlacemark)
{
  auto const data = ParseKmlText(WrapKmlDoc(
      PointPlacemark("<ExtendedData xmlns:mwm=\"https://omaps.app\"><mwm:minZoom>15</mwm:minZoom></ExtendedData>") +
      PointPlacemark("")));
  TEST_EQUAL(data.m_bookmarksData.size(), 2, ());
  TEST_EQUAL(data.m_bookmarksData[0].m_minZoom, 15, ());
  TEST_EQUAL(data.m_bookmarksData[1].m_minZoom, 1, ());
}

UNIT_TEST(Kml_StyleDocumentElement)
{
  auto const data = ParseKmlText(R"(<Style id="s"><IconStyle><color>FF5634F2</color></IconStyle></Style>)");
  TEST(data.m_bookmarksData.empty(), ());
}

// Saved KML must stay readable with special characters in attribute values and the image URL.
UNIT_TEST(Kml_Serialization_Text_EscapedValues)
{
  kml::FileData data;
  data.m_categoryData.m_authorId = "a&\"<b\t\n\r";
  data.m_categoryData.m_authorName = "Ann";
  data.m_categoryData.m_imageUrl = "https://omaps.app/i?a=1&b=<2>";
  data.m_categoryData.m_properties[R"(A&"<B)"] = "v";
  // A reader normalizes the whitespace of an attribute to spaces.
  data.m_categoryData.m_properties["X\nY"] = "1";
  data.m_categoryData.m_properties["X Y"] = "2";

  auto const parsed = ParseKmlText(SerializeKmlText(data));
  TEST_EQUAL(parsed.m_categoryData.m_authorId, data.m_categoryData.m_authorId, ());
  TEST_EQUAL(parsed.m_categoryData.m_imageUrl, data.m_categoryData.m_imageUrl, ());
  TEST_EQUAL(parsed.m_categoryData.m_properties, data.m_categoryData.m_properties, ());
}

// Expat defers a long token, like an escaped attribute, until the input is final.
UNIT_TEST(Kml_Serialization_Text_LongAttribute)
{
  auto data = ParseKmlText(WrapKmlDoc(
      R"(<ExtendedData xmlns:m="https://omaps.app"><m:properties><m:value key=')" + std::string(5000, '"') +
      R"('>v</m:value></m:properties></ExtendedData><Placemark><Point><coordinates>8,47</coordinates></Point></Placemark>)"));
  TEST_EQUAL(data.m_bookmarksData.size(), 1, ());
  TEST_EQUAL(ParseKmlText(SerializeKmlText(data)), data, ());
}

UNIT_TEST(Kml_TrackStyleUrl)
{
  std::string const greenStyle =
      "<Style id=\"s\"><LineStyle><color>FF00FF00</color><width>11</width></LineStyle></Style>";
  auto const getLayers = [](std::string const & styles, std::string const & placemarkStyle)
  {
    auto const data = ParseKmlText(
        WrapKmlDoc(styles + "<Placemark>" + placemarkStyle +
                   "<LineString><coordinates>27.55,53.89 27.56,53.90</coordinates></LineString></Placemark>"));
    TEST_EQUAL(data.m_tracksData.size(), 1, ());
    return data.m_tracksData[0].m_layers;
  };

  // The normal style of a StyleMap gives both the color and the width.
  {
    auto const layers =
        getLayers(greenStyle + "<StyleMap id=\"m\"><Pair><key>normal</key><styleUrl>#s</styleUrl></Pair></StyleMap>",
                  "<styleUrl>#m</styleUrl>");
    TEST_EQUAL(layers.size(), 1, ());
    TEST_EQUAL(layers[0].m_color.m_rgba, 0x00FF00FFu, ());
    TEST_EQUAL(layers[0].m_lineWidth, 11, ());
  }

  // A transparent color of a shared style gets the visible fallback, like an inline one.
  {
    auto const layers =
        getLayers("<Style id=\"s\"><LineStyle><color>0000FF00</color></LineStyle></Style>", "<styleUrl>#s</styleUrl>");
    TEST_EQUAL(layers.size(), 1, ());
    TEST_EQUAL(layers[0].m_color.m_rgba, kml::kDefaultTrackColor, ());
  }

  // An inline LineStyle overrides the shared style, it is not one more layer.
  {
    auto const layers =
        getLayers(greenStyle, "<styleUrl>#s</styleUrl><Style><LineStyle><color>FF0000FF</color></LineStyle></Style>");
    TEST_EQUAL(layers.size(), 1, ());
    TEST_EQUAL(layers[0].m_color.m_rgba, 0xFF0000FFu, ());
    TEST_EQUAL(layers[0].m_lineWidth, 11, ());
  }
}

UNIT_TEST(Kml_StyleMapWithInlineStyles)
{
  // The normal style is used by the id of the map. The highlight one must not leak into the next placemark.
  std::string const styleMap =
      "<StyleMap id=\"m\">"
      "<Pair><key>normal</key><Style><IconStyle><color>FF00FF00</color></IconStyle>"
      "<LineStyle><color>FF00FF00</color><width>11</width></LineStyle></Style></Pair>"
      "<Pair><key>highlight</key><Style><IconStyle><color>FFFF0000</color></IconStyle>"
      "<LineStyle><color>FFFF0000</color><width>13</width></LineStyle></Style></Pair>"
      "</StyleMap>";
  auto const data = ParseKmlText(
      WrapKmlDoc(styleMap + PointPlacemark("") + PointPlacemark("<styleUrl>#m</styleUrl>") +
                 "<Placemark><styleUrl>#m</styleUrl>"
                 "<LineString><coordinates>27.55,53.89 27.56,53.90</coordinates></LineString></Placemark>"));

  TEST_EQUAL(data.m_bookmarksData.size(), 2, ());
  TEST_EQUAL(data.m_bookmarksData[0].m_color.m_predefinedColor, kml::PredefinedColor::Red, ());
  TEST_EQUAL(data.m_bookmarksData[0].m_color.m_rgba, 0u, ());
  TEST_EQUAL(data.m_bookmarksData[1].m_color.m_predefinedColor, kml::PredefinedColor::None, ());
  TEST_EQUAL(data.m_bookmarksData[1].m_color.m_rgba, 0x00FF00FFu, ());

  TEST_EQUAL(data.m_tracksData.size(), 1, ());
  auto const & layers = data.m_tracksData[0].m_layers;
  TEST_EQUAL(layers.size(), 1, ());
  TEST_EQUAL(layers[0].m_color.m_rgba, 0x00FF00FFu, ());
  TEST_EQUAL(layers[0].m_lineWidth, 11, ());
}

// Attributes belong to their element, also when it has no text.
UNIT_TEST(Kml_AttributesOfEmptyElements)
{
  kml::FileData data;
  data.m_categoryData.m_authorId = "writer-only-id";
  TEST_EQUAL(ParseKmlText(SerializeKmlText(data)).m_categoryData.m_authorId, "writer-only-id", ());

  auto const parsed = ParseKmlText(WrapKmlDoc(R"(<Style id="s"/>
<ExtendedData xmlns:mwm="https://omaps.app"><mwm:author>Ann</mwm:author></ExtendedData>
<Placemark>
  <ExtendedData xmlns:mwm="https://omaps.app"><mwm:properties><mwm:value key="k"></mwm:value></mwm:properties></ExtendedData>
  <Point><coordinates>8,47</coordinates></Point>
</Placemark>
<Placemark>
  <ExtendedData xmlns:mwm="https://omaps.app"><mwm:properties><mwm:value>v</mwm:value></mwm:properties></ExtendedData>
  <Point><coordinates>8,47</coordinates></Point>
</Placemark>)"));
  TEST_EQUAL(parsed.m_categoryData.m_authorName, "Ann", ());
  TEST(parsed.m_categoryData.m_authorId.empty(), ());
  TEST_EQUAL(parsed.m_bookmarksData.size(), 2, ());
  TEST(parsed.m_bookmarksData[1].m_properties.empty(), ());
}

#include "testing/testing.hpp"

#include "track_analyzing/temporary_file.hpp"
#include "track_analyzing/track_archive_reader.hpp"

#include "tracking/archive.hpp"

#include "coding/file_reader.hpp"
#include "coding/hex.hpp"
#include "coding/writer.hpp"
#include "coding/zip_creator.hpp"
#include "coding/zlib.hpp"

#include <iterator>
#include <string>
#include <vector>

namespace track_analyzing::details
{
std::string ParseString(std::string const & str, std::string const & delimiter, size_t & offset);
bool HasZipSignature(std::string const & binaryData);
}  // namespace track_analyzing::details

namespace track_archive_reader_tests
{
using namespace std;
using namespace track_analyzing;
using namespace track_analyzing::details;

using Deflate = coding::ZLib::Deflate;

template <typename Pack>
string ZipTrack(vector<Pack> const & points, string const & filename)
{
  using Traits = tracking::TraitsPacket<Pack>;
  string payload;
  MemWriter writer(payload);
  // Only the first point stores absolute coordinates and time.
  Traits::Write(writer, points.front(), false /* isDelta */);
  for (size_t i = 1; i < points.size(); ++i)
    Traits::Write(writer, Traits::GetDelta(points[i], points[i - 1]), true /* isDelta */);

  Deflate deflate(Deflate::Format::ZLib, Deflate::Level::BestSpeed);
  string compressed;
  TEST(deflate(payload, back_inserter(compressed)), (filename));
  TemporaryFile track;
  track.WriteData(compressed);
  TemporaryFile zip;
  TEST(CreateZipFromFiles({track.GetFilePath()}, {filename}, zip.GetFilePath(), CompressionLevel::NoCompression),
       (filename));
  string bytes;
  FileReader(zip.GetFilePath()).ReadAsString(bytes);
  return bytes;
}

UNIT_TEST(UnpackTrackArchiveDataTest)
{
  using traffic::SpeedGroup;
  vector<tracking::Packet> const pedestrian = {{55.270, 37.400, 1577826000}, {55.271, 37.399, 1577826003}};
  vector<tracking::PacketCar> const car = {{pedestrian.front(), SpeedGroup::G1}, {pedestrian.back(), SpeedGroup::G4}};

  // The importer accepts both plain ZIP and multipart uploads.
  auto const record = [](string const & user, string const & body)
  { return user + "\t1\t1577826010\t" + to_string(body.size()) + "\t" + ToHex(body) + "\n"; };
  auto const log = record("car", ZipTrack(car, "1_1577826000_0.track")) +
                   record("walk",
                          "------boundary\r\n"
                          "Content-Disposition: form-data; name=\"file\"; filename=\"1_1577826000_1.track.zip\"\r\n"
                          "Content-Type: application/zip\r\n\r\n" +
                              ZipTrack(pedestrian, "1_1577826000_1.track") + "\r\n------boundary--\r\n");

  Deflate deflate(Deflate::Format::GZip, Deflate::Level::BestSpeed);
  string compressed;
  TEST(deflate(log, back_inserter(compressed)), ());
  TemporaryFile logFile;
  logFile.WriteData(compressed);
  UserToTrack tracks;
  TrackArchiveReader().ParseUserTracksFromFile(logFile.GetFilePath(), tracks);

  auto const check = [&](string const & user, SpeedGroup first, SpeedGroup last)
  {
    TEST(tracks.contains(user), (user));
    auto const & track = tracks.at(user);
    TEST_EQUAL(track.size(), 2, (user));
    TEST_EQUAL(track.front().m_timestamp, 1577826000, (user));
    TEST_EQUAL(track.back().m_timestamp, 1577826003, (user));
    TEST(track.front().m_latLon.EqualDxDy({55.270, 37.400}, 1e-6), (user));
    TEST(track.back().m_latLon.EqualDxDy({55.271, 37.399}, 1e-6), (user));
    TEST_EQUAL(track.front().m_traffic, static_cast<uint8_t>(first), (user));
    TEST_EQUAL(track.back().m_traffic, static_cast<uint8_t>(last), (user));
  };
  check("car", SpeedGroup::G1, SpeedGroup::G4);
  check("walk", SpeedGroup::Unknown, SpeedGroup::Unknown);
}

UNIT_TEST(ParseStringTest)
{
  string const str("--token\r\nLine1\r\nMulti\nline\r\nPrefix\rline\r\n\r\n--token--\r\n");
  string const delimiter("\r\n");
  size_t offset = 0;

  TEST_EQUAL(ParseString(str, delimiter, offset), "--token", ());
  TEST_EQUAL(ParseString(str, delimiter, offset), "Line1", ());
  TEST_EQUAL(ParseString(str, delimiter, offset), "Multi\nline", ());
  TEST_EQUAL(ParseString(str, delimiter, offset), "Prefix\rline", ());
  TEST_EQUAL(ParseString(str, delimiter, offset), "", ());
  TEST_EQUAL(ParseString(str, delimiter, offset), "--token--", ());
  TEST_EQUAL(offset, str.size(), ());

  TEST_EQUAL(ParseString(str, delimiter, offset), "", ());
  TEST_EQUAL(offset, str.size(), ());

  TEST_EQUAL(ParseString(str, delimiter, offset), "", ());
  TEST_EQUAL(offset, str.size(), ());
}

UNIT_TEST(ParseFullStringTest)
{
  string const str("no delimiter");
  string const delimiter("\r\n");
  size_t offset = 0;

  TEST_EQUAL(ParseString(str, delimiter, offset), str, ());
  TEST_EQUAL(offset, str.size(), ());
}

UNIT_TEST(CheckZipSignatureTest)
{
  string const zipLikeContent("\x50\x4b\x03\x04\x00\x00\x00\x00");
  TEST_EQUAL(HasZipSignature(zipLikeContent), true, ());

  string const nonzipContent("------1599512558929\r\n------1599512558929--\r\n");
  TEST_EQUAL(HasZipSignature(nonzipContent), false, ());

  TEST(!HasZipSignature("yes"), ());
}

}  // namespace track_archive_reader_tests

#include "testing/testing.hpp"

#include <cstdint>
#include <memory>
#include <string>

#include <zstd.h>

namespace zstd_test
{
// "Organic Maps " repeated 32 times, compressed with zstd --check --stream-size=416.
uint8_t constexpr kFrame[] = {0x28, 0xb5, 0x2f, 0xfd, 0x64, 0xa0, 0x00, 0xa5, 0x00, 0x00, 0x68, 0x4f,
                              0x72, 0x67, 0x61, 0x6e, 0x69, 0x63, 0x20, 0x4d, 0x61, 0x70, 0x73, 0x20,
                              0x01, 0x00, 0x90, 0xa0, 0xce, 0x2f, 0x17, 0x51, 0x14, 0x69};

std::string ExpectedText()
{
  std::string expected;
  for (int i = 0; i < 32; ++i)
    expected += "Organic Maps ";
  return expected;
}

UNIT_TEST(Zstd_Decompress)
{
  TEST_EQUAL(ZSTD_versionNumber(), ZSTD_VERSION_NUMBER, ());
  auto const expected = ExpectedText();
  std::string output(expected.size(), '\0');
  auto const size = ZSTD_decompress(output.data(), output.size(), kFrame, sizeof(kFrame));
  TEST_EQUAL(size, expected.size(), ());
  TEST_EQUAL(output, expected, ());
  TEST(ZSTD_isError(ZSTD_decompress(output.data(), output.size(), kFrame, sizeof(kFrame) - 1)), ());
  TEST(ZSTD_isError(ZSTD_decompress(output.data(), output.size() - 1, kFrame, sizeof(kFrame))), ());
}

UNIT_TEST(Zstd_Streaming)
{
  std::unique_ptr<ZSTD_DStream, decltype(&ZSTD_freeDStream)> stream(ZSTD_createDStream(), &ZSTD_freeDStream);
  TEST(stream, ());
  TEST(!ZSTD_isError(ZSTD_initDStream(stream.get())), ());
  auto const expected = ExpectedText();
  std::string output(expected.size(), '\0');
  ZSTD_outBuffer out{output.data(), output.size(), 0};
  // Split the header, compressed block and checksum across calls.
  for (size_t i = 0; i < sizeof(kFrame); ++i)
  {
    ZSTD_inBuffer in{kFrame + i, 1, 0};
    auto const remaining = ZSTD_decompressStream(stream.get(), &out, &in);
    TEST(!ZSTD_isError(remaining), (i));
    TEST_EQUAL(in.pos, in.size, (i));
    TEST_EQUAL(remaining == 0, i + 1 == sizeof(kFrame), (i));
  }
  TEST_EQUAL(out.pos, output.size(), ());
  TEST_EQUAL(output, expected, ());
}
}  // namespace zstd_test

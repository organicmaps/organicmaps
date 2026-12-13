#include "mwm_diff/diff.hpp"

#include "coding/file_reader.hpp"
#include "coding/file_writer.hpp"
#include "coding/internal/file_data.hpp"
#include "coding/reader.hpp"
#include "coding/write_to_sink.hpp"
#include "coding/writer.hpp"
#include "coding/zlib.hpp"

#include "base/assert.hpp"
#include "base/cancellable.hpp"
#include "base/logging.hpp"
#include "base/scope_guard.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <vector>

#include "3party/bsdiff-courgette/bsdiff/bsdiff.h"

namespace
{
enum Version
{
  // Format Version 0: bsdiff+zlib.
  VERSION_V0 = 0,
  VERSION_LATEST = VERSION_V0
};

bool MakeDiffVersion0(FileReader & oldReader, FileReader & newReader, FileWriter & diffFileWriter)
{
  std::vector<uint8_t> deflatedDiffBuf;
  {
    std::vector<uint8_t> diffBuf;
    MemWriter<std::vector<uint8_t>> diffMemWriter(diffBuf);

    auto const status = bsdiff::CreateBinaryPatch(oldReader, newReader, diffMemWriter);

    if (status != bsdiff::BSDiffStatus::OK)
    {
      LOG(LERROR, ("Could not create patch with bsdiff:", status));
      return false;
    }

    using Deflate = coding::ZLib::Deflate;
    Deflate deflate(Deflate::Format::ZLib, Deflate::Level::BestCompression);

    // Compression: output ≤ input
    deflatedDiffBuf.reserve(diffBuf.size());
    deflate(diffBuf.data(), diffBuf.size(), std::back_inserter(deflatedDiffBuf));
  }
  // A basic header that holds only version.
  WriteToSink(diffFileWriter, static_cast<uint32_t>(VERSION_V0));
  diffFileWriter.Write(deflatedDiffBuf.data(), deflatedDiffBuf.size());

  return true;
}

using generator::mwm_diff::DiffApplicationResult;

DiffApplicationResult InflatePatch(ReaderSource<FileReader> & source, base::Cancellable const & cancellable,
                                   size_t maxInflatedSize, std::vector<uint8_t> & patch)
{
  z_stream stream{};
  if (inflateInit(&stream) != Z_OK)
    return DiffApplicationResult::Failed;
  SCOPE_GUARD(end, [&] { inflateEnd(&stream); });

  std::array<uint8_t, 32 * 1024> input;
  std::array<uint8_t, 32 * 1024> output;
  // A growing buffer can temporarily hold two large copies of the patch.
  patch.reserve(maxInflatedSize);
  for (;;)
  {
    if (cancellable.IsCancelled())
      return DiffApplicationResult::Cancelled;
    if (stream.avail_in == 0 && source.Size() != 0)
    {
      stream.avail_in = static_cast<uInt>(std::min<uint64_t>(input.size(), source.Size()));
      source.Read(input.data(), stream.avail_in);
      stream.next_in = input.data();
    }

    stream.next_out = output.data();
    stream.avail_out = static_cast<uInt>(output.size());
    int const status = inflate(&stream, Z_NO_FLUSH);
    if (status != Z_OK && status != Z_STREAM_END)
      return DiffApplicationResult::Failed;

    auto const size = output.size() - stream.avail_out;
    if (size > maxInflatedSize - patch.size())
    {
      LOG(LWARNING, ("Map patch exceeds its decompression budget", maxInflatedSize));
      return DiffApplicationResult::Failed;
    }
    patch.insert(patch.end(), output.begin(), output.begin() + size);
    if (status == Z_STREAM_END)
      return source.Size() == 0 && stream.avail_in == 0 ? DiffApplicationResult::Ok : DiffApplicationResult::Failed;
  }
}

DiffApplicationResult ApplyDiffVersion0(FileReader & oldReader, base::FileData & newWriter,
                                        ReaderSource<FileReader> & diffFileSource,
                                        base::Cancellable const & cancellable, size_t maxInflatedSize)
{
  std::vector<uint8_t> patch;
  auto const inflated = InflatePatch(diffFileSource, cancellable, maxInflatedSize, patch);
  if (inflated != DiffApplicationResult::Ok)
    return inflated;

  // Patch streams are downloaded input and can end before a control record is complete.
  MemReaderWithExceptions diffMemReader(patch.data(), patch.size());
  auto const status = bsdiff::ApplyBinaryPatch(oldReader, newWriter, diffMemReader, cancellable);

  if (status == bsdiff::BSDiffStatus::CANCELLED)
  {
    LOG(LDEBUG, ("Diff application has been cancelled"));
    return DiffApplicationResult::Cancelled;
  }

  if (status == bsdiff::BSDiffStatus::OK)
    return DiffApplicationResult::Ok;

  LOG(LWARNING, ("Could not apply map patch:", status));
  return DiffApplicationResult::Failed;
}
}  // namespace

namespace generator
{
namespace mwm_diff
{
bool MakeDiff(std::string const & oldMwmPath, std::string const & newMwmPath, std::string const & diffPath)
{
  try
  {
    FileReader oldReader(oldMwmPath);
    FileReader newReader(newMwmPath);
    FileWriter diffFileWriter(diffPath);

    switch (VERSION_LATEST)
    {
    case VERSION_V0: return MakeDiffVersion0(oldReader, newReader, diffFileWriter);
    default: LOG(LERROR, ("Making mwm diffs with diff format version", VERSION_LATEST, "is not implemented"));
    }
  }
  catch (Reader::Exception const & e)
  {
    LOG(LERROR, ("Could not open file when creating a patch:", e.Msg()));
    return false;
  }
  catch (Writer::Exception const & e)
  {
    LOG(LERROR, ("Could not open file when creating a patch:", e.Msg()));
    return false;
  }

  return false;
}

DiffApplicationResult ApplyDiff(std::string const & oldMwmPath, std::string const & newMwmPath,
                                std::string const & diffPath, base::Cancellable const & cancellable,
                                size_t maxInflatedSize)
{
  try
  {
    FileReader oldReader(oldMwmPath);
    FileReader diffFileReader(diffPath);

    ReaderSource<FileReader> diffFileSource(diffFileReader);
    if (diffFileSource.Size() < sizeof(uint32_t))
      return DiffApplicationResult::Failed;
    auto const version = ReadPrimitiveFromSource<uint32_t>(diffFileSource);

    if (version != VERSION_V0)
      return DiffApplicationResult::Failed;

    // Flush explicitly so a failed write cannot throw again during unwinding.
    base::FileData output(newMwmPath, base::FileData::Op::WRITE_TRUNCATE);
    auto const result = ApplyDiffVersion0(oldReader, output, diffFileSource, cancellable, maxInflatedSize);
    if (result == DiffApplicationResult::Ok)
      output.Flush();
    return result;
  }
  catch (Reader::SizeException const & e)
  {
    LOG(LWARNING, ("Invalid patch size:", e.Msg()));
    return DiffApplicationResult::Failed;
  }
  catch (Reader::Exception const & e)
  {
    LOG(LWARNING, ("Cannot read map patch inputs:", e.Msg()));
  }
  catch (Writer::Exception const & e)
  {
    LOG(LWARNING, ("Cannot write map patch output:", e.Msg()));
  }

  return DiffApplicationResult::Failed;
}

std::string DebugPrint(DiffApplicationResult result)
{
  switch (result)
  {
  case DiffApplicationResult::Ok: return "Ok";
  case DiffApplicationResult::Failed: return "Failed";
  case DiffApplicationResult::Cancelled: return "Cancelled";
  }
  UNREACHABLE();
}
}  // namespace mwm_diff
}  // namespace generator

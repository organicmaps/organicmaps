#include "storage/storage_helpers.hpp"

#include "storage/country_info_getter.hpp"
#include "storage/storage.hpp"

#include "platform/platform.hpp"

#include "coding/blake3.hpp"

#include "std/target_os.hpp"

namespace storage
{
bool IsPointCoveredByDownloadedMaps(m2::PointD const & position, Storage const & storage,
                                    CountryInfoGetter const & countryInfoGetter)
{
  return storage.IsNodeDownloaded(countryInfoGetter.GetRegionCountryId(position));
}

bool IsDownloadFailed(Status status)
{
  return status == Status::DownloadFailed || status == Status::OutOfMemFailed || status == Status::UnknownError;
}

bool IsEnoughSpaceForDownload(MwmSize mwmSize)
{
  MwmSize constexpr kDownloadSpaceReserve = 10 * 1024 * 1024;
  return GetPlatform().GetWritableStorageStatus(mwmSize + kDownloadSpaceReserve) ==
         Platform::TStorageStatus::STORAGE_OK;
}

bool IsEnoughSpaceForDownload(CountryId const & countryId, Storage const & storage)
{
  // The exact bytes still to fetch: an out-of-date map is re-downloaded in FULL while
  // its old file stays on disk until the swap, so no local-size discount applies.
  return IsEnoughSpaceForDownload(storage.GetDownloadSize({countryId}));
}

bool IsEnoughSpaceForUpdate(CountryId const & countryId, Storage const & storage)
{
  Storage::UpdateInfo updateInfo;
  if (!storage.GetUpdateInfo(countryId, updateInfo))
    return false;

#if defined(OMIM_OS_IPHONE)
  // Background downloads can all land before Storage registers any of them.
  return IsEnoughSpaceForDownload(updateInfo.m_totalSpaceInBytes);
#else
  // Every individual file must fit before starting a serial batch.
  return IsEnoughSpaceForDownload(updateInfo.m_maxFileSpaceInBytes);
#endif
}

downloader::DownloadStatus ValidateDownloadedFile(std::string const & path, std::string const & expectedHash)
{
  return coding::Blake3::CalculateMwmBase64(path) == expectedHash ? downloader::DownloadStatus::Completed
                                                                  : downloader::DownloadStatus::FailedIntegrityCheck;
}

m2::RectD CalcLimitRect(CountryId const & countryId, Storage const & storage,
                        CountryInfoGetter const & countryInfoGetter)
{
  m2::RectD boundingBox;
  auto const accumulator = [&countryInfoGetter, &boundingBox](CountryId const & descendantId, bool groupNode)
  {
    if (!groupNode)
      boundingBox.Add(countryInfoGetter.GetLimitRectForLeaf(descendantId));
  };

  storage.ForEachInSubtree(countryId, accumulator);

  ASSERT(boundingBox.IsValid(), ());
  return boundingBox;
}

MwmSize GetRemoteSize(diffs::DiffsDataSource const & diffsDataSource, platform::CountryFile const & file)
{
  uint64_t size;
  if (diffsDataSource.SizeFor(file.GetName(), size))
    return size;
  return file.GetRemoteSize();
}
}  // namespace storage

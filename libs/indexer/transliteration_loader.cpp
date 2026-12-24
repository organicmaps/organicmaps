#include "indexer/transliteration_loader.hpp"

#include "platform/platform.hpp"

#include "coding/internal/file_data.hpp"
#include "coding/transliteration.hpp"
#include "coding/zip_reader.hpp"

#include "base/exception.hpp"
#include "base/file_name_utils.hpp"
#include "base/logging.hpp"

#include <unicode/utypes.h>

#include <mutex>
#include <string>

namespace
{
char constexpr kICUDataFile[] = U_ICUDATA_NAME ".dat";

void RemoveOldICUData(std::string const & writableDir, std::string const & current)
{
  Platform::FilesList entries;
  Platform::GetFilesByRegExp(writableDir, R"(^icudt[0-9]+l\.dat(\.[0-9]+)?$)", entries);
  for (auto const & name : entries)
  {
    if (name == current)
      continue;

    auto const path = base::JoinPath(writableDir, name);
    if (name.ends_with(".dat"))
    {
      Platform::RemoveFileIfExists(path);
      continue;
    }

    // Only remove files owned by the ICU cache.
    auto const file = base::JoinPath(path, base::FilenameWithoutExt(name));
    Platform::RemoveFileIfExists(file);
    Platform::RemoveFileIfExists(file + ".tmp");
    Platform::RmDir(path);
  }
}

bool UnpackICUData(std::string const & apkPath, std::string const & asset, std::string const & dataPath)
{
  auto const tmp = dataPath + ".tmp";
  ZipFileReader::UnzipFile(apkPath, asset, tmp);
  if (base::RenameFileX(tmp, dataPath))
    return true;
  base::DeleteFileX(tmp);
  return false;
}
}  // namespace

std::string PrepareICUDataFromApk(std::string const & apkPath, std::string const & writableDir)
{
  std::string cacheName;
  try
  {
    std::string const asset = std::string("assets/") + kICUDataFile;
    ZipFileReader const entry(apkPath, asset);

    // ICU requires the versioned file name. Put the CRC in its parent to detect same-size updates.
    cacheName = std::string(kICUDataFile) + "." + std::to_string(entry.Crc32());
    auto const cacheDir = base::JoinPath(writableDir, cacheName);
    auto const dataPath = base::JoinPath(cacheDir, kICUDataFile);
    uint64_t size;
    if (Platform::GetFileSizeByFullPath(dataPath, size) && size == entry.UncompressedSize())
      return cacheDir;

    if (Platform::MkDirRecursively(cacheDir) && UnpackICUData(apkPath, asset, dataPath))
    {
      RemoveOldICUData(writableDir, cacheName);
      return cacheDir;
    }
  }
  catch (RootException const & e)
  {
    LOG(LWARNING, ("Cannot unpack ICU data", e.Msg()));
  }

  // A full disk can prevent an update. Keep using a complete cache for the same ICU major.
  Platform::FilesList caches;
  Platform::GetFilesByRegExp(writableDir, "^" U_ICUDATA_NAME R"(\.dat\.[0-9]+$)", caches);
  for (auto const & name : caches)
    if (name != cacheName && Platform::IsFileExistsByFullPath(base::JoinPath(writableDir, name, kICUDataFile)))
      return base::JoinPath(writableDir, name);
  return writableDir;
}

void InitTransliterationInstanceWithDefaultDirs()
{
#if defined(OMIM_OS_ANDROID)
  // Search also calls this for each string with hiragana. Check the APK only once per process.
  static std::once_flag once;
  std::call_once(once, []
  {
    auto const & pl = GetPlatform();
    Transliteration::Instance().Init(PrepareICUDataFromApk(pl.ResourcesDir(), pl.WritableDir()));
  });
#else
  Transliteration::Instance().Init(GetPlatform().ResourcesDir());
#endif
}

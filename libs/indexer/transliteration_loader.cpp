#include "indexer/transliteration_loader.hpp"

#include "platform/platform.hpp"

#include "coding/transliteration.hpp"
#include "coding/zip_reader.hpp"

#include "base/exception.hpp"
#include "base/file_name_utils.hpp"
#include "base/logging.hpp"

#include <mutex>
#include <string>

void InitTransliterationInstanceWithDefaultDirs()
{
  Platform const & pl = GetPlatform();

#if defined(OMIM_OS_ANDROID)
  // This function is called for every search string with hiragana, and opening the APK is slow.
  static std::once_flag unpackOnce;
  std::call_once(unpackOnce, [&pl]
  {
    char const kICUDataFile[] = "icudt78l.dat";
    try
    {
      // The file name depends only on the ICU version, so compare sizes to replace data from an older app.
      std::string const fileInZip = std::string("assets/") + kICUDataFile;
      std::string const dataPath = base::JoinPath(pl.WritableDir(), kICUDataFile);
      uint64_t size;
      if (!Platform::GetFileSizeByFullPath(dataPath, size) ||
          size != ZipFileReader(pl.ResourcesDir(), fileInZip).UncompressedSize())
        ZipFileReader::UnzipFile(pl.ResourcesDir(), fileInZip, dataPath);
    }
    catch (RootException const & e)
    {
      LOG(LWARNING, ("Can't get transliteration data file \"", kICUDataFile, "\", reason:", e.Msg()));
    }
  });
  Transliteration::Instance().Init(pl.WritableDir());
#else
  Transliteration::Instance().Init(pl.ResourcesDir());
#endif
}

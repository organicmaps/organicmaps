#include "indexer/transliteration_loader.hpp"

#include "platform/platform.hpp"

#include "coding/transliteration.hpp"
#include "coding/zip_reader.hpp"

#include "base/exception.hpp"
#include "base/file_name_utils.hpp"
#include "base/logging.hpp"

#include <string>

#if defined(OMIM_OS_ANDROID)
#include <unicode/utypes.h>
#endif

void InitTransliterationInstanceWithDefaultDirs()
{
  Platform const & pl = GetPlatform();

#if defined(OMIM_OS_ANDROID)
  char constexpr kICUDataFile[] = U_ICUDATA_NAME ".dat";
  auto const dataPath = base::JoinPath(pl.WritableDir(), kICUDataFile);
  if (!pl.IsFileExistsByFullPath(dataPath))
  {
    try
    {
      ZipFileReader::UnzipFile(pl.ResourcesDir(), std::string("assets/") + kICUDataFile, dataPath);
    }
    catch (RootException const & e)
    {
      LOG(LWARNING, ("Cannot unpack ICU data", dataPath, e.Msg()));
    }
  }
  Transliteration::Instance().Init(pl.WritableDir());
#else
  Transliteration::Instance().Init(pl.ResourcesDir());
#endif
}

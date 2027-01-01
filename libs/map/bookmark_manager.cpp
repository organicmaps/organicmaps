#include "map/bookmark_manager.hpp"
#include "base/assert.hpp"
#include "map/bookmark_helpers.hpp"
#include "map/gps_tracker.hpp"
#include "map/search_api.hpp"
#include "map/track_mark.hpp"
#include "map/user_mark.hpp"
#include "map/user_mark_id_storage.hpp"

#include "kml/serdes_common.hpp"

#include "drape_frontend/drape_engine.hpp"
#include "drape_frontend/selection_shape.hpp"
#include "drape_frontend/visual_params.hpp"

#include "platform/localization.hpp"
#include "platform/platform.hpp"
#include "platform/preferred_languages.hpp"
#include "platform/settings.hpp"

#include "geometry/mercator.hpp"

#include "coding/file_reader.hpp"
#include "coding/file_writer.hpp"
#include "coding/internal/file_data.hpp"
#include "coding/serdes_json.hpp"
#include "coding/zip_creator.hpp"

#include "base/file_name_utils.hpp"
#include "base/macros.hpp"
#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <chrono>
#include <limits>
#include <unordered_set>

namespace
{
std::string const kLastEditedBookmarkCategory = "LastBookmarkCategory";
std::string const kLastEditedBookmarkColor = "LastBookmarkColor";
// Custom last-edited color (RGBA). Separate from the legacy predefined key above so old/new
// clients stay forward/backward compatible: absent => 0 => no custom color.
std::string const kLastEditedBookmarkColorRGBA = "LastBookmarkColorRGBA";
std::string const kMetadataFileName = "bm.json";
std::string const kSortingTypeProperty = "sortingType";
std::string const kLargestBookmarkSymbolName = "bookmark-default-m";
size_t const kMinCommonTypesCount = 3;
double const kNearDistanceInMeters = 20 * 1000.0;
double const kMyPositionTrackSnapInMeters = 20.0;

std::string_view const kKMZMimeType = "application/vnd.google-earth.kmz";
std::string_view const kGPXMimeType = "application/gpx+xml";
std::string_view const kGeoJsonMimeType = "application/geo+json";

class FindMarkFunctor
{
public:
  FindMarkFunctor(UserMark const ** mark, double & minD, m2::AnyRectD const & rect)
    : m_mark{mark}
    , m_minD{minD}
    , m_rect{rect}
    , m_globalCenter{rect.GlobalCenter()}
  {}

  void operator()(UserMark const * mark)
  {
    m2::PointD const & org = mark->GetPivot();
    if (m_rect.IsPointInside(org))
    {
      double const minDCandidate = m_globalCenter.SquaredLength(org);
      if (minDCandidate < m_minD)
      {
        *m_mark = mark;
        m_minD = minDCandidate;
      }
    }
  }

  UserMark const ** m_mark;
  double & m_minD;
  m2::AnyRectD const & m_rect;
  m2::PointD m_globalCenter;
};

std::string GetFileNameForExport(BookmarkManager::KMLDataCollectionPtr::element_type::value_type const & kmlToShare)
{
  // Same name resolution as the exported file content, so a category named in one language only
  // is not shared under its on-disk file name.
  std::string fileName =
      RemoveInvalidSymbols(std::string{kml::GetStringForExport(kmlToShare.second->m_categoryData.m_name)});
  if (fileName.empty())
    fileName = base::GetNameFromFullPathWithoutExt(kmlToShare.first);
  return TruncateToValidFileName(std::move(fileName));
}

std::string CategoryFileName(BookmarkCategory const & category)
{
  return base::FileNameFromFullPath(category.GetFileName());
}

BookmarkManager::SharingResult ExportSingleFileKml(
    BookmarkManager::KMLDataCollectionPtr::element_type::value_type const & kmlToShare)
{
  std::string const fileName = GetFileNameForExport(kmlToShare);

  auto const filePath = base::JoinPath(GetPlatform().TmpDir(), fileName + std::string{kKmlExtension});
  SCOPE_GUARD(fileGuard, std::bind(&base::DeleteFileX, filePath));

  auto const categoryId = kmlToShare.second->m_categoryData.m_id;

  if (!SaveKmlFileSafe(*kmlToShare.second, filePath, FileType::Kml))
    return {{categoryId}, BookmarkManager::SharingResult::Code::FileError, "Bookmarks file does not exist."};

  auto tmpFilePath = base::JoinPath(GetPlatform().TmpDir(), fileName + std::string{kKmzExtension});

  if (!CreateZipFromFiles({filePath}, tmpFilePath))
    return {{categoryId}, BookmarkManager::SharingResult::Code::ArchiveError, "Could not create archive."};

  return {{categoryId}, std::move(tmpFilePath), kKMZMimeType};
}

BookmarkManager::SharingResult ExportSingleFileGpx(
    BookmarkManager::KMLDataCollectionPtr::element_type::value_type const & kmlToShare)
{
  std::string const fileName = GetFileNameForExport(kmlToShare);
  auto filePath = base::JoinPath(GetPlatform().TmpDir(), fileName + std::string{kGpxExtension});
  auto const categoryId = kmlToShare.second->m_categoryData.m_id;
  if (!SaveKmlFileSafe(*kmlToShare.second, filePath, FileType::Gpx))
    return {{categoryId}, BookmarkManager::SharingResult::Code::FileError, "Bookmarks file does not exist."};
  return {{categoryId}, std::move(filePath), kGPXMimeType};
}

BookmarkManager::SharingResult ExportSingleFileGeoJson(
    BookmarkManager::KMLDataCollectionPtr::element_type::value_type const & kmlToShare)
{
  std::string const fileName = GetFileNameForExport(kmlToShare);
  auto filePath = base::JoinPath(GetPlatform().TmpDir(), fileName + std::string(kGeoJsonExtension));
  auto const categoryId = kmlToShare.second->m_categoryData.m_id;
  if (!SaveKmlFileSafe(*kmlToShare.second, filePath, FileType::GeoJson))
    return {{categoryId}, BookmarkManager::SharingResult::Code::FileError, "Could not export the list as GeoJSON."};
  return {{categoryId}, std::move(filePath), kGeoJsonMimeType};
}

std::string BuildIndexFile(std::vector<std::string> const & filesForIndex)
{
  std::string const filePath = base::JoinPath(GetPlatform().TmpDir(), "doc.kml");
  FileWriter fileWriter(filePath);
  std::string content =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<kml xmlns=\"http://earth.google.com/kml/2.0\">\n"
      "<Document>\n"
      "<name>Organic Maps Bookmarks and Tracks</name>\n";
  for (auto const & fileName : filesForIndex)
  {
    content.append("<NetworkLink><name>");
    content.append(base::GetNameFromFullPathWithoutExt(fileName));
    content.append("</name><Link><href>");
    content.append(fileName);
    content.append("</href></Link></NetworkLink>\n");
  }
  content.append(
      "</Document>\n"
      "</kml>");
  fileWriter.Write(content.c_str(), content.length());
  return filePath;
}

BookmarkManager::SharingResult ExportMultipleFiles(BookmarkManager::KMLDataCollectionPtr collection)
{
  auto const kmzFileName = "OrganicMapsBackup_" + std::to_string(base::GenerateYYMMDD(time(nullptr)));
  auto kmzFilePath = base::JoinPath(GetPlatform().TmpDir(), kmzFileName + std::string{kKmzExtension});
  auto const filesDir = "files/";
  kml::GroupIdCollection categoriesIds;
  for (auto const & kmlToExport : *collection)
    categoriesIds.push_back(kmlToExport.second->m_categoryData.m_id);
  std::vector<std::string> filesInArchive;
  std::vector<std::string> pathsForArchive;

  SCOPE_GUARD(deleteFileGuard, [&pathsForArchive]()
  {
    for (auto const & path : pathsForArchive)
      base::DeleteFileX(path);
  });

  int suffix = 1;
  for (auto const & kmlToExport : *collection)
  {
    std::string fileName = base::FilenameWithoutExt(GetFileNameForExport(kmlToExport));
    if (!strings::IsASCIIString(fileName))
      fileName = "OrganicMaps_" + std::to_string(suffix++);
    auto const kmlPath = base::JoinPath(GetPlatform().TmpDir(), fileName + std::string{kKmlExtension});
    auto const filePathInArchive = filesDir + fileName + std::string{kKmlExtension};
    if (!SaveKmlFileSafe(*kmlToExport.second, kmlPath, FileType::Kml))
      continue;
    pathsForArchive.push_back(kmlPath);
    filesInArchive.push_back(filePathInArchive);
  }
  std::string indexFilePath;
  try
  {
    indexFilePath = BuildIndexFile(filesInArchive);
  }
  catch (Writer::WriteException const & e)
  {
    LOG(LERROR, ("Error creating index file ", indexFilePath, " error ", e.Msg(), " cause ", e.what()));
    return {std::move(categoriesIds), BookmarkManager::SharingResult::Code::ArchiveError, "Could not create archive."};
  }
  filesInArchive.insert(filesInArchive.begin(), "doc.kml");
  pathsForArchive.insert(pathsForArchive.begin(), indexFilePath);
  if (!CreateZipFromFiles(pathsForArchive, filesInArchive, kmzFilePath))
    return {std::move(categoriesIds), BookmarkManager::SharingResult::Code::ArchiveError, "Could not create archive."};
  return {std::move(categoriesIds), std::move(kmzFilePath), kKMZMimeType};
}

BookmarkManager::SharingResult GetFileForSharing(BookmarkManager::KMLDataCollectionPtr collection, FileType fileType)
{
  if (collection->size() > 1)
    return ExportMultipleFiles(collection);
  switch (fileType)
  {
  case FileType::Kml: return ExportSingleFileKml(collection->front());
  case FileType::Gpx: return ExportSingleFileGpx(collection->front());
  case FileType::GeoJson: return ExportSingleFileGeoJson(collection->front());
  default:
    LOG(LERROR, ("Unexpected file type", fileType));
    return {{collection->front().second->m_categoryData.m_id},
            BookmarkManager::SharingResult::Code::FileError,
            "Unexpected file type"};
  }
}

std::string ToString(BookmarkManager::SortingType type)
{
  switch (type)
  {
  case BookmarkManager::SortingType::ByTime: return "ByTime";
  case BookmarkManager::SortingType::ByType: return "ByType";
  case BookmarkManager::SortingType::ByDistance: return "ByDistance";
  case BookmarkManager::SortingType::ByName: return "ByName";
  }
  UNREACHABLE();
}

bool GetSortingType(std::string const & typeStr, BookmarkManager::SortingType & type)
{
  if (typeStr == ToString(BookmarkManager::SortingType::ByTime))
    type = BookmarkManager::SortingType::ByTime;
  else if (typeStr == ToString(BookmarkManager::SortingType::ByType))
    type = BookmarkManager::SortingType::ByType;
  else if (typeStr == ToString(BookmarkManager::SortingType::ByDistance))
    type = BookmarkManager::SortingType::ByDistance;
  else if (typeStr == ToString(BookmarkManager::SortingType::ByName))
    type = BookmarkManager::SortingType::ByName;
  else
    return false;
  return true;
}

kml::Timestamp FileModificationTimestamp(std::string const & fullFilePath)
{
  auto const t = Platform::GetFileModificationTime(fullFilePath);
  if (t > 0)
    return kml::TimestampClock::from_time_t(t);
  LOG(LWARNING, ("GetFileModificationTime failed for", fullFilePath, "- using current time"));
  return kml::TimestampClock::now();
}

kml::Timestamp TimestampSortKey(kml::Timestamp const & timestamp)
{
  return kml::IsEqual(timestamp, kml::Timestamp{}) ? kml::Timestamp::min() : timestamp;
}

template <typename T>
void SortByTimestamp(std::vector<T> & items)
{
  std::ranges::stable_sort(items, std::ranges::greater{},
                           [](T const & item) { return TimestampSortKey(item.m_timestamp); });
}

template <typename T>
std::vector<decltype(T::m_id)> CollectIds(std::vector<T> const & items)
{
  std::vector<decltype(T::m_id)> ids;
  ids.reserve(items.size());
  for (auto const & item : items)
    ids.push_back(item.m_id);
  return ids;
}
}  // namespace

BookmarkManager::BookmarkManager(Callbacks && callbacks)
  : m_callbacks(std::move(callbacks))
  , m_changesTracker(this)
  , m_bookmarksChangesTracker(this)
  , m_drapeChangesTracker(this)
  , m_needTeardown(false)
{
  ASSERT(m_callbacks.m_getStringsBundle != nullptr, ());

  m_userMarkLayers.reserve(UserMark::USER_MARK_TYPES_COUNT - 1);
  for (uint32_t i = 1; i < UserMark::USER_MARK_TYPES_COUNT; ++i)
    m_userMarkLayers.emplace_back(std::make_unique<UserMarkLayer>(static_cast<UserMark::Type>(i)));

  m_selectionMark = CreateUserMark<StaticMarkPoint>(m2::PointD{});
  m_myPositionMark = CreateUserMark<MyPositionMarkPoint>(m2::PointD{});

  m_trackInfoMarkId = CreateUserMark<TrackInfoMark>(m2::PointD{})->GetId();
}

BookmarkManager::EditSession BookmarkManager::GetEditSession()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return EditSession(*this);
}

UserMark const * BookmarkManager::GetMark(kml::MarkId markId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (IsBookmark(markId))
    return GetBookmark(markId);
  return GetUserMark(markId);
}

UserMark const * BookmarkManager::GetUserMark(kml::MarkId markId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto it = m_userMarks.find(markId);
  return (it != m_userMarks.end()) ? it->second.get() : nullptr;
}

UserMark * BookmarkManager::GetUserMarkForEdit(kml::MarkId markId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto it = m_userMarks.find(markId);
  if (it != m_userMarks.end())
  {
    m_changesTracker.OnUpdateMark(markId);
    return it->second.get();
  }
  return nullptr;
}

void BookmarkManager::DeleteUserMark(kml::MarkId markId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(!IsBookmark(markId), ());
  auto it = m_userMarks.find(markId);
  CHECK(it != m_userMarks.end(), ());
  auto const groupId = it->second->GetGroupId();
  GetGroup(groupId)->DetachUserMark(markId);
  m_changesTracker.OnDeleteMark(markId);
  m_userMarks.erase(it);
}

Bookmark * BookmarkManager::CreateBookmark(kml::BookmarkData && bmData)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return AddBookmark(std::make_unique<Bookmark>(std::move(bmData)));
}

Bookmark * BookmarkManager::CreateBookmark(kml::BookmarkData && bmData, kml::MarkGroupId groupId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  Bookmark * bookmark;

  // Recover the bookmark from the recently deleted.
  // The recently deleted bookmark exists only when it was deleted from the Place Page screen.
  if (m_recentlyDeletedBookmark)
  {
    bookmark = AddBookmark(std::move(m_recentlyDeletedBookmark));
    ResetRecentlyDeletedBookmark();

    if (HasBmCategory(bookmark->GetGroupId()))
      groupId = bookmark->GetGroupId();

    // The bookmark should be detached from the previous group before attaching to the new one.
    bookmark->Detach();
  }
  else
  {
    bmData.m_timestamp = kml::TimestampClock::now();
    bmData.m_viewportScale = static_cast<uint8_t>(df::GetZoomLevel(m_viewport.GetScale()));

    bookmark = CreateBookmark(std::move(bmData));
  }
  bookmark->Attach(groupId);

  auto * group = GetBmCategory(groupId);
  group->AttachUserMark(bookmark->GetId());
  m_changesTracker.OnAttachBookmark(bookmark->GetId(), groupId);
  group->SetIsVisible(true);

  SetLastEditedBmCategory(groupId);
  SetLastEditedBmColor(bookmark->GetData().m_color);

  return bookmark;
}

Bookmark const * BookmarkManager::GetBookmark(kml::MarkId markId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto it = m_bookmarks.find(markId);
  return (it != m_bookmarks.end()) ? it->second.get() : nullptr;
}

Bookmark * BookmarkManager::GetBookmarkForEdit(kml::MarkId markId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto it = m_bookmarks.find(markId);
  if (it == m_bookmarks.end())
    return nullptr;

  auto const groupId = it->second->GetGroupId();
  if (groupId != kml::kInvalidMarkGroupId)
    m_changesTracker.OnUpdateMark(markId);

  return it->second.get();
}

void BookmarkManager::AttachBookmark(kml::MarkId bmId, kml::MarkGroupId catId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  GetBookmarkForEdit(bmId)->Attach(catId);
  GetGroup(catId)->AttachUserMark(bmId);
  m_changesTracker.OnAttachBookmark(bmId, catId);
}

void BookmarkManager::DetachBookmark(kml::MarkId bmId, kml::MarkGroupId catId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  GetBookmarkForEdit(bmId)->Detach();
  DetachUserMark(bmId, catId);
}

void BookmarkManager::DeleteBookmark(kml::MarkId bmId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(IsBookmark(bmId), ());

  auto const it = m_bookmarks.find(bmId);
  CHECK(it != m_bookmarks.end(), ());

  auto const groupId = it->second->GetGroupId();
  CHECK_NOT_EQUAL(groupId, kml::kInvalidMarkGroupId, ());

  DetachUserMark(bmId, groupId);
  m_changesTracker.OnDeleteMark(bmId);

  m_recentlyDeletedBookmark = std::move(it->second);
  m_bookmarks.erase(it);
}

void BookmarkManager::ResetRecentlyDeletedBookmark()
{
  m_recentlyDeletedBookmark.reset();
}

size_t BookmarkManager::GetRecentlyDeletedCategoriesCount() const
{
  Platform::FilesList files;
  Platform::GetFilesByExt(GetTrashDirectory(), kKmlExtension, files);
  return files.size();
}

BookmarkManager::KMLDataCollectionPtr BookmarkManager::GetRecentlyDeletedCategories()
{
  auto collection = std::make_shared<KMLDataCollection>();
  auto const directory = GetTrashDirectory();
  Platform::FilesList files;
  Platform::GetFilesByExt(directory, kKmlExtension, files);
  collection->reserve(files.size());
  for (auto const & file : files)
  {
    auto path = base::JoinPath(directory, file);
    auto data = LoadKmlFile(path, FileType::Kml);
    if (!data)
    {
      // Trashed files must remain recoverable and deletable even when their contents cannot be parsed.
      data = std::make_unique<kml::FileData>();
      kml::SetDefaultStr(data->m_categoryData.m_name, base::GetNameFromFullPathWithoutExt(file));
    }
    collection->emplace_back(std::move(path), std::move(data));
  }
  return collection;
}

bool BookmarkManager::IsRecentlyDeletedCategory(std::string const & filePath) const
{
  return filePath.find(GetTrashDirectory()) != std::string::npos;
}

void BookmarkManager::RecoverRecentlyDeletedCategoriesAtPaths(std::vector<std::string> const & filePaths)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  for (auto const & deletedFilePath : filePaths)
  {
    CHECK(IsRecentlyDeletedCategory(deletedFilePath),
          ("The category at path", deletedFilePath, "should be in the trash."));
    CHECK(Platform::IsFileExistsByFullPath(deletedFilePath), ("File should exist to be recovered.", deletedFilePath));
    auto recoveredFilePath =
        GenerateValidAndUniqueFilePath(base::GetNameFromFullPathWithoutExt(deletedFilePath), FileType::Kml);
    base::MoveFileX(deletedFilePath, recoveredFilePath);
    LOG(LINFO, ("Recently deleted category at", deletedFilePath, "is recovered"));
    ReloadBookmark(recoveredFilePath);
  }
}

void BookmarkManager::DeleteRecentlyDeletedCategoriesAtPaths(std::vector<std::string> const & deletedFilePaths)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  for (auto const & deletedFilePath : deletedFilePaths)
  {
    CHECK(IsRecentlyDeletedCategory(deletedFilePath),
          ("The category at path", deletedFilePath, "should be in the trash."));
    base::DeleteFileX(deletedFilePath);
    LOG(LINFO, ("Recently deleted category at", deletedFilePath, "is deleted"));
  }
}

void BookmarkManager::DetachUserMark(kml::MarkId bmId, kml::MarkGroupId catId)
{
  GetGroup(catId)->DetachUserMark(bmId);
  m_changesTracker.OnDetachBookmark(bmId, catId);
}

Track * BookmarkManager::CreateTrack(kml::TrackData && trackData)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return AddTrack(std::make_unique<Track>(std::move(trackData)));
}

Track const * BookmarkManager::GetTrack(kml::TrackId trackId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (m_tempRelationTrack && m_tempRelationTrack->GetId() == trackId)
    return m_tempRelationTrack.get();
  auto it = m_tracks.find(trackId);
  return (it != m_tracks.end()) ? it->second.get() : nullptr;
}

Track * BookmarkManager::GetTrackForEdit(kml::TrackId trackId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto it = m_tracks.find(trackId);
  if (it == m_tracks.end())
    return nullptr;

  auto const groupId = it->second->GetGroupId();
  if (groupId != kml::kInvalidTrackId)
    m_changesTracker.OnUpdateLine(trackId);

  return it->second.get();
}

kml::AreaData const * BookmarkManager::GetArea(kml::AreaId areaId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const it = m_areas.find(areaId);
  return it == m_areas.end() ? nullptr : &it->second.m_data;
}

kml::AreaIdSet const & BookmarkManager::GetAreaIds(kml::MarkGroupId groupId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return GetGroup(groupId)->GetUserAreas();
}

kml::MarkGroupId BookmarkManager::GetAreaGroupId(kml::AreaId areaId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const it = m_areas.find(areaId);
  return it == m_areas.end() ? kml::kInvalidMarkGroupId : it->second.m_groupId;
}

m2::RectD BookmarkManager::GetAreaRect(kml::AreaId areaId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const * area = GetArea(areaId);
  CHECK(area, (areaId));
  m2::RectD rect;
  for (auto const & polygon : area->m_polygons)
  {
    ASSERT_GREATER_OR_EQUAL(polygon.m_outer.size(), 3, (areaId));
    for (auto const & point : polygon.m_outer)
      rect.Add(mercator::FromLatLon(point.m_latLon));
    // Holes may lie outside their shell.
    for (auto const & hole : polygon.m_holes)
      for (auto const & point : hole)
        rect.Add(mercator::FromLatLon(point.m_latLon));
  }
  return rect;
}

kml::AreaData * BookmarkManager::GetAreaForEdit(kml::AreaId areaId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const it = m_areas.find(areaId);
  if (it == m_areas.end())
    return nullptr;
  m_changesTracker.OnUpdateArea(areaId);
  return &it->second.m_data;
}

void BookmarkManager::SetAreaParams(kml::AreaId areaId, std::optional<std::string> const & name,
                                    std::optional<std::string> const & description, dp::Color color)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const it = m_areas.find(areaId);
  CHECK(it != m_areas.end(), (areaId));
  auto & area = it->second.m_data;
  auto const setText = [](kml::LocalizableString & text, std::optional<std::string> const & value)
  {
    if (!value)
      return;
    text.clear();
    kml::SetDefaultStr(text, *value);
  };
  setText(area.m_name, name);
  setText(area.m_description, description);
  // The renderer draws no texts of an area, so they are saved without sending its geometry again.
  if (name || description)
    GetBmCategory(it->second.m_groupId)->SetDirty(true /* updateModificationDate */);
  // Recoloring paints the outline too, so an edit of the name alone keeps a fill and an outline of different colors.
  if (GetAreaColor(area.m_style) != color)
    SetAreaColor(GetAreaForEdit(areaId)->m_style, color);
}

void BookmarkManager::AttachArea(kml::AreaId areaId, kml::MarkGroupId groupId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const it = m_areas.find(areaId);
  CHECK(it != m_areas.end(), (areaId));
  ASSERT_EQUAL(it->second.m_groupId, kml::kInvalidMarkGroupId, (areaId));
  it->second.m_groupId = groupId;
  GetBmCategory(groupId)->AttachArea(areaId);
}

void BookmarkManager::DetachArea(kml::AreaId areaId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const it = m_areas.find(areaId);
  CHECK(it != m_areas.end(), (areaId));
  GetBmCategory(it->second.m_groupId)->DetachArea(areaId);
  it->second.m_groupId = kml::kInvalidMarkGroupId;
}

void BookmarkManager::DeleteArea(kml::AreaId areaId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  DetachArea(areaId);
  m_changesTracker.OnDeleteArea(areaId);
  m_areas.erase(areaId);
}

void BookmarkManager::MoveArea(kml::AreaId areaId, kml::MarkGroupId newGroupId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  DetachArea(areaId);
  AttachArea(areaId, newGroupId);
  // A hidden category doesn't have its areas in the drape engine, so the moved area is sent again.
  m_changesTracker.OnUpdateArea(areaId);

  SetLastEditedBmCategory(newGroupId);
}

void BookmarkManager::SetAreaVisibility(kml::AreaId areaId, bool visible)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const * area = GetArea(areaId);
  if (area == nullptr || area->m_visible == visible)
    return;
  GetAreaForEdit(areaId)->m_visible = visible;
}

void BookmarkManager::MoveTrack(kml::TrackId trackID, kml::MarkGroupId curGroupID, kml::MarkGroupId newGroupID)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  DetachTrack(trackID, curGroupID);
  AttachTrack(trackID, newGroupID);
  m_changesTracker.OnUpdateLine(trackID);

  SetLastEditedBmCategory(newGroupID);
}

void BookmarkManager::AttachTrack(kml::TrackId trackId, kml::MarkGroupId groupId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto it = m_tracks.find(trackId);
  CHECK(it != m_tracks.end(), ());
  it->second->Attach(groupId);
  GetBmCategory(groupId)->AttachTrack(trackId);
}

void BookmarkManager::DetachTrack(kml::TrackId trackId, kml::MarkGroupId groupId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto it = m_tracks.find(trackId);
  it->second->Detach();
  GetBmCategory(groupId)->DetachTrack(trackId);
}

void BookmarkManager::DeleteTrack(kml::TrackId trackId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  DeleteTrackSelectionMark(trackId);
  auto it = m_tracks.find(trackId);
  CHECK(it != m_tracks.end(), ());
  auto const groupId = it->second->GetGroupId();
  if (groupId != kml::kInvalidMarkGroupId)
    GetBmCategory(groupId)->DetachTrack(trackId);
  m_changesTracker.OnDeleteLine(trackId);
  m_tracks.erase(it);
}

void BookmarkManager::GetDirtyGroups(kml::GroupIdSet & dirtyGroups) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  for (auto const & group : m_userMarkLayers)
  {
    if (!group->IsDirty())
      continue;
    auto const groupId = static_cast<kml::MarkGroupId>(group->GetType());
    dirtyGroups.insert(groupId);
  }
  for (auto const & group : m_categories)
  {
    if (!group.second->IsDirty())
      continue;
    dirtyGroups.insert(group.first);
  }
}

void BookmarkManager::OnEditSessionOpened()
{
  ++m_openedEditSessionsCount;
}

void BookmarkManager::OnEditSessionClosed()
{
  ASSERT_GREATER(m_openedEditSessionsCount, 0, ());
  if (--m_openedEditSessionsCount == 0)
    NotifyChanges(true /* saveChangesOnDisk */);
}

void BookmarkManager::NotifyChanges(bool saveChangesOnDisk)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  m_changesTracker.AcceptDirtyItems();
  if (!m_firstDrapeNotification && !m_changesTracker.HasChanges() && !m_bookmarksChangesTracker.HasChanges() &&
      !m_drapeChangesTracker.HasChanges())
  {
    return;
  }

  if (m_changesTracker.HasBookmarksChanges())
    NotifyBookmarksChanged();

  m_bookmarksChangesTracker.AddChanges(m_changesTracker);
  m_drapeChangesTracker.AddChanges(m_changesTracker);
  m_changesTracker.ResetChanges();

  if (!m_notificationsEnabled)
    return;

  if (m_bookmarksChangesTracker.HasBookmarksChanges())
  {
    // During the category reloading/updating the file saving should be skipped
    // because of the file is already up to date.
    if (saveChangesOnDisk)
    {
      kml::GroupIdCollection categoriesToSave;
      for (auto groupId : m_bookmarksChangesTracker.GetUpdatedGroupIds())
        if (IsBookmarkCategory(groupId) && GetBmCategory(groupId)->IsAutoSaveEnabled())
          categoriesToSave.push_back(groupId);

      SaveBookmarks(categoriesToSave);
    }

    SendBookmarksChanges(m_bookmarksChangesTracker);
  }
  m_bookmarksChangesTracker.ResetChanges();

  if (!m_drapeChangesTracker.HasChanges())
    return;

  df::DrapeEngineLockGuard lock(m_drapeEngine);
  if (lock)
  {
    auto engine = lock.Get();
    for (auto groupId : m_drapeChangesTracker.GetUpdatedGroupIds())
    {
      auto const * group = GetGroup(groupId);
      engine->ChangeVisibilityUserMarksGroup(groupId, group->IsVisible());
    }

    for (auto groupId : m_drapeChangesTracker.GetRemovedGroupIds())
      engine->ClearUserMarksGroup(groupId);

    engine->UpdateUserMarks(&m_drapeChangesTracker, m_firstDrapeNotification);
    m_firstDrapeNotification = false;

    engine->InvalidateUserMarks();
    m_drapeChangesTracker.ResetChanges();
  }
}

void BookmarkManager::UpdateBookmarksTextPlacement()
{
  df::DrapeEngineLockGuard lock(m_drapeEngine);
  if (lock)
    lock.Get()->UpdateBookmarksTextPlacement(&m_drapeChangesTracker);
}

kml::MarkIdSet const & BookmarkManager::GetUserMarkIds(kml::MarkGroupId groupId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return GetGroup(groupId)->GetUserMarks();
}

kml::TrackIdSet const & BookmarkManager::GetTrackIds(kml::MarkGroupId groupId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return GetGroup(groupId)->GetUserLines();
}

bool BookmarkManager::GetLastSortingType(kml::MarkGroupId groupId, SortingType & sortingType) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const entryName = GetMetadataEntryName(groupId);
  if (entryName.empty())
    return false;

  std::string sortingTypeStr;
  if (m_metadata.GetEntryProperty(entryName, kSortingTypeProperty, sortingTypeStr))
    return GetSortingType(sortingTypeStr, sortingType);
  return false;
}

void BookmarkManager::SetLastSortingType(kml::MarkGroupId groupId, SortingType sortingType)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const entryName = GetMetadataEntryName(groupId);
  if (entryName.empty())
    return;

  auto & value = m_metadata.m_entriesProperties[entryName].m_values[kSortingTypeProperty];
  auto newValue = ToString(sortingType);
  if (value == newValue && !m_metadataSaveFailed)
    return;

  value = std::move(newValue);
  SaveMetadata();
}

void BookmarkManager::ResetLastSortingType(kml::MarkGroupId groupId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const entryName = GetMetadataEntryName(groupId);
  if (entryName.empty())
    return;

  m_metadata.m_entriesProperties[entryName].m_values.erase(kSortingTypeProperty);
  SaveMetadata();
}

std::vector<BookmarkManager::SortingType> BookmarkManager::GetAvailableSortingTypes(kml::MarkGroupId groupId,
                                                                                    bool hasMyPosition) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(IsBookmarkCategory(groupId), ());

  auto const * group = GetGroup(groupId);

  bool byTypeChecked = false;
  bool byTimeChecked = false;

  std::map<BookmarkBaseType, size_t> typesCount;
  for (auto markId : group->GetUserMarks())
  {
    auto const & bookmarkData = GetBookmark(markId)->GetData();

    if (!byTypeChecked && !bookmarkData.m_featureTypes.empty())
    {
      auto const type = GetBookmarkMatchInfo(bookmarkData.m_featureTypes).m_type;
      if (type == BookmarkBaseType::Hotel)
      {
        byTypeChecked = true;
      }
      else if (type != BookmarkBaseType::None)
      {
        auto const count = ++typesCount[type];
        byTypeChecked = (count == kMinCommonTypesCount);
      }
    }

    if (!byTimeChecked)
      byTimeChecked = !kml::IsEqual(bookmarkData.m_timestamp, kml::Timestamp{});

    if (byTypeChecked && byTimeChecked)
      break;
  }

  auto const hasTimestamp = [](kml::Timestamp const & timestamp) { return !kml::IsEqual(timestamp, kml::Timestamp{}); };
  byTimeChecked = byTimeChecked || std::ranges::any_of(group->GetUserLines(), [&](kml::TrackId trackId) {
    return hasTimestamp(GetTrack(trackId)->GetData().m_timestamp);
  }) || std::ranges::any_of(group->GetUserAreas(), [&](kml::AreaId areaId) {
    return hasTimestamp(GetArea(areaId)->m_timestamp);
  });

  std::vector<SortingType> sortingTypes;
  if (byTypeChecked)
    sortingTypes.push_back(SortingType::ByType);
  if (hasMyPosition && !group->GetUserMarks().empty())
    sortingTypes.push_back(SortingType::ByDistance);
  if (byTimeChecked)
    sortingTypes.push_back(SortingType::ByTime);
  if (!group->IsEmpty())
    sortingTypes.push_back(SortingType::ByName);
  return sortingTypes;
}

template <typename T, typename R>
BookmarkManager::SortedByTimeBlockType GetSortedByTimeBlockType(std::chrono::duration<T, R> const & timePeriod)
{
  auto constexpr kDay = std::chrono::hours(24);
  auto constexpr kWeek = 7 * kDay;
  auto constexpr kMonth = 31 * kDay;
  auto constexpr kYear = 365 * kDay;

  if (timePeriod < kWeek)
    return BookmarkManager::SortedByTimeBlockType::WeekAgo;
  if (timePeriod < kMonth)
    return BookmarkManager::SortedByTimeBlockType::MonthAgo;
  if (timePeriod < kYear)
    return BookmarkManager::SortedByTimeBlockType::MoreThanMonthAgo;
  return BookmarkManager::SortedByTimeBlockType::MoreThanYearAgo;
}

// static
std::string BookmarkManager::GetSortedByTimeBlockName(SortedByTimeBlockType blockType)
{
  switch (blockType)
  {
  case SortedByTimeBlockType::WeekAgo: return platform::GetLocalizedString("week_ago_sorttype");
  case SortedByTimeBlockType::MonthAgo: return platform::GetLocalizedString("month_ago_sorttype");
  case SortedByTimeBlockType::MoreThanMonthAgo: return platform::GetLocalizedString("moremonth_ago_sorttype");
  case SortedByTimeBlockType::MoreThanYearAgo: return platform::GetLocalizedString("moreyear_ago_sorttype");
  case SortedByTimeBlockType::Others: return GetOthersSortedBlockName();
  }
  UNREACHABLE();
}

// static
std::string BookmarkManager::GetTracksSortedBlockName()
{
  return platform::GetLocalizedString("tracks_title");
}

// static
std::string BookmarkManager::GetAreasSortedBlockName()
{
  return platform::GetLocalizedString("areas_title");
}

// static
std::string BookmarkManager::GetBookmarksSortedBlockName()
{
  return platform::GetLocalizedString("bookmarks");
}

// static
std::string BookmarkManager::GetOthersSortedBlockName()
{
  return platform::GetLocalizedString("others_sorttype");
}

// static
std::string BookmarkManager::GetNearMeSortedBlockName()
{
  return platform::GetLocalizedString("near_me_sorttype");
}

std::string BookmarkManager::GetLocalizedRegionAddress(m2::PointD const & pt)
{
  CHECK(m_testModeEnabled, ());

  std::unique_lock const lock(m_regionAddressMutex);
  if (m_regionAddressGetter == nullptr)
  {
    LOG(LWARNING, ("Region address getter is not set. Address getting failed."));
    return {};
  }
  return m_regionAddressGetter->GetLocalizedRegionAddress(pt);
}

void BookmarkManager::UpdateElevationMyPosition(kml::TrackId const & trackId, bool ignoreLocationCache)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  static_assert(TrackSelectionMark::kInvalidDistance < 0);
  double myPositionDistance = TrackSelectionMark::kInvalidDistance;
  if (m_myPositionMark->HasPosition())
  {
    double const kEps = 1e-5;
    if (!ignoreLocationCache && m_lastElevationMyPosition.EqualDxDy(m_myPositionMark->GetPivot(), kEps))
      return;
    m_lastElevationMyPosition = m_myPositionMark->GetPivot();

    auto const snapRect =
        mercator::RectByCenterXYAndSizeInMeters(m_myPositionMark->GetPivot(), kMyPositionTrackSnapInMeters);
    Track::TrackSelectionInfo selectionInfo;
    selectionInfo.SetDistanceFilter(snapRect);
    if (auto const * track = GetTrack(trackId))
      track->UpdateSelectionInfo(m_myPositionMark->GetPivot(), selectionInfo);
    if (selectionInfo.m_trackId == trackId)
      myPositionDistance = selectionInfo.m_distFromBegM;
  }
  else
  {
    m_lastElevationMyPosition = m2::PointD::Zero();
  }

  auto const markId = GetTrackSelectionMarkId(trackId);
  if (markId == kml::kInvalidMarkId)
    return;

  auto es = GetEditSession();
  auto trackSelectionMark = GetMarkForEdit<TrackSelectionMark>(markId);

  double const kEpsMeters = 1e-2;
  if (!AlmostEqualAbs(trackSelectionMark->GetMyPositionDistance(), myPositionDistance, kEpsMeters))
  {
    trackSelectionMark->SetMyPositionDistance(myPositionDistance);
    if (m_elevationMyPositionChanged)
      m_elevationMyPositionChanged(trackId, myPositionDistance);
  }
}

double BookmarkManager::GetElevationMyPosition(kml::TrackId const & trackId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  auto const markId = GetTrackSelectionMarkId(trackId);
  CHECK(markId != kml::kInvalidMarkId, ());

  auto const trackSelectionMark = GetMark<TrackSelectionMark>(markId);
  return trackSelectionMark->GetMyPositionDistance();
}

void BookmarkManager::SetElevationMyPositionChangedCallback(ElevationMyPositionChangedCallback const & cb)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  m_elevationMyPositionChanged = cb;
}

void BookmarkManager::SetElevationActivePoint(kml::TrackId const & trackId, double targetDistance)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  auto const track = GetTrack(trackId);
  CHECK(track != nullptr, ());

  auto const pt = track->GetPoint(targetDistance);

  SetTrackSelectionInfo({trackId, pt, targetDistance}, true /* notifyListeners */);

  m_drapeEngine.SafeCall(&df::DrapeEngine::SelectObject, df::SelectionShape::ESelectedObject::OBJECT_TRACK, pt,
                         FeatureID(), false /* isGeometrySelectionAllowed */, false /* animateSelection */,
                         true /* keepInView */);
}

double BookmarkManager::GetElevationActivePoint(kml::TrackId const & trackId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  auto const markId = GetTrackSelectionMarkId(trackId);
  CHECK(markId != kml::kInvalidMarkId, ());

  auto const trackSelectionMark = GetMark<TrackSelectionMark>(markId);
  return trackSelectionMark->GetDistance();
}

void BookmarkManager::SetElevationActivePointChangedCallback(ElevationActivePointChangedCallback const & cb)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  m_elevationActivePointChanged = cb;
}

std::vector<Track::TrackSelectionInfo> BookmarkManager::FindTracksInRect(m2::RectD const & touchRect,
                                                                         TracksFilter const & tracksFilter) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  std::vector<Track::TrackSelectionInfo> selectionInfos;
  auto const tapPoint = touchRect.Center();

  for (auto const & pair : m_categories)
  {
    auto const & category = *pair.second;
    if (!category.IsVisible())
      continue;

    for (auto trackId : category.GetUserLines())
    {
      auto const track = GetTrack(trackId);
      if (!track->IsVisible())
        continue;
      if (tracksFilter && !tracksFilter(track))
        continue;

      Track::TrackSelectionInfo selectionInfo;
      selectionInfo.SetDistanceFilter(touchRect);
      track->UpdateSelectionInfo(tapPoint, selectionInfo);
      if (selectionInfo.IsValid())
        selectionInfos.push_back(selectionInfo);
    }
  }

  std::sort(selectionInfos.begin(), selectionInfos.end(), [](auto const & lhs, auto const & rhs)
  {
    if (lhs.m_squareDist != rhs.m_squareDist)
      return lhs.m_squareDist < rhs.m_squareDist;
    return lhs.m_trackId < rhs.m_trackId;
  });

  return selectionInfos;
}

Track::TrackSelectionInfo BookmarkManager::GetTrackSelectionInfo(kml::TrackId const & trackId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const markId = GetTrackSelectionMarkId(trackId);
  if (markId == kml::kInvalidMarkId)
    return {};

  auto const mark = GetMark<TrackSelectionMark>(markId);
  return {trackId, mark->GetPivot(), mark->GetDistance()};
}

kml::MarkId BookmarkManager::GetTrackSelectionMarkId(kml::TrackId trackId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK_NOT_EQUAL(trackId, kml::kInvalidTrackId, ());

  for (auto markId : GetUserMarkIds(UserMark::Type::TRACK_SELECTION))
  {
    auto const * mark = GetMark<TrackSelectionMark>(markId);
    if (mark->GetTrackId() == trackId)
      return markId;
  }
  return kml::kInvalidMarkId;
}

int BookmarkManager::GetTrackSelectionMarkMinZoom(kml::TrackId trackId) const
{
  auto track = GetTrack(trackId);
  CHECK(track != nullptr, ());

  auto const zoom = std::min(df::GetDrawTileScale(track->GetLimitRect()), 14);
  return zoom;
}

void BookmarkManager::SetTrackSelectionMark(kml::TrackId trackId, m2::PointD const & pt, double distance)
{
  auto const markId = GetTrackSelectionMarkId(trackId);

  TrackSelectionMark * trackSelectionMark;
  if (markId == kml::kInvalidMarkId)
  {
    trackSelectionMark = CreateUserMark<TrackSelectionMark>(pt);
    trackSelectionMark->SetTrackId(trackId);

    if (m_drapeEngine)
      trackSelectionMark->SetMinVisibleZoom(GetTrackSelectionMarkMinZoom(trackId));
  }
  else
  {
    trackSelectionMark = GetMarkForEdit<TrackSelectionMark>(markId);
    trackSelectionMark->SetPosition(pt);
  }
  trackSelectionMark->SetDistance(distance);

  auto const isVisible = IsVisible(GetTrack(trackId)->GetGroupId());
  trackSelectionMark->SetIsVisible(isVisible);
}

void BookmarkManager::DeleteTrackSelectionMark(kml::TrackId trackId)
{
  if (trackId == m_selectedTrackId)
  {
    SetTrackHighlight(trackId, false);
    m_selectedTrackId = kml::kInvalidTrackId;
  }

  auto const markId = GetTrackSelectionMarkId(trackId);
  if (markId != kml::kInvalidMarkId)
    DeleteUserMark(markId);

  ResetTrackInfoMark(trackId);
}

void BookmarkManager::ResetTrackInfoMark(kml::TrackId trackId)
{
  auto trackInfoMark = GetMarkForEdit<TrackInfoMark>(m_trackInfoMarkId);
  if (trackInfoMark->GetTrackId() == trackId)
  {
    trackInfoMark->SetPosition(m2::PointD::Zero());
    trackInfoMark->SetIsVisible(false);
    trackInfoMark->SetTrackId(kml::kInvalidTrackId);
  }
}

void BookmarkManager::SetTrackSelectionInfo(Track::TrackSelectionInfo const & trackSelectionInfo, bool notifyListeners)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK_NOT_EQUAL(trackSelectionInfo.m_trackId, kml::kInvalidTrackId, ());

  auto const markId = GetTrackSelectionMarkId(trackSelectionInfo.m_trackId);
  if (markId == kml::kInvalidMarkId)
  {
    SetTrackSelectionMark(trackSelectionInfo.m_trackId, trackSelectionInfo.m_trackPoint,
                          trackSelectionInfo.m_distFromBegM);
    return;
  }
  CHECK_NOT_EQUAL(markId, kml::kInvalidMarkId, ());

  auto trackSelectionMark = GetMarkForEdit<TrackSelectionMark>(markId);
  trackSelectionMark->SetPosition(trackSelectionInfo.m_trackPoint);
  trackSelectionMark->SetDistance(trackSelectionInfo.m_distFromBegM);

  if (notifyListeners && m_elevationActivePointChanged != nullptr)
    m_elevationActivePointChanged(trackSelectionInfo.m_trackId, trackSelectionInfo.m_distFromBegM);
}

void BookmarkManager::SetTrackHighlight(kml::TrackId trackId, bool selected)
{
  Track * track = nullptr;
  if (trackId == kml::kTempRelationTrackId)
    track = m_tempRelationTrack.get();
  else if (auto const it = m_tracks.find(trackId); it != m_tracks.end())
    track = it->second.get();
  CHECK(track != nullptr, (trackId));
  if (track->IsSelected() == selected)
    return;

  track->SetSelected(selected);
  // Normal creation notifications read the final selected state into the drape payload.
  // Avoid a separate update for a line that may still be deleted before the session closes.
  if (m_changesTracker.GetCreatedLineIds().contains(trackId))
    return;
  // Selection must recache geometry without modifying or saving the bookmark category.
  m_drapeChangesTracker.OnUpdateLineForRendering(trackId, track->GetGroupId());
}

void BookmarkManager::OnTrackSelected(kml::TrackId trackId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  auto es = GetEditSession();
  if (m_selectedTrackId != trackId)
    OnTrackDeselected();
  ResetTrackInfoMark(trackId);

  auto const markId = GetTrackSelectionMarkId(trackId);
  CHECK_NOT_EQUAL(markId, kml::kInvalidMarkId, ());

  auto * trackSelectionMark = GetMarkForEdit<TrackSelectionMark>(markId);
  trackSelectionMark->SetIsVisible(false);

  SetTrackHighlight(trackId, true);
  m_selectedTrackId = trackId;
}

void BookmarkManager::OnTrackDeselected()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (m_selectedTrackId == kml::kInvalidTrackId)
    return;

  auto const markId = GetTrackSelectionMarkId(m_selectedTrackId);
  CHECK_NOT_EQUAL(markId, kml::kInvalidMarkId, ());

  auto es = GetEditSession();
  auto * trackSelectionMark = GetMarkForEdit<TrackSelectionMark>(markId);
  trackSelectionMark->SetIsVisible(false);

  SetTrackHighlight(m_selectedTrackId, false);
  m_selectedTrackId = kml::kInvalidTrackId;
}

kml::TrackId BookmarkManager::SaveTrackRecording(std::string trackName, size_t pointCount)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto & tracker = GpsTracker::Instance();
  ASSERT(!tracker.IsEnabled(), ());
  ASSERT_GREATER_OR_EQUAL(pointCount, 2, ());

  kml::TrackData trackData;
  auto & line = trackData.m_geometry.m_lines.emplace_back();
  auto & timestamps = trackData.m_geometry.m_timestamps.emplace_back();

  line.reserve(pointCount);
  timestamps.reserve(pointCount);

  tracker.ForEachTrackPoint([&](location::GpsInfo const & pt, size_t)
  {
    auto const altitude = pt.HasAltitude() ? kml::ToAltitude(pt.m_altitude) : geometry::kInvalidAltitude;
    line.emplace_back(mercator::FromLatLon(pt.GetLatLon()), altitude);
    timestamps.emplace_back(static_cast<kml::MultiGeometry::TimeInt>(pt.m_timestamp));
    return true;
  });

  if (trackName.empty())
    trackName = GenerateTrackRecordingName();
  kml::SetDefaultStr(trackData.m_name, trackName);

  trackData.m_layers.emplace_back().m_color.m_rgba = GenerateTrackRecordingColor().GetRGBA();
  trackData.m_timestamp = kml::TimestampClock::now();

  auto editSession = GetEditSession();
  auto const track = editSession.CreateTrack(std::move(trackData));
  auto const groupId = LastEditedBMCategory();
  auto const trackId = track->GetId();
  AttachTrack(trackId, groupId);
  return trackId;
}

std::string BookmarkManager::GenerateTrackRecordingName() const
{
  /// @TODO(KK): - improve the track name generation
  return platform::GetLocalizedMyPositionBookmarkName();
}

dp::Color BookmarkManager::GenerateTrackRecordingColor() const
{
  /// @TODO(KK): - improve the color generation
  return kml::ColorFromPredefinedColor(kml::GetRandomPredefinedColor());
}

std::string BookmarkManager::GenerateSavedRouteName(std::string const & from, std::string const & to)
{
  if (!from.empty() && !to.empty())
    return from + " - " + to;
  if (!from.empty())
    return from;
  if (!to.empty())
    return to;
  return GenerateTrackRecordingName();
}

kml::TrackId BookmarkManager::SaveRoute(kml::TrackGeometry points, std::string const & from, std::string const & to,
                                        std::vector<kml::TrackStopData> stops, std::string routerType,
                                        kml::Properties properties)
{
  CHECK_GREATER(points.size(), 1, ());

  kml::TrackData trackData;
  trackData.m_geometry.m_lines.push_back(std::move(points));
  trackData.m_geometry.m_timestamps.emplace_back();
  trackData.m_stops = std::move(stops);
  trackData.m_routerType = std::move(routerType);
  trackData.m_properties = std::move(properties);

  kml::SetDefaultStr(trackData.m_name, GenerateSavedRouteName(from, to));

  trackData.m_layers.emplace_back().m_color.m_rgba = GenerateTrackRecordingColor().GetRGBA();

  trackData.m_timestamp = kml::TimestampClock::now();

  auto editSession = GetEditSession();
  auto const track = editSession.CreateTrack(std::move(trackData));
  auto const groupId = LastEditedBMCategory();
  auto const trackId = track->GetId();
  AttachTrack(trackId, groupId);
  return trackId;
}

kml::TrackId BookmarkManager::SetTempRelationTrack(kml::TrackData && trackData)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  ClearTempRelationTrack();

  trackData.m_id = kml::kTempRelationTrackId;
  m_tempRelationTrack = std::make_unique<Track>(std::move(trackData));
  m_tempRelationTrack->Attach(UserMark::TRACK_SELECTION);
  GetGroup(UserMark::TRACK_SELECTION)->AttachTrack(kml::kTempRelationTrackId);
  m_changesTracker.OnAddLine(kml::kTempRelationTrackId);
  return kml::kTempRelationTrackId;
}

void BookmarkManager::ClearTempRelationTrack()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  DeleteTrackSelectionMark(kml::kTempRelationTrackId);

  if (!m_tempRelationTrack)
    return;

  GetGroup(UserMark::TRACK_SELECTION)->DetachTrack(kml::kTempRelationTrackId);
  m_changesTracker.OnDeleteLine(kml::kTempRelationTrackId);
  m_tempRelationTrack.reset();

  NotifyChanges(false /* saveChangesOnDisk */);
}

void BookmarkManager::PrepareBookmarksAddresses(std::vector<SortBookmarkData> & bookmarksForSort,
                                                AddressesCollection & newAddresses)
{
  CHECK(m_regionAddressGetter != nullptr, ());

  for (auto & markData : bookmarksForSort)
  {
    if (!markData.m_address.IsValid())
    {
      markData.m_address = m_regionAddressGetter->GetNearbyRegionAddress(markData.m_point);
      if (markData.m_address.IsValid())
        newAddresses.emplace_back(markData.m_id, markData.m_address);
    }
  }
}

void BookmarkManager::FilterInvalidData(SortedBlocksCollection & sortedBlocks, AddressesCollection & newAddresses) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  for (auto & block : sortedBlocks)
  {
    FilterInvalidBookmarks(block.m_markIds);
    FilterInvalidTracks(block.m_trackIds);
    base::EraseIf(block.m_areaIds, [this](kml::AreaId id) { return GetArea(id) == nullptr; });
  }

  base::EraseIf(sortedBlocks, [](SortedBlock const & block)
  { return block.m_trackIds.empty() && block.m_markIds.empty() && block.m_areaIds.empty(); });

  base::EraseIf(newAddresses, [this](std::pair<kml::MarkId, search::ReverseGeocoder::RegionAddress> const & item)
  { return GetBookmark(item.first) == nullptr; });
}

void BookmarkManager::SetBookmarksAddresses(AddressesCollection const & addresses)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto session = GetEditSession();
  for (auto const & item : addresses)
  {
    // Use inner method GetBookmarkForEdit to save address even if the bookmarks is not editable.
    auto bm = GetBookmarkForEdit(item.first);
    bm->SetAddress(item.second);
  }
}

void BookmarkManager::SortByDistance(std::vector<SortBookmarkData> const & bookmarksForSort,
                                     m2::PointD const & myPosition, SortedBlocksCollection & sortedBlocks)
{
  CHECK(m_regionAddressGetter != nullptr, ());

  std::vector<std::pair<SortBookmarkData const *, double>> sortedMarks;
  sortedMarks.reserve(bookmarksForSort.size());
  for (auto const & mark : bookmarksForSort)
  {
    auto const distance = mercator::DistanceOnEarth(mark.m_point, myPosition);
    sortedMarks.emplace_back(&mark, distance);
  }

  std::stable_sort(sortedMarks.begin(), sortedMarks.end(),
                   [](std::pair<SortBookmarkData const *, double> const & lbm,
                      std::pair<SortBookmarkData const *, double> const & rbm) { return lbm.second < rbm.second; });

  std::map<search::ReverseGeocoder::RegionAddress, size_t> regionBlockIndices;
  SortedBlock othersBlock;
  for (auto markItem : sortedMarks)
  {
    auto const & mark = *markItem.first;
    auto const distance = markItem.second;

    if (!mark.m_address.IsValid())
    {
      othersBlock.m_markIds.push_back(mark.m_id);
      continue;
    }

    auto const currentRegion =
        distance < kNearDistanceInMeters ? search::ReverseGeocoder::RegionAddress() : mark.m_address;

    size_t blockIndex;
    auto const it = regionBlockIndices.find(currentRegion);
    if (it == regionBlockIndices.end())
    {
      SortedBlock regionBlock;
      if (currentRegion.IsValid())
        regionBlock.m_blockName = m_regionAddressGetter->GetLocalizedRegionAddress(currentRegion);
      else
        regionBlock.m_blockName = GetNearMeSortedBlockName();

      blockIndex = sortedBlocks.size();
      regionBlockIndices[currentRegion] = blockIndex;
      sortedBlocks.push_back(regionBlock);
    }
    else
    {
      blockIndex = it->second;
    }

    sortedBlocks[blockIndex].m_markIds.push_back(mark.m_id);
  }

  if (!othersBlock.m_markIds.empty())
  {
    othersBlock.m_blockName = GetOthersSortedBlockName();
    sortedBlocks.emplace_back(std::move(othersBlock));
  }
}

void BookmarkManager::SortByTime(std::vector<SortBookmarkData> const & bookmarksForSort,
                                 SortedBlocksCollection & sortedBlocks)
{
  std::vector<SortBookmarkData const *> sortedMarks;
  sortedMarks.reserve(bookmarksForSort.size());
  for (auto const & mark : bookmarksForSort)
    sortedMarks.push_back(&mark);

  std::stable_sort(sortedMarks.begin(), sortedMarks.end(),
                   [](SortBookmarkData const * lbm, SortBookmarkData const * rbm)
  { return TimestampSortKey(lbm->m_timestamp) > TimestampSortKey(rbm->m_timestamp); });

  auto const currentTime = kml::TimestampClock::now();

  std::optional<SortedByTimeBlockType> lastBlockType;
  SortedBlock currentBlock;
  for (auto mark : sortedMarks)
  {
    auto currentBlockType = SortedByTimeBlockType::Others;
    if (mark->m_timestamp != kml::Timestamp{})
      currentBlockType = GetSortedByTimeBlockType(currentTime - mark->m_timestamp);

    if (!lastBlockType)
    {
      lastBlockType = currentBlockType;
      currentBlock.m_blockName = GetSortedByTimeBlockName(currentBlockType);
    }

    if (currentBlockType != *lastBlockType)
    {
      sortedBlocks.push_back(currentBlock);
      currentBlock = SortedBlock();
      currentBlock.m_blockName = GetSortedByTimeBlockName(currentBlockType);
    }
    lastBlockType = currentBlockType;
    currentBlock.m_markIds.push_back(mark->m_id);
  }
  if (!currentBlock.m_markIds.empty())
    sortedBlocks.push_back(currentBlock);
}

void BookmarkManager::SortByType(std::vector<SortBookmarkData> const & bookmarksForSort,
                                 SortedBlocksCollection & sortedBlocks)
{
  std::vector<SortBookmarkData const *> sortedMarks;
  sortedMarks.reserve(bookmarksForSort.size());
  for (auto const & mark : bookmarksForSort)
    sortedMarks.push_back(&mark);

  std::stable_sort(sortedMarks.begin(), sortedMarks.end(),
                   [](SortBookmarkData const * lbm, SortBookmarkData const * rbm)
  { return TimestampSortKey(lbm->m_timestamp) > TimestampSortKey(rbm->m_timestamp); });

  std::map<BookmarkBaseType, size_t> typesCount;
  size_t othersTypeMarksCount = 0;
  for (auto mark : sortedMarks)
  {
    auto const type = mark->m_type;
    if (type == BookmarkBaseType::None)
    {
      ++othersTypeMarksCount;
      continue;
    }

    ++typesCount[type];
  }

  std::vector<std::pair<BookmarkBaseType, size_t>> sortedTypes;
  for (auto const & typeCount : typesCount)
    if (typeCount.second < kMinCommonTypesCount && typeCount.first != BookmarkBaseType::Hotel)
      othersTypeMarksCount += typeCount.second;
    else
      sortedTypes.emplace_back(typeCount);

  std::sort(sortedTypes.begin(), sortedTypes.end(),
            [](std::pair<BookmarkBaseType, size_t> const & l, std::pair<BookmarkBaseType, size_t> const & r)
  { return l.second > r.second; });

  std::map<BookmarkBaseType, size_t> blockIndices;
  sortedBlocks.reserve(sortedBlocks.size() + sortedTypes.size() + (othersTypeMarksCount > 0 ? 1 : 0));
  for (auto const & sortedType : sortedTypes)
  {
    auto const type = sortedType.first;
    SortedBlock typeBlock;
    typeBlock.m_blockName = GetLocalizedBookmarkBaseType(type);
    typeBlock.m_markIds.reserve(sortedType.second);
    blockIndices[type] = sortedBlocks.size();
    sortedBlocks.emplace_back(std::move(typeBlock));
  }

  if (othersTypeMarksCount > 0)
  {
    SortedBlock othersBlock;
    othersBlock.m_blockName = GetOthersSortedBlockName();
    othersBlock.m_markIds.reserve(othersTypeMarksCount);
    sortedBlocks.emplace_back(std::move(othersBlock));
  }

  for (auto mark : sortedMarks)
  {
    auto const type = mark->m_type;
    if (type == BookmarkBaseType::None || (type != BookmarkBaseType::Hotel && typesCount[type] < kMinCommonTypesCount))
      sortedBlocks.back().m_markIds.push_back(mark->m_id);
    else
      sortedBlocks[blockIndices[type]].m_markIds.push_back(mark->m_id);
  }
}

void BookmarkManager::SortByName(std::vector<SortBookmarkData> const & bookmarksForSort,
                                 platform::StringCollator const & collator, SortedBlocksCollection & sortedBlocks)
{
  std::vector<SortBookmarkData const *> sortedMarks;
  sortedMarks.reserve(bookmarksForSort.size());
  for (auto const & mark : bookmarksForSort)
    sortedMarks.push_back(&mark);

  std::stable_sort(sortedMarks.begin(), sortedMarks.end(),
                   [&collator](SortBookmarkData const * lhs, SortBookmarkData const * rhs)
  { return collator.Less(lhs->m_name, rhs->m_name); });

  // Put all bookmarks into one block
  SortedBlock bookmarkBlock;
  bookmarkBlock.m_blockName = GetBookmarksSortedBlockName();
  for (auto mark : sortedMarks)
    bookmarkBlock.m_markIds.push_back(mark->m_id);
  if (!bookmarkBlock.m_markIds.empty())
    sortedBlocks.push_back(std::move(bookmarkBlock));
}

void BookmarkManager::GetSortedCategoryImpl(SortParams const & params,
                                            std::vector<SortBookmarkData> const & bookmarksForSort,
                                            std::vector<SortTrackData> & tracksForSort,
                                            std::vector<SortAreaData> & areasForSort,
                                            SortedBlocksCollection & sortedBlocks)
{
  switch (params.m_sortingType)
  {
  case SortingType::ByDistance:
    CHECK(params.m_hasMyPosition, ());
    SortByDistance(bookmarksForSort, params.m_myPosition, sortedBlocks);
    break;
  case SortingType::ByTime:
    SortByTimestamp(tracksForSort);
    SortByTimestamp(areasForSort);
    SortByTime(bookmarksForSort, sortedBlocks);
    break;
  case SortingType::ByType: SortByType(bookmarksForSort, sortedBlocks); break;
  case SortingType::ByName:
  {
    auto const collator =
        platform::CreateStringCollator(params.m_locale.empty() ? languages::GetCurrentOrig() : params.m_locale);
    auto const unnamedLast = [&collator](std::string const & lhs, std::string const & rhs)
    { return !lhs.empty() && (rhs.empty() || collator->Less(lhs, rhs)); };
    std::ranges::stable_sort(tracksForSort, unnamedLast, &SortTrackData::m_name);
    std::ranges::stable_sort(areasForSort, unnamedLast, &SortAreaData::m_name);
    SortByName(bookmarksForSort, *collator, sortedBlocks);
    break;
  }
  default: UNREACHABLE();
  }

  if (!tracksForSort.empty())
    sortedBlocks.insert(sortedBlocks.begin(), SortedBlock{GetTracksSortedBlockName(), {}, CollectIds(tracksForSort)});
  if (!areasForSort.empty())
    sortedBlocks.push_back({GetAreasSortedBlockName(), {}, {}, CollectIds(areasForSort)});
}

void BookmarkManager::GetSortedCategory(SortParams const & params)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK(params.m_onResults != nullptr, ());

  auto const * group = GetGroup(params.m_groupId);

  bool const byName = params.m_sortingType == SortingType::ByName;
  bool const byType = params.m_sortingType == SortingType::ByType;
  auto const languageNorm = byName ? languages::Normalize(languages::GetCurrentMapLanguage()) : std::string{};
  auto const * nameLanguage = byName ? &languageNorm : nullptr;

  std::vector<SortBookmarkData> bookmarksForSort;
  bookmarksForSort.reserve(group->GetUserMarks().size());
  for (auto markId : group->GetUserMarks())
  {
    auto const * bm = GetBookmark(markId);
    bookmarksForSort.emplace_back(bm->GetData(), bm->GetAddress(), nameLanguage, byType);
  }

  std::vector<SortTrackData> tracksForSort;
  tracksForSort.reserve(group->GetUserLines().size());
  for (auto trackId : group->GetUserLines())
  {
    auto const * track = GetTrack(trackId);
    tracksForSort.emplace_back(track->GetData(), nameLanguage);
  }

  std::vector<SortAreaData> areasForSort;
  areasForSort.reserve(group->GetUserAreas().size());
  for (auto areaId : group->GetUserAreas())
    areasForSort.emplace_back(*GetArea(areaId), nameLanguage);

  if (m_testModeEnabled)
  {
    // Sort bookmarks synchronously.
    std::unique_lock const lock(m_regionAddressMutex);
    if (m_regionAddressGetter == nullptr)
    {
      LOG(LWARNING, ("Region address getter is not set, bookmarks sorting failed."));
      params.m_onResults({} /* sortedBlocks */, SortParams::Status::Cancelled);
      return;
    }
    AddressesCollection newAddresses;
    if (params.m_sortingType == SortingType::ByDistance)
      PrepareBookmarksAddresses(bookmarksForSort, newAddresses);

    SortedBlocksCollection sortedBlocks;
    GetSortedCategoryImpl(params, bookmarksForSort, tracksForSort, areasForSort, sortedBlocks);
    params.m_onResults(std::move(sortedBlocks), SortParams::Status::Completed);
    return;
  }

  GetPlatform().RunTask(Platform::Thread::Background,
                        [this, params, bookmarksForSort = std::move(bookmarksForSort),
                         tracksForSort = std::move(tracksForSort), areasForSort = std::move(areasForSort)]() mutable
  {
    std::unique_lock const lock(m_regionAddressMutex);
    if (m_regionAddressGetter == nullptr)
    {
      GetPlatform().RunTask(Platform::Thread::Gui, [params]
      {
        LOG(LWARNING, ("Region address getter is not set, bookmarks sorting failed."));
        params.m_onResults({} /* sortedBlocks */, SortParams::Status::Cancelled);
      });
      return;
    }

    AddressesCollection newAddresses;
    if (params.m_sortingType == SortingType::ByDistance)
      PrepareBookmarksAddresses(bookmarksForSort, newAddresses);

    SortedBlocksCollection sortedBlocks;
    GetSortedCategoryImpl(params, bookmarksForSort, tracksForSort, areasForSort, sortedBlocks);

    GetPlatform().RunTask(Platform::Thread::Gui, [this, params, newAddresses = std::move(newAddresses),
                                                  sortedBlocks = std::move(sortedBlocks)]() mutable
    {
      FilterInvalidData(sortedBlocks, newAddresses);
      if (sortedBlocks.empty())
      {
        params.m_onResults({} /* sortedBlocks */, SortParams::Status::Cancelled);
        return;
      }
      SetBookmarksAddresses(newAddresses);
      params.m_onResults(std::move(sortedBlocks), SortParams::Status::Completed);
    });
  });
}

void BookmarkManager::ClearGroup(kml::MarkGroupId groupId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  auto * group = GetGroup(groupId);
  for (auto markId : group->GetUserMarks())
  {
    if (IsBookmarkCategory(groupId))
    {
      m_changesTracker.OnDetachBookmark(markId, groupId);
      m_bookmarks.erase(markId);
    }
    else
    {
      m_userMarks.erase(markId);
    }
    m_changesTracker.OnDeleteMark(markId);
  }
  for (auto trackId : group->GetUserLines())
  {
    DeleteTrackSelectionMark(trackId);
    m_changesTracker.OnDeleteLine(trackId);
    m_tracks.erase(trackId);
  }
  for (auto areaId : group->GetUserAreas())
  {
    m_changesTracker.OnDeleteArea(areaId);
    m_areas.erase(areaId);
  }
  group->Clear();
}

std::string BookmarkManager::GetCategoryName(kml::MarkGroupId categoryId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return GetBmCategory(categoryId)->GetName();
}

void BookmarkManager::SetCategoryDescription(kml::MarkGroupId categoryId, std::string const & desc)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  GetBmCategory(categoryId)->SetDescription(desc);
}

void BookmarkManager::SetCategoryName(kml::MarkGroupId categoryId, std::string const & name)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  GetBmCategory(categoryId)->SetName(name);
}

void BookmarkManager::SetCategoryTags(kml::MarkGroupId categoryId, std::vector<std::string> const & tags)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  GetBmCategory(categoryId)->SetTags(tags);
}

void BookmarkManager::SetCategoryAccessRules(kml::MarkGroupId categoryId, kml::AccessRules accessRules)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  GetBmCategory(categoryId)->SetAccessRules(accessRules);
}

void BookmarkManager::SetCategoryCustomProperty(kml::MarkGroupId categoryId, std::string const & key,
                                                std::string const & value)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  GetBmCategory(categoryId)->SetCustomProperty(key, value);
}

std::string BookmarkManager::GetCategoryFileName(kml::MarkGroupId categoryId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return GetBmCategory(categoryId)->GetFileName();
}

bool BookmarkManager::IsCategorySaving(kml::MarkGroupId categoryId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return GetBmCategory(categoryId)->m_fileSaveState->m_pendingCount != 0;
}

BookmarkManager::FileUpdatePtr BookmarkManager::GetFileUpdate(std::string const & filePath) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto update = std::make_shared<FileUpdate>();
  update->m_filePath = filePath;
  update->m_groupId = GetCategoryByFileName(filePath);
  if (update->m_groupId != kml::kInvalidMarkGroupId)
  {
    update->m_saveState = GetBmCategory(update->m_groupId)->m_fileSaveState;
    if (update->m_saveState->m_pendingCount != 0)
      return {};
    update->m_revision = update->m_saveState->m_revision;
  }
  return update;
}

bool BookmarkManager::FileUpdate::PerformIfUnchanged(std::function<void()> const & write) const
{
  if (!m_saveState)
  {
    write();
    return true;
  }
  std::lock_guard const lock(m_saveState->m_mutex);
  if (m_saveState->m_cancelled || m_saveState->m_pendingCount != 0 || m_saveState->m_revision != m_revision)
    return false;
  write();
  return true;
}

bool BookmarkManager::IsFileUpdateCurrent(FileUpdate const & update) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (GetCategoryByFileName(update.m_filePath) != update.m_groupId)
    return false;
  return !update.m_saveState || (GetBmCategory(update.m_groupId)->m_fileSaveState == update.m_saveState &&
                                 update.m_saveState->m_revision == update.m_revision);
}

kml::MarkGroupId BookmarkManager::GetCategoryByFileName(std::string const & fileName) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  for (auto const & c : m_categories)
    if (c.second->GetFileName() == fileName)
      return c.second->GetID();
  return kml::kInvalidMarkGroupId;
}

m2::RectD BookmarkManager::GetCategoryRect(kml::MarkGroupId categoryId, bool addIconsSize) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const * category = GetBmCategory(categoryId);

  m2::RectD categoryRect;
  if (category->IsEmpty())
    return categoryRect;

  for (auto markId : category->GetUserMarks())
    categoryRect.Add(GetBookmark(markId)->GetPivot());
  if (addIconsSize && !category->GetUserMarks().empty())
  {
    double const coeff = m_maxBookmarkSymbolSize.y / (m_viewport.PixelRect().SizeY() - m_maxBookmarkSymbolSize.y);
    categoryRect.Add(categoryRect.LeftTop() + m2::PointD(0.0, categoryRect.SizeY() * coeff));
  }
  for (auto trackId : category->GetUserLines())
    categoryRect.Add(GetTrack(trackId)->GetLimitRect());
  for (auto areaId : category->GetUserAreas())
    categoryRect.Add(GetAreaRect(areaId));
  return categoryRect;
}

kml::CategoryData const & BookmarkManager::GetCategoryData(kml::MarkGroupId categoryId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return GetBmCategory(categoryId)->GetCategoryData();
}

kml::MarkGroupId BookmarkManager::GetCategoryId(std::string const & name, kml::MarkGroupId excludedGroupId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  for (auto const & category : m_categories)
    if (category.first != excludedGroupId && category.second->GetName() == name)
      return category.first;
  return kml::kInvalidMarkGroupId;
}

UserMark const * BookmarkManager::FindMarkInRect(kml::MarkGroupId groupId, m2::AnyRectD const & rect,
                                                 bool findOnlyVisible, double & d) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const * group = GetGroup(groupId);

  UserMark const * resMark = nullptr;
  if (group->IsVisible())
  {
    FindMarkFunctor f(&resMark, d, rect);
    for (auto markId : group->GetUserMarks())
    {
      auto const * mark = GetMark(markId);
      if (findOnlyVisible && !mark->IsVisible())
        continue;

      if (mark->IsAvailableForSearch() && rect.IsPointInside(mark->GetPivot()))
        f(mark);
    }
  }
  return resMark;
}

void BookmarkManager::SetIsVisible(kml::MarkGroupId groupId, bool visible)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  GetGroup(groupId)->SetIsVisible(visible);
  UpdateTrackMarksVisibility(groupId);
}

bool BookmarkManager::IsVisible(kml::MarkGroupId groupId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  if (groupId == kml::kInvalidMarkGroupId)
    return true;
  return GetGroup(groupId)->IsVisible();
}

void BookmarkManager::PrepareForSearch(kml::MarkGroupId groupId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK(m_callbacks.m_getSearchAPI != nullptr, ());
  m_callbacks.m_getSearchAPI().EnableIndexingOfBookmarkGroup(groupId, true /* enable */);
}

void BookmarkManager::UpdateTrackMarksMinZoom()
{
  auto const marksIds = GetUserMarkIds(UserMark::TRACK_SELECTION);
  for (auto markId : marksIds)
  {
    auto mark = GetMarkForEdit<TrackSelectionMark>(markId);
    mark->SetMinVisibleZoom(GetTrackSelectionMarkMinZoom(mark->GetTrackId()));
  }
}

void BookmarkManager::UpdateTrackMarksVisibility(kml::MarkGroupId groupId)
{
  for (auto trackId : GetTrackIds(groupId))
    UpdateTrackSelectionMark(trackId);
}

void BookmarkManager::RequestSymbolSizes()
{
  std::vector<std::string> symbols;
  symbols.push_back(kLargestBookmarkSymbolName);
  symbols.push_back(TrackSelectionMark::GetInitialSymbolName());

  m_drapeEngine.SafeCall(&df::DrapeEngine::RequestSymbolsSize, symbols,
                         [this](std::map<std::string, m2::PointF> && sizes)
  {
    GetPlatform().RunTask(Platform::Thread::Gui, [this, sizes = std::move(sizes)]() mutable
    {
      auto es = GetEditSession();
      auto infoMark = GetMarkForEdit<TrackInfoMark>(m_trackInfoMarkId);
      auto const & sz = sizes.at(TrackSelectionMark::GetInitialSymbolName());
      infoMark->SetOffset(m2::PointF(0.0, -sz.y / 2));
      m_maxBookmarkSymbolSize = sizes.at(kLargestBookmarkSymbolName);
      m_symbolSizesAcquired = true;
      if (m_onSymbolSizesAcquiredFn)
        m_onSymbolSizesAcquiredFn();
    });
  });
}

void BookmarkManager::SetDrapeEngine(ref_ptr<df::DrapeEngine> engine)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  m_drapeEngine.Set(engine);
  m_firstDrapeNotification = true;

  if (engine)
  {
    /// @todo Why drape engine invokes "editing"?
    auto es = GetEditSession();
    UpdateTrackMarksMinZoom();
    RequestSymbolSizes();
  }
}

void BookmarkManager::InitRegionAddressGetter(DataSource const & dataSource,
                                              storage::CountryInfoGetter const & infoGetter)
{
  std::unique_lock const lock(m_regionAddressMutex);
  m_regionAddressGetter = std::make_unique<search::RegionAddressGetter>(dataSource, infoGetter);
}

void BookmarkManager::UpdateViewport(ScreenBase const & screen)
{
  m_viewport = screen;
}

void BookmarkManager::SetBookmarksChangedCallback(BookmarksChangedCallback && callback)
{
  m_bookmarksChangedCallback = std::move(callback);
}

void BookmarkManager::SetAsyncLoadingCallbacks(AsyncLoadingCallbacks && callbacks)
{
  m_asyncLoadingCallbacks = std::move(callbacks);
}

bool BookmarkManager::AreSymbolSizesAcquired(BookmarkManager::OnSymbolSizesAcquiredCallback && callback)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (m_symbolSizesAcquired)
    return true;
  m_onSymbolSizesAcquiredFn = std::move(callback);
  return false;
}

void BookmarkManager::Teardown()
{
  m_needTeardown = true;
}

Bookmark * BookmarkManager::AddBookmark(std::unique_ptr<Bookmark> && bookmark)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto * bm = bookmark.get();
  auto const markId = bm->GetId();
  CHECK_EQUAL(m_bookmarks.count(markId), 0, ());
  m_bookmarks.emplace(markId, std::move(bookmark));
  m_changesTracker.OnAddMark(markId);
  return bm;
}

Track * BookmarkManager::AddTrack(std::unique_ptr<Track> && track)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto * t = track.get();
  auto const trackId = t->GetId();
  CHECK_EQUAL(m_tracks.count(trackId), 0, ());
  m_tracks.emplace(trackId, std::move(track));
  m_changesTracker.OnAddLine(trackId);
  return t;
}

void BookmarkManager::SaveState() const
{
  // The three keys are one logical value - a color belongs next to the category it was last used in - and one
  // Update() persists them in a single rewrite of the settings file.
  // A custom color has m_predefinedColor == None, so old clients read it as "unset" and fall back
  // to the default preset; new clients pick up the real color from the RGBA key below.
  // Update() drops keys with an empty value, which is what an unset last category should be anyway.
  settings::Update(
      {{kLastEditedBookmarkCategory, m_lastCategoryFileName},
       {kLastEditedBookmarkColor, settings::ToString(static_cast<uint32_t>(m_lastColor.m_predefinedColor))},
       {kLastEditedBookmarkColorRGBA, settings::ToString(m_lastColor.m_rgba)}});
}

void BookmarkManager::LoadState()
{
  settings::TryGet(kLastEditedBookmarkCategory, m_lastCategoryFileName);

  // One-shot migration from older versions that stored an absolute path here.
  // On iOS the sandbox container UUID is regenerated on TestFlight installs, so
  // any persisted absolute path is stale on the next launch.
  if (auto migrated = base::FileNameFromFullPath(m_lastCategoryFileName); migrated != m_lastCategoryFileName)
  {
    m_lastCategoryFileName = std::move(migrated);
    settings::Set(kLastEditedBookmarkCategory, m_lastCategoryFileName);
  }

  kml::ColorData color;
  uint32_t predefined;
  if (settings::Get(kLastEditedBookmarkColor, predefined) &&
      predefined > static_cast<uint32_t>(kml::PredefinedColor::None) &&
      predefined < static_cast<uint32_t>(kml::PredefinedColor::Count))
  {
    color.m_predefinedColor = static_cast<kml::PredefinedColor>(predefined);
  }
  // Absent on first launch after upgrade => 0 => no custom color (correct fallback).
  settings::TryGet(kLastEditedBookmarkColorRGBA, color.m_rgba);
  m_lastColor = kml::NormalizeBookmarkColorData(color);
}

std::string BookmarkManager::GetMetadataEntryName(kml::MarkGroupId groupId) const
{
  CHECK(IsBookmarkCategory(groupId), ());
  return GetCategoryFileName(groupId);
}

void BookmarkManager::CleanupInvalidMetadata()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  std::set<std::string> activeEntries;
  for (auto const & cat : m_categories)
  {
    auto const entryName = GetMetadataEntryName(cat.first);
    if (!entryName.empty())
      activeEntries.insert(entryName);
  }

  auto it = m_metadata.m_entriesProperties.begin();
  while (it != m_metadata.m_entriesProperties.end())
    if (activeEntries.find(it->first) == activeEntries.end() || it->second.m_values.empty())
      it = m_metadata.m_entriesProperties.erase(it);
    else
      ++it;
}

void BookmarkManager::SaveMetadata()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  CleanupInvalidMetadata();

  auto const metadataFilePath = base::JoinPath(GetPlatform().WritableDir(), kMetadataFileName);
  std::string jsonStr;
  {
    using Sink = MemWriter<std::string>;
    Sink sink(jsonStr);
    coding::SerializerJson<Sink> ser(sink);
    ser(m_metadata);
  }

  try
  {
    FileWriter w(metadataFilePath);
    w.Write(jsonStr.c_str(), jsonStr.length());
    m_metadataSaveFailed = false;
  }
  catch (FileWriter::Exception const & exception)
  {
    m_metadataSaveFailed = true;
    LOG(LWARNING, ("Exception while writing file:", metadataFilePath, "reason:", exception.what()));
  }
}

void BookmarkManager::LoadMetadata()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  auto const metadataFilePath = base::JoinPath(GetPlatform().WritableDir(), kMetadataFileName);
  if (!Platform::IsFileExistsByFullPath(metadataFilePath))
    return;

  Metadata metadata;
  std::string json;

  try
  {
    FileReader(metadataFilePath).ReadAsString(json);

    if (json.empty())
      return;

    coding::DeserializerJson des(json);
    des(metadata);
  }
  catch (FileReader::Exception const & exception)
  {
    LOG(LWARNING, ("Exception while reading file:", metadataFilePath, "reason:", exception.what()));
    return;
  }
  catch (coding::JsonException const & exception)
  {
    LOG(LWARNING, ("Exception while parsing file:", metadataFilePath, "reason:", exception.what(), "json:", json));
    return;
  }

  m_metadata = metadata;
}

BookmarkManager::KMLDataCollectionPtr BookmarkManager::LoadBookmarks(std::string const & dir, std::string_view ext,
                                                                     FileType fileType,
                                                                     BookmarksChecker const & checker)
{
  Platform::FilesList files;
  Platform::GetFilesByExt(dir, ext, files);

  auto collection = std::make_shared<KMLDataCollection>();
  collection->reserve(files.size());
  for (auto const & file : files)
  {
    auto const filePath = base::JoinPath(dir, file);
    auto kmlData = LoadKmlFile(filePath, fileType);
    if (kmlData == nullptr)
      continue;
    if (checker && !checker(*kmlData))
      continue;
    if (m_needTeardown)
      break;
    collection->emplace_back(filePath, std::move(kmlData));
  }
  return collection;
}

void BookmarkManager::LoadBookmarks()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK(!m_loadBookmarksCalled, ("LoadBookmarks should be called only once."));
  m_loadBookmarksCalled = true;

  LoadMetadata();

  NotifyAboutStartAsyncLoading();
  GetPlatform().RunTask(Platform::Thread::File, [this]()
  {
    auto collection = LoadBookmarks(GetBookmarksDirectory(), kKmlExtension, FileType::Kml, [](kml::FileData const &)
    {
      return true;  // Allow to load any files from the bookmarks directory.
    });

    if (m_needTeardown)
      return;
    NotifyAboutFinishAsyncLoading(std::move(collection));
  });

  LoadState();
}

void BookmarkManager::LoadBookmark(std::string const & filePath, bool isTemporaryFile)
{
  QueueBookmarkLoad([this, filePath, isTemporaryFile]() { LoadBookmarkRoutine(filePath, isTemporaryFile); });
}

void BookmarkManager::ReloadBookmark(std::string const & filePath)
{
  QueueBookmarkLoad([this, filePath]() { ReloadBookmarkRoutine(filePath, filePath); });
}

void BookmarkManager::LoadBookmarkIfNotLoaded(std::string const & filePath)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (GetCategoryByFileName(filePath) != kml::kInvalidMarkGroupId)
    return;
  QueueBookmarkLoad([this, filePath]()
  {
    // An earlier queued load may have installed it while this request waited.
    if (GetCategoryByFileName(filePath) == kml::kInvalidMarkGroupId)
      ReloadBookmarkRoutine(filePath, filePath);
    else
      NotifyAboutFinishAsyncLoading(std::make_shared<KMLDataCollection>());
  });
}

void BookmarkManager::ReloadBookmark(FileUpdatePtr update, std::string const & sourcePath,
                                     std::function<void(bool)> onFinished)
{
  CHECK(update, ());
  QueueBookmarkLoad([this, update = std::move(update), sourcePath, onFinished = std::move(onFinished)]() mutable
  {
    auto const filePath = update->m_filePath;
    ReloadBookmarkRoutine(filePath, sourcePath, std::move(update), std::move(onFinished));
  });
}

void BookmarkManager::QueueBookmarkLoad(std::function<void()> load)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (!m_loadBookmarksFinished || m_asyncLoadingInProgress)
  {
    m_bookmarkLoadingQueue.push_back(std::move(load));
    return;
  }
  NotifyAboutStartAsyncLoading();
  load();
}

void BookmarkManager::LoadBookmarkRoutine(std::string const & filePath, bool isTemporaryFile)
{
  GetPlatform().RunTask(Platform::Thread::File, [this, filePath, isTemporaryFile]()
  {
    if (m_needTeardown)
      return;

    auto collection = std::make_shared<KMLDataCollection>();

    // Convert KMZ/KMB files to temp KML file and copy KML/GPX/GeoJson to temp file.
    for (auto const & fileToLoad : GetKMLOrGPXFilesPathsToLoad(filePath))
    {
      std::unique_ptr<kml::FileData> kmlData;
      if (auto const fileType = GetFileType(fileToLoad))
      {
        switch (*fileType)
        {
        case FileType::Kml: kmlData = LoadKmlFile(fileToLoad, FileType::Kml); break;
        case FileType::Gpx: kmlData = LoadKmlFile(fileToLoad, FileType::Gpx); break;
        case FileType::GeoJson: kmlData = LoadKmlFile(fileToLoad, FileType::GeoJson); break;
        case FileType::Json: kmlData = LoadKmlFile(fileToLoad, FileType::Json); break;
        default: ASSERT(false, ("Unsupported bookmarks file type", (*fileType)));
        }
      }
      else
        ASSERT(false, ("Unknown file type for ", filePath));

      base::DeleteFileX(fileToLoad);

      if (m_needTeardown)
        return;

      if (kmlData && kmlData->HasContent())
      {
        // Set last modified date for imported tracks before saving them, if it wasn't set in KML/GPX file.
        if (kmlData->m_categoryData.m_lastModified == kml::Timestamp{})
          kmlData->m_categoryData.m_lastModified = FileModificationTimestamp(filePath);

        auto kmlFileToLoad =
            GenerateValidAndUniqueFilePath(base::GetNameFromFullPathWithoutExt(fileToLoad), FileType::Kml);

        if (!SaveKmlFileSafe(*kmlData, kmlFileToLoad, FileType::Kml))
          base::DeleteFileX(kmlFileToLoad);
        else
          collection->emplace_back(std::move(kmlFileToLoad), std::move(kmlData));
      }
    }

    if (m_needTeardown)
      return;

    NotifyAboutFile(!collection->empty() /* success */, filePath, isTemporaryFile);
    NotifyAboutFinishAsyncLoading(std::move(collection));
  });
}

void BookmarkManager::ReloadBookmarkRoutine(std::string const & filePath, std::string const & sourcePath,
                                            FileUpdatePtr update, std::function<void(bool)> onFinished)
{
  GetPlatform().RunTask(Platform::Thread::File,
                        [this, filePath, sourcePath, update = std::move(update), onFinished = std::move(onFinished)]()
  {
    if (m_needTeardown)
      return;

    std::unique_ptr<kml::FileData> kmlData;
    if (auto const fileType = GetFileType(sourcePath))
    {
      switch (*fileType)
      {
      case FileType::Kml: kmlData = LoadKmlFile(sourcePath, FileType::Kml); break;
      case FileType::Gpx: kmlData = LoadKmlFile(sourcePath, FileType::Gpx); break;
      default: ASSERT(false, ("Unsupported bookmarks file type", (*fileType)));
      }
    }
    else
      ASSERT(false, ("Unknown file type for ", filePath));

    if (m_needTeardown)
      return;

    auto collection = std::make_shared<KMLDataCollection>();
    if (kmlData)
      collection->emplace_back(std::move(filePath), std::move(kmlData));

    if (m_needTeardown)
      return;

    NotifyAboutFinishAsyncLoading(std::move(collection), update, onFinished);
  });
}

void BookmarkManager::NotifyAboutStartAsyncLoading()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (m_needTeardown)
    return;

  m_asyncLoadingInProgress = true;
  if (m_asyncLoadingCallbacks.m_onStarted != nullptr)
    m_asyncLoadingCallbacks.m_onStarted();
}

void BookmarkManager::NotifyAboutFinishAsyncLoading(KMLDataCollectionPtr && collection, FileUpdatePtr update,
                                                    std::function<void(bool)> onFinished)
{
  if (m_needTeardown)
    return;

  GetPlatform().RunTask(Platform::Thread::Gui,
                        [this, collection, update = std::move(update), onFinished = std::move(onFinished)]()
  {
    bool const canApply = !update || (IsFileUpdateCurrent(*update) &&
                                      (update->m_groupId == kml::kInvalidMarkGroupId || !collection->empty()));
    if (!canApply)
    {
      // A newer local edit or an unreadable incoming file must not leave the loaded category out of step with
      // its file. Persist the current category; the caller retains the incoming bytes under a separate name.
      auto const groupId = GetCategoryByFileName(update->m_filePath);
      if (groupId != kml::kInvalidMarkGroupId)
        SaveBookmarks({groupId});
    }
    else if (!collection->empty())
    {
      CreateCategories(std::move(*collection), true /* autoSave */);
    }
    else if (!m_loadBookmarksFinished)
    {
      // Create an empty default category if nothing was loaded. Called on the first launch after async LoadBookmarks.
      /// @todo We don't have any valid category in a timeframe between starting the app and finishing async
      /// LoadBookmarks.

      CheckAndResetLastIds();
      CheckAndCreateDefaultCategory();
    }

    m_loadBookmarksFinished = true;

    if (!m_bookmarkLoadingQueue.empty())
    {
      // Pop from the queue first, load bookmarks next. Avoid possible races if this thread gets stuck.
      auto load = std::move(m_bookmarkLoadingQueue.front());
      m_bookmarkLoadingQueue.pop_front();

      ASSERT(m_asyncLoadingInProgress, ());
      load();
    }
    else
    {
      m_asyncLoadingInProgress = false;
      if (m_asyncLoadingCallbacks.m_onFinished != nullptr)
        m_asyncLoadingCallbacks.m_onFinished();
    }
    if (onFinished)
      onFinished(canApply);
  });
}

void BookmarkManager::NotifyAboutFile(bool success, std::string const & filePath, bool isTemporaryFile)
{
  if (m_needTeardown)
    return;

  GetPlatform().RunTask(Platform::Thread::Gui, [this, success, filePath, isTemporaryFile]()
  {
    if (success)
    {
      if (m_asyncLoadingCallbacks.m_onFileSuccess != nullptr)
        m_asyncLoadingCallbacks.m_onFileSuccess(filePath, isTemporaryFile);
    }
    else
    {
      if (m_asyncLoadingCallbacks.m_onFileError != nullptr)
        m_asyncLoadingCallbacks.m_onFileError(filePath, isTemporaryFile);
    }
  });
}

void BookmarkManager::MoveBookmark(kml::MarkId bmID, kml::MarkGroupId curGroupID, kml::MarkGroupId newGroupID)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  DetachBookmark(bmID, curGroupID);
  AttachBookmark(bmID, newGroupID);

  SetLastEditedBmCategory(newGroupID);
}

void BookmarkManager::UpdateBookmark(kml::MarkId bmID, kml::BookmarkData const & bm)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto * bookmark = GetBookmarkForEdit(bmID);

  auto const prevColor = bookmark->GetData().m_color;
  bookmark->SetData(bm);  // normalizes the incoming color
  ASSERT(bookmark->GetGroupId() != kml::kInvalidMarkGroupId, ());

  // Compare the full color (preset + rgba): comparing only the preset would miss custom->custom
  // edits and leave a stale last-edited color.
  auto const & newColor = bookmark->GetData().m_color;
  if (prevColor != newColor)
    SetLastEditedBmColor(newColor);
}

void BookmarkManager::ChangeTrackColor(kml::TrackId trackId, dp::Color color)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto * track = GetTrackForEdit(trackId);
  track->SetColor(color);
}

bool BookmarkManager::IsTrackEffectivelyVisible(kml::TrackId trackId) const
{
  auto const * track = GetTrack(trackId);
  return track != nullptr && track->IsVisible() && IsVisible(track->GetGroupId());
}

// The elevation selection dot and its info bubble belong to the active track selection. Show them
// only while the track is the current selection and effectively visible; otherwise a deselected or
// hidden track would keep a stale dot on the map with no Place Page.
void BookmarkManager::UpdateTrackSelectionMark(kml::TrackId trackId)
{
  auto const markId = GetTrackSelectionMarkId(trackId);
  if (markId == kml::kInvalidMarkId)
    return;

  bool const markVisible = trackId == m_selectedTrackId && IsTrackEffectivelyVisible(trackId);
  if (auto infoMark = GetMarkForEdit<TrackInfoMark>(m_trackInfoMarkId); infoMark->GetTrackId() == trackId)
    infoMark->SetIsVisible(markVisible);
  GetMarkForEdit<TrackSelectionMark>(markId)->SetIsVisible(markVisible);
}

// Sets individual track visibility independent of the parent category visibility.
// See IsTrackEffectivelyVisible() for how the two combine during rendering.
// Must be called through EditSession to ensure thread safety and change notification.
void BookmarkManager::SetTrackVisibility(kml::TrackId trackId, bool visible)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto * track = GetTrackForEdit(trackId);
  if (track == nullptr || track->IsVisible() == visible)
    return;

  // GetTrackForEdit() already marked the line dirty; the lightweight setter avoids copying the
  // whole TrackData (geometry included) just to flip one flag.
  track->SetVisibility(visible);
  UpdateTrackSelectionMark(trackId);
}

kml::MarkGroupId BookmarkManager::LastEditedBMCategory()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  if (HasBmCategory(m_lastEditedGroupId))
    return m_lastEditedGroupId;

  for (auto const & [groupId, category] : m_categories)
    if (CategoryFileName(*category) == m_lastCategoryFileName)
      return m_lastEditedGroupId = groupId;

  m_lastEditedGroupId = CheckAndCreateDefaultCategory();
  return m_lastEditedGroupId;
}

kml::ColorData BookmarkManager::LastEditedBMColor() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  // m_lastColor is kept normalized (never the unset {None, 0}), so it is always a valid color.
  return m_lastColor;
}

void BookmarkManager::SetLastEditedBmCategory(kml::MarkGroupId groupId)
{
  // SaveState() rewrites the settings file, and a batch move calls this once per item with the same destination.
  // The file name is compared too, because LastEditedBMCategory() can fall back to CheckAndCreateDefaultCategory()
  // and leave m_lastEditedGroupId pointing at a category whose name was never persisted.
  auto fileName = CategoryFileName(*GetBmCategory(groupId));
  if (m_lastEditedGroupId == groupId && m_lastCategoryFileName == fileName)
    return;

  m_lastEditedGroupId = groupId;
  m_lastCategoryFileName = std::move(fileName);
  SaveState();
}

void BookmarkManager::SetLastEditedBmColor(kml::ColorData const & color)
{
  auto const normalized = kml::NormalizeBookmarkColorData(color);
  if (m_lastColor == normalized)
    return;

  m_lastColor = normalized;
  SaveState();
}

BookmarkCategory * BookmarkManager::GetBmCategorySafe(kml::MarkGroupId categoryId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(IsBookmarkCategory(categoryId), ());

  auto const it = m_categories.find(categoryId);
  if (it == m_categories.end())
    return nullptr;
  ASSERT_EQUAL(it->second->GetID(), categoryId, ());
  return it->second.get();
}

void BookmarkManager::GetBookmarksInfo(kml::MarkIdSet const & marks, std::vector<BookmarkInfo> & bookmarksInfo) const
{
  bookmarksInfo.clear();
  bookmarksInfo.reserve(marks.size());
  for (auto markId : marks)
  {
    if (IsBookmark(markId))
    {
      auto const * bm = GetBookmark(markId);
      bookmarksInfo.emplace_back(markId, &bm->GetData());
    }
  }
}

// static
void BookmarkManager::GetBookmarkGroupsInfo(MarksChangesTracker::GroupMarkIdSet const & groups,
                                            std::vector<BookmarkGroupInfo> & groupsInfo)
{
  groupsInfo.clear();
  groupsInfo.reserve(groups.size());
  for (auto const & groupMarks : groups)
  {
    auto const & markIds = groupMarks.second;
    groupsInfo.emplace_back(groupMarks.first, kml::MarkIdCollection(markIds.begin(), markIds.end()));
  }
}

void BookmarkManager::SendBookmarksChanges(MarksChangesTracker const & changesTracker)
{
  std::vector<BookmarkInfo> bookmarksInfo;

  if (m_callbacks.m_createdBookmarksCallback != nullptr)
  {
    GetBookmarksInfo(changesTracker.GetCreatedMarkIds(), bookmarksInfo);
    if (!bookmarksInfo.empty())
      m_callbacks.m_createdBookmarksCallback(bookmarksInfo);
  }

  if (m_callbacks.m_updatedBookmarksCallback != nullptr)
  {
    GetBookmarksInfo(changesTracker.GetUpdatedMarkIds(), bookmarksInfo);
    if (!bookmarksInfo.empty())
      m_callbacks.m_updatedBookmarksCallback(bookmarksInfo);
  }

  std::vector<BookmarkGroupInfo> groupsInfo;

  if (m_callbacks.m_attachedBookmarksCallback != nullptr)
  {
    GetBookmarkGroupsInfo(changesTracker.GetAttachedBookmarks(), groupsInfo);
    if (!groupsInfo.empty())
      m_callbacks.m_attachedBookmarksCallback(groupsInfo);
  }

  if (m_callbacks.m_detachedBookmarksCallback != nullptr)
  {
    GetBookmarkGroupsInfo(changesTracker.GetDetachedBookmarks(), groupsInfo);
    if (!groupsInfo.empty())
      m_callbacks.m_detachedBookmarksCallback(groupsInfo);
  }

  if (m_callbacks.m_deletedBookmarksCallback != nullptr)
  {
    kml::MarkIdCollection bookmarkIds;
    auto const & removedIds = changesTracker.GetRemovedMarkIds();
    bookmarkIds.reserve(removedIds.size());
    for (auto markId : removedIds)
      if (IsBookmark(markId))
        bookmarkIds.push_back(markId);
    if (!bookmarkIds.empty())
      m_callbacks.m_deletedBookmarksCallback(bookmarkIds);
  }
}

void BookmarkManager::NotifyBookmarksChanged()
{
  if (m_bookmarksChangedCallback != nullptr)
    m_bookmarksChangedCallback();
}

bool BookmarkManager::HasBmCategory(kml::MarkGroupId groupId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return (IsBookmarkCategory(groupId) && GetBmCategorySafe(groupId) != nullptr);
}

bool BookmarkManager::HasBookmark(kml::MarkId markId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(IsBookmark(markId), ());
  return (GetBookmark(markId) != nullptr);
}

bool BookmarkManager::HasTrack(kml::TrackId trackId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT_NOT_EQUAL(trackId, kml::kInvalidTrackId, ());
  return (GetTrack(trackId) != nullptr);
}

void BookmarkManager::UpdateBmGroupIdList()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  size_t const count = m_categories.size();

  m_unsortedBmGroupsIdList.clear();
  m_unsortedBmGroupsIdList.resize(count);
  size_t i{0};
  for (auto const & [markGroupId, _] : m_categories)
    m_unsortedBmGroupsIdList[i++] = markGroupId;
}

std::vector<kml::MarkGroupId> BookmarkManager::GetSortedBmGroupIdList() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  std::vector<kml::MarkGroupId> sortedList;
  size_t const count = m_categories.size();
  sortedList.reserve(count);

  using PairT = std::pair<kml::MarkGroupId, BookmarkCategory const *>;
  std::vector<PairT> vec;
  vec.reserve(count);
  for (auto const & [markGroupId, categoryPtr] : m_categories)
    vec.emplace_back(markGroupId, categoryPtr.get());

  std::sort(vec.begin(), vec.end(), [](PairT const & lhs, PairT const & rhs)
  { return lhs.second->GetLastModifiedTime() > rhs.second->GetLastModifiedTime(); });

  for (size_t i = 0; i < count; ++i)
    sortedList.push_back(vec[i].first);

  return sortedList;
}

kml::MarkGroupId BookmarkManager::CreateBookmarkCategory(kml::CategoryData && data, bool autoSave /* = true */)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  // Text formats omit category IDs; allocate one when the loaded category has none.
  if (data.m_id == kml::kInvalidMarkGroupId)
    data.m_id = UserMarkIdStorage::Instance().GetNextCategoryId();
  auto groupId = data.m_id;

  CHECK_EQUAL(m_categories.count(groupId), 0, ());
  m_categories.emplace(groupId, std::make_unique<BookmarkCategory>(std::move(data), autoSave));
  UpdateBmGroupIdList();
  m_changesTracker.OnAddGroup(groupId);
  return groupId;
}

kml::MarkGroupId BookmarkManager::CreateBookmarkCategory(std::string const & name, bool autoSave)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const groupId = UserMarkIdStorage::Instance().GetNextCategoryId();
  CHECK_EQUAL(m_categories.count(groupId), 0, ());
  m_categories[groupId] = std::make_unique<BookmarkCategory>(name, groupId, autoSave);
  UpdateBmGroupIdList();
  m_changesTracker.OnAddGroup(groupId);
  NotifyBookmarksChanged();
  return groupId;
}

void BookmarkManager::UpdateBookmarkCategory(kml::MarkGroupId groupId, kml::CategoryData && data)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const it = m_categories.find(groupId);
  CHECK(it != m_categories.end(), (groupId));
  // UI and search retain the group ID when a category is reloaded from its file.
  ClearGroup(groupId);
  data.m_id = groupId;
  auto const fileSaveState = it->second->m_fileSaveState;
  ++fileSaveState->m_revision;
  it->second = std::make_unique<BookmarkCategory>(std::move(data), false /* autoSave */);
  it->second->m_fileSaveState = fileSaveState;
  m_changesTracker.OnAddGroup(groupId);
}

kml::MarkGroupId BookmarkManager::CheckAndCreateDefaultCategory()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (m_categories.empty())
    return CreateBookmarkCategory(m_callbacks.m_getStringsBundle().GetString("core_my_places"));
  return m_categories.cbegin()->first;
}

void BookmarkManager::CheckAndResetLastIds()
{
  auto & idStorage = UserMarkIdStorage::Instance();
  if (m_categories.empty())
    idStorage.ResetCategoryId();
  if (m_bookmarks.empty())
    idStorage.ResetBookmarkId();
  if (m_tracks.empty())
    idStorage.ResetTrackId();
}

bool BookmarkManager::DeleteBmCategory(kml::MarkGroupId groupId, bool permanently)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto it = m_categories.find(groupId);
  if (it == m_categories.end())
    return false;

  auto const fileSaveState = it->second->m_fileSaveState;
  std::lock_guard const saveLock(fileSaveState->m_mutex);
  // Preserve edits that have not yet been written by queued autosaves.
  if (!permanently && fileSaveState->m_pendingCount != 0 && !SaveBookmarkCategory(groupId))
    return false;

  // The file goes first: a category that is gone from the memory while its file is still in the bookmarks
  // directory comes back on the next launch, and iCloud synchronization uploads it again as a new one.
  auto const & filePath = it->second->GetFileName();
  if (Platform::IsFileExistsByFullPath(filePath))
  {
    if (permanently)
    {
      if (!base::DeleteFileX(filePath))
      {
        LOG(LERROR, ("Failed to delete the category at", filePath));
        return false;
      }
      LOG(LINFO, ("Category at", filePath, "is deleted"));
    }
    else
    {
      if (!MoveBookmarkFileToTrash(filePath))
        return false;
    }
  }

  fileSaveState->m_cancelled = true;
  ClearGroup(groupId);
  m_changesTracker.OnDeleteGroup(groupId);
  m_categories.erase(it);
  UpdateBmGroupIdList();
  return true;
}

namespace
{
class BestUserMarkFinder
{
public:
  explicit BestUserMarkFinder(BookmarkManager::TTouchRectHolder const & rectHolder,
                              BookmarkManager::TFindOnlyVisibleChecker const & findOnlyVisible,
                              BookmarkManager const * manager)
    : m_rectHolder(rectHolder)
    , m_findOnlyVisible(findOnlyVisible)
    , m_d(std::numeric_limits<double>::max())
    , m_mark(nullptr)
    , m_manager(manager)
  {}

  bool operator()(kml::MarkGroupId groupId)
  {
    auto const groupType = BookmarkManager::GetGroupType(groupId);
    if (auto const * p = m_manager->FindMarkInRect(groupId, m_rectHolder(groupType), m_findOnlyVisible(groupType), m_d))
    {
      m_mark = p;
      return true;
    }
    return false;
  }

  UserMark const * GetFoundMark() const { return m_mark; }

private:
  BookmarkManager::TTouchRectHolder const m_rectHolder;
  BookmarkManager::TFindOnlyVisibleChecker const m_findOnlyVisible;
  double m_d;
  UserMark const * m_mark;
  BookmarkManager const * m_manager;
};
}  // namespace

UserMark const * BookmarkManager::FindNearestUserMark(TTouchRectHolder const & holder,
                                                      TFindOnlyVisibleChecker const & findOnlyVisible) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  // Among the marks inside the rect (if any) finder stores the closest one to its center.
  BestUserMarkFinder finder(holder, findOnlyVisible, this);

  // For each type X in the condition, ordered by priority:
  //  - look for the closest mark among the marks of the same type X.
  //  - if the mark has been found, stop looking for a closer one in the other types.
  if (finder(UserMark::Type::ROUTING) || finder(UserMark::Type::ROAD_WARNING) || finder(UserMark::Type::SEARCH) ||
      finder(UserMark::Type::API))
  {
    return finder.GetFoundMark();
  }

  // Look for the closest bookmark.
  for (auto const & pair : m_categories)
    finder(pair.first);

  if (finder.GetFoundMark() != nullptr)
    return finder.GetFoundMark();

  // Look for the closest TRACK_INFO or TRACK_SELECTION mark.
  finder(UserMark::Type::TRACK_INFO);
  finder(UserMark::Type::TRACK_SELECTION);

  return finder.GetFoundMark();
}

UserMarkLayer * BookmarkManager::GetGroup(kml::MarkGroupId groupId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (groupId < UserMark::Type::USER_MARK_TYPES_COUNT)
  {
    CHECK_GREATER(groupId, 0, ());
    return m_userMarkLayers[static_cast<size_t>(groupId - 1)].get();
  }

  auto const catIt = m_categories.find(groupId);
  CHECK(catIt != m_categories.end(), (groupId));
  ASSERT_EQUAL(catIt->second->GetID(), groupId, ());
  return catIt->second.get();
}

void BookmarkManager::CreateCategories(KMLDataCollection && dataCollection, bool autoSave /* = false */)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  kml::GroupIdSet loadedGroups;

  bool isUpdating = false;
  for (auto const & [fileName, fileDataPtr] : dataCollection)
  {
    auto & fileData = *fileDataPtr;
    auto & categoryData = fileData.m_categoryData;
    auto groupId = GetCategoryByFileName(fileName);

    // A file's modification time provides ordering when its category timestamp is absent.
    if (categoryData.m_lastModified == kml::Timestamp{})
      categoryData.m_lastModified = fileName.empty() ? kml::TimestampClock::now() : FileModificationTimestamp(fileName);

    if (!UserMarkIdStorage::Instance().CheckIds(fileData) || HasDuplicatedIds(fileData))
    {
      LOG(LINFO, ("Reset bookmark ids in the file", fileName));
      ResetIds(fileData);
    }

    SetUniqueName(categoryData, groupId);

    UserMarkIdStorage::Instance().EnableSaving(false);

    // Set autoSave = false now to avoid useless saving in NotifyChanges().
    // autoSave flag will be assigned in the end of this function.
    if (groupId != kml::kInvalidMarkGroupId)
    {
      isUpdating = true;
      UpdateBookmarkCategory(groupId, std::move(categoryData));
    }
    else
      groupId = CreateBookmarkCategory(std::move(categoryData), false /* autoSave */);
    loadedGroups.insert(groupId);
    auto * group = GetBmCategory(groupId);
    group->SetFileName(fileName);

    for (auto & bmData : fileData.m_bookmarksData)
    {
      auto * bm = CreateBookmark(std::move(bmData));
      bm->Attach(groupId);
      group->m_userMarks.insert(bm->GetId());
      m_changesTracker.OnAttachBookmark(bm->GetId(), groupId);
    }
    for (auto & trackData : fileData.m_tracksData)
    {
      auto track = std::make_unique<Track>(std::move(trackData));
      auto * t = AddTrack(std::move(track));
      t->Attach(groupId);
      group->m_tracks.insert(t->GetId());
    }
    for (auto & area : fileData.m_areasData)
    {
      auto const areaId = ++m_lastAreaId;
      area.m_id = areaId;
      m_areas.emplace(areaId, AreaEntry{std::move(area), groupId});
      group->AttachArea(areaId);
      m_changesTracker.OnAddArea(areaId);
    }
    UpdateTrackMarksVisibility(groupId);
    UserMarkIdStorage::Instance().EnableSaving(true);
  }
  // Reloads must not overwrite synchronized files and trigger new sync events.
  NotifyChanges(!isUpdating /* saveChangesOnDisk */);

  for (auto const & groupId : loadedGroups)
    GetBmCategory(groupId)->EnableAutoSave(autoSave);
}

bool BookmarkManager::HasDuplicatedIds(kml::FileData const & fileData) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  if (fileData.m_categoryData.m_id != kml::kInvalidMarkGroupId &&
      m_categories.find(fileData.m_categoryData.m_id) != m_categories.cend())
  {
    return true;
  }

  for (auto const & b : fileData.m_bookmarksData)
    if (b.m_id != kml::kInvalidMarkId && m_bookmarks.count(b.m_id) > 0)
      return true;

  for (auto const & t : fileData.m_tracksData)
    if (t.m_id != kml::kInvalidTrackId && m_tracks.count(t.m_id) > 0)
      return true;

  return false;
}

void BookmarkManager::SetUniqueName(kml::CategoryData & data, kml::MarkGroupId excludedGroupId)
{
  auto originalName = kml::GetDefaultStr(data.m_name);
  if (originalName.empty())
  {
    originalName = kDefaultBookmarksFileName;
    kml::SetDefaultStr(data.m_name, originalName);
  }

  auto uniqueName = originalName;
  int counter = 0;
  while (GetCategoryId(uniqueName, excludedGroupId) != kml::kInvalidMarkGroupId)
    uniqueName = originalName + strings::to_string(++counter);

  if (counter > 0)
  {
    auto const sameCategoryId = GetCategoryId(originalName);
    if (data.m_id != kml::kInvalidMarkGroupId && data.m_id < sameCategoryId)
      SetCategoryName(sameCategoryId, uniqueName);
    else
      kml::SetDefaultStr(data.m_name, uniqueName);
  }
}

std::unique_ptr<kml::FileData> BookmarkManager::CollectBmGroupKMLData(BookmarkCategory const * group) const
{
  auto kmlData = std::make_unique<kml::FileData>();
  kmlData->m_categoryData = group->GetCategoryData();
  auto const & markIds = group->GetUserMarks();
  kmlData->m_bookmarksData.reserve(markIds.size());
  for (auto it = markIds.rbegin(); it != markIds.rend(); ++it)
  {
    auto const * bm = GetBookmark(*it);
    kmlData->m_bookmarksData.emplace_back(bm->GetData());
  }
  auto const & lineIds = group->GetUserLines();
  kmlData->m_tracksData.reserve(lineIds.size());
  for (auto trackId : lineIds)
  {
    auto const * track = GetTrack(trackId);
    kmlData->m_tracksData.emplace_back(track->GetData());
  }
  for (auto areaId : group->GetUserAreas())
    kmlData->m_areasData.push_back(*GetArea(areaId));
  return kmlData;
}

bool BookmarkManager::SaveBookmarkCategory(kml::MarkGroupId groupId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto collection = PrepareToSaveBookmarks({groupId});
  if (!collection || collection->empty())
    return false;
  auto const & file = collection->front().first;
  auto & kmlData = *collection->front().second;
  return SaveKmlFileByExt(kmlData, file);
}

bool BookmarkManager::SaveBookmarkCategory(kml::MarkGroupId groupId, Writer & writer, FileType fileType) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto * group = GetBmCategory(groupId);
  auto kmlData = CollectBmGroupKMLData(group);
  return SaveKmlData(*kmlData, writer, fileType);
}

BookmarkManager::KMLDataCollectionPtr BookmarkManager::PrepareToSaveBookmarksForTrack(kml::TrackId trackId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const & track = GetTrack(trackId);

  auto fileData = std::make_unique<kml::FileData>();
  kml::SetDefaultStr(fileData->m_categoryData.m_name, track->GetName());
  fileData->m_tracksData.push_back(track->GetData());

  auto collection = std::make_shared<KMLDataCollection>();
  collection->emplace_back("", std::move(fileData));
  return collection;
}

BookmarkManager::KMLDataCollectionPtr BookmarkManager::PrepareToSaveBookmarks(
    kml::GroupIdCollection const & groupIdCollection)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  std::string const fileDir = GetBookmarksDirectory();

  if (!Platform::IsFileExistsByFullPath(fileDir) && !Platform::MkDirChecked(fileDir))
    return nullptr;

  auto collection = std::make_shared<KMLDataCollection>();
  // Tracks paths picked earlier in this batch so that two new categories
  // whose names truncate to the same basename don't collide on disk before
  // any of them is actually written.
  std::unordered_set<std::string> reservedPaths;
  for (auto const groupId : groupIdCollection)
  {
    auto * group = GetBmCategory(groupId);

    std::string file = group->GetFileName();
    if (file.empty())
    {
      std::string base = TruncateToValidFileName(RemoveInvalidSymbols(group->GetName()));
      if (base.empty())
        base = kDefaultBookmarksFileName;

      file = GenerateUniqueFileName(fileDir, base, kKmlExtension);
      for (size_t i = 1; reservedPaths.contains(file); ++i)
        file = GenerateUniqueFileName(fileDir, base + std::to_string(i), kKmlExtension);
      group->SetFileName(file);
    }

    reservedPaths.insert(file);
    collection->emplace_back(std::move(file), CollectBmGroupKMLData(group));
  }
  return collection;
}

void BookmarkManager::SaveBookmarks(kml::GroupIdCollection const & groupIdCollection)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  if (groupIdCollection.empty())
    return;

  auto kmlDataCollection = PrepareToSaveBookmarks(groupIdCollection);
  if (!kmlDataCollection)
    return;

  // Saving bookmarks invoked. Log in main (UI) thread to check reasonable necessity.
  LOG(LINFO, ("See async files below (SaveKmlFileSafe)"));

  std::vector<std::shared_ptr<BookmarkCategory::FileSaveState>> fileSaveStates;
  fileSaveStates.reserve(groupIdCollection.size());
  for (auto const groupId : groupIdCollection)
  {
    auto const state = GetBmCategory(groupId)->m_fileSaveState;
    ++state->m_revision;
    ++state->m_pendingCount;
    fileSaveStates.push_back(state);
  }
  CHECK_EQUAL(fileSaveStates.size(), kmlDataCollection->size(), ());

  auto save = [kmlDataCollection = std::move(kmlDataCollection), fileSaveStates = std::move(fileSaveStates)]()
  {
    for (size_t i = 0; i < kmlDataCollection->size(); ++i)
    {
      auto const & state = fileSaveStates[i];
      std::lock_guard const saveLock(state->m_mutex);
      SCOPE_GUARD(pendingCountGuard, [&]() { --state->m_pendingCount; });
      if (state->m_cancelled)
        continue;
      auto const & kmlItem = (*kmlDataCollection)[i];
      SaveKmlFileByExt(*kmlItem.second, kmlItem.first);
    }
  };
  if (m_testModeEnabled)
    save();
  else
    GetPlatform().RunTask(Platform::Thread::File, std::move(save));
}

void BookmarkManager::PrepareTrackFileForSharing(kml::TrackId trackId, SharingHandler && handler, FileType fileType)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(handler, ());
  auto collection = PrepareToSaveBookmarksForTrack(trackId);
  if (m_testModeEnabled)
  {
    handler(GetFileForSharing(std::move(collection), fileType));
  }
  else
  {
    GetPlatform().RunTask(Platform::Thread::File, [collection = std::move(collection), handler = std::move(handler),
                                                   fileType = fileType]() mutable
    { handler(GetFileForSharing(std::move(collection), fileType)); });
  }
}

void BookmarkManager::PrepareFileForSharing(kml::GroupIdCollection && categoriesIds, SharingHandler && handler,
                                            FileType fileType)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(handler, ());
  // Reject unsupported exports before copying polygon geometry or creating files.
  if (fileType == FileType::Gpx)
  {
    for (auto const groupId : categoriesIds)
    {
      if (!GetAreaIds(groupId).empty())
      {
        handler(SharingResult({groupId}, SharingResult::Code::FileError, "Polygon areas cannot be exported as GPX."));
        return;
      }
    }
  }
  if (categoriesIds.size() == 1 && IsCategoryEmpty(categoriesIds.front()))
  {
    handler(SharingResult(std::move(categoriesIds), SharingResult::Code::EmptyCategory));
    return;
  }

  auto collection = PrepareToSaveBookmarks(categoriesIds);
  if (!collection || collection->empty())
  {
    handler(SharingResult(std::move(categoriesIds), SharingResult::Code::FileError));
    return;
  }

  if (m_testModeEnabled)
  {
    handler(GetFileForSharing(std::move(collection), fileType));
  }
  else
  {
    GetPlatform().RunTask(Platform::Thread::File, [collection = std::move(collection), handler = std::move(handler),
                                                   fileType = fileType]() mutable
    { handler(GetFileForSharing(std::move(collection), fileType)); });
  }
}

void BookmarkManager::PrepareAllFilesForSharing(SharingHandler && handler)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(handler, ());
  PrepareFileForSharing(decltype(m_unsortedBmGroupsIdList){m_unsortedBmGroupsIdList}, std::move(handler),
                        FileType::Kml);
}

bool BookmarkManager::AreAllCategoriesEmpty() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  for (auto const & c : m_categories)
    if (!c.second->IsEmpty())
      return false;
  return true;
}

bool BookmarkManager::IsCategoryEmpty(kml::MarkGroupId categoryId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return GetBmCategory(categoryId)->IsEmpty();
}

bool BookmarkManager::IsUsedCategoryName(std::string const & name) const
{
  return GetCategoryId(name) != kml::kInvalidMarkGroupId;
}

bool BookmarkManager::AreAllCategoriesVisible() const
{
  return CheckVisibility(true /* isVisible */);
}

bool BookmarkManager::AreAllCategoriesInvisible() const
{
  return CheckVisibility(false /* isVisible */);
}

bool BookmarkManager::CheckVisibility(bool isVisible) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  for (auto const & category : m_categories)
    if (category.second->IsVisible() != isVisible)
      return false;

  return true;
}

void BookmarkManager::SetAllCategoriesVisibility(bool visible)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto session = GetEditSession();
  for (auto const & category : m_categories)
    category.second->SetIsVisible(visible);
}

void BookmarkManager::SetNotificationsEnabled(bool enabled)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (m_notificationsEnabled == enabled)
    return;

  m_notificationsEnabled = enabled;
  if (m_notificationsEnabled && m_openedEditSessionsCount == 0)
    NotifyChanges(true /* saveChangesOnDisk */);
}

bool BookmarkManager::AreNotificationsEnabled() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_notificationsEnabled;
}

void BookmarkManager::EnableTestMode(bool enable)
{
  UserMarkIdStorage::Instance().EnableSaving(!enable);
  m_testModeEnabled = enable;
}

void BookmarkManager::FilterInvalidBookmarks(kml::MarkIdCollection & bookmarks) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  base::EraseIf(bookmarks, [this](kml::MarkId const & id) { return GetBookmark(id) == nullptr; });
}

void BookmarkManager::FilterInvalidTracks(kml::TrackIdCollection & tracks) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  base::EraseIf(tracks, [this](kml::TrackId const & id) { return GetTrack(id) == nullptr; });
}

kml::GroupIdSet BookmarkManager::MarksChangesTracker::GetAllGroupIds() const
{
  auto const & groupIds = m_bmManager->GetUnsortedBmGroupsIdList();
  kml::GroupIdSet resultingSet(groupIds.begin(), groupIds.end());

  for (uint32_t i = 1; i < UserMark::USER_MARK_TYPES_COUNT; ++i)
    resultingSet.insert(static_cast<kml::MarkGroupId>(i));
  return resultingSet;
}

bool BookmarkManager::MarksChangesTracker::IsGroupVisible(kml::MarkGroupId groupId) const
{
  return m_bmManager->IsVisible(groupId);
}

kml::MarkIdSet const & BookmarkManager::MarksChangesTracker::GetGroupPointIds(kml::MarkGroupId groupId) const
{
  return m_bmManager->GetUserMarkIds(groupId);
}

kml::TrackIdSet const & BookmarkManager::MarksChangesTracker::GetGroupLineIds(kml::MarkGroupId groupId) const
{
  return m_bmManager->GetTrackIds(groupId);
}

kml::AreaIdSet const & BookmarkManager::MarksChangesTracker::GetGroupAreaIds(kml::MarkGroupId groupId) const
{
  return m_bmManager->GetAreaIds(groupId);
}

kml::AreaData const * BookmarkManager::MarksChangesTracker::GetUserArea(kml::AreaId areaId) const
{
  return m_bmManager->GetArea(areaId);
}

df::UserPointMark const * BookmarkManager::MarksChangesTracker::GetUserPointMark(kml::MarkId markId) const
{
  return m_bmManager->GetMark(markId);
}

df::UserLineMark const * BookmarkManager::MarksChangesTracker::GetUserLineMark(kml::TrackId lineId) const
{
  return m_bmManager->GetTrack(lineId);
}

void BookmarkManager::MarksChangesTracker::OnAddMark(kml::MarkId markId)
{
  m_createdMarks.insert(markId);
}

void BookmarkManager::MarksChangesTracker::OnDeleteMark(kml::MarkId markId)
{
  auto const it = m_createdMarks.find(markId);
  if (it != m_createdMarks.end())
  {
    m_createdMarks.erase(it);
  }
  else
  {
    m_updatedMarks.erase(markId);
    m_removedMarks.insert(markId);
  }
}

void BookmarkManager::MarksChangesTracker::OnUpdateMark(kml::MarkId markId)
{
  if (m_createdMarks.find(markId) == m_createdMarks.end())
    m_updatedMarks.insert(markId);
}

void BookmarkManager::MarksChangesTracker::OnUpdateLine(kml::TrackId lineId)
{
  if (m_createdLines.find(lineId) == m_createdLines.end())
    m_updatedLines.insert(lineId);
}

void BookmarkManager::MarksChangesTracker::OnUpdateLineForRendering(kml::TrackId lineId, kml::MarkGroupId groupId)
{
  OnUpdateLine(lineId);
  OnUpdateGroup(groupId);
}

void BookmarkManager::MarksChangesTracker::InsertBookmark(kml::MarkId markId, kml::MarkGroupId catId,
                                                          GroupMarkIdSet & setToInsert, GroupMarkIdSet & setToErase)
{
  auto const itCat = setToErase.find(catId);
  if (itCat != setToErase.end())
  {
    auto const it = itCat->second.find(markId);
    if (it != itCat->second.end())
    {
      itCat->second.erase(it);
      if (itCat->second.empty())
        setToErase.erase(itCat);
      return;
    }
  }
  setToInsert[catId].insert(markId);
}

// static
bool BookmarkManager::MarksChangesTracker::HasBookmarkCategories(kml::GroupIdSet const & groupIds)
{
  return std::any_of(groupIds.cbegin(), groupIds.cend(), BookmarkManager::IsBookmarkCategory);
}

void BookmarkManager::MarksChangesTracker::OnAttachBookmark(kml::MarkId markId, kml::MarkGroupId catId)
{
  InsertBookmark(markId, catId, m_attachedBookmarks, m_detachedBookmarks);
}

void BookmarkManager::MarksChangesTracker::OnDetachBookmark(kml::MarkId markId, kml::MarkGroupId catId)
{
  InsertBookmark(markId, catId, m_detachedBookmarks, m_attachedBookmarks);
}

void BookmarkManager::MarksChangesTracker::OnAddLine(kml::TrackId lineId)
{
  m_createdLines.insert(lineId);
}

void BookmarkManager::MarksChangesTracker::OnDeleteLine(kml::TrackId lineId)
{
  if (m_createdLines.erase(lineId) == 0)
  {
    m_updatedLines.erase(lineId);
    m_removedLines.insert(lineId);
  }
}

void BookmarkManager::MarksChangesTracker::OnAddArea(kml::AreaId areaId)
{
  m_createdAreas.insert(areaId);
}

void BookmarkManager::MarksChangesTracker::OnDeleteArea(kml::AreaId areaId)
{
  if (m_createdAreas.erase(areaId) == 0)
  {
    m_updatedAreas.erase(areaId);
    m_removedAreas.insert(areaId);
  }
}

void BookmarkManager::MarksChangesTracker::OnUpdateArea(kml::AreaId areaId)
{
  if (!m_createdAreas.contains(areaId))
    m_updatedAreas.insert(areaId);
}

void BookmarkManager::MarksChangesTracker::OnAddGroup(kml::MarkGroupId groupId)
{
  m_createdGroups.insert(groupId);
}

void BookmarkManager::MarksChangesTracker::OnDeleteGroup(kml::MarkGroupId groupId)
{
  m_updatedGroups.erase(groupId);
  m_becameVisibleGroups.erase(groupId);
  m_becameInvisibleGroups.erase(groupId);

  auto const it = m_createdGroups.find(groupId);
  if (it != m_createdGroups.end())
    m_createdGroups.erase(it);

  m_removedGroups.insert(groupId);
}

void BookmarkManager::MarksChangesTracker::OnUpdateGroup(kml::MarkGroupId groupId)
{
  m_updatedGroups.insert(groupId);
}

void BookmarkManager::MarksChangesTracker::OnBecomeVisibleGroup(kml::MarkGroupId groupId)
{
  auto const it = m_becameInvisibleGroups.find(groupId);
  if (it != m_becameInvisibleGroups.end())
    m_becameInvisibleGroups.erase(it);
  else
    m_becameVisibleGroups.insert(groupId);
}

void BookmarkManager::MarksChangesTracker::OnBecomeInvisibleGroup(kml::MarkGroupId groupId)
{
  auto const it = m_becameVisibleGroups.find(groupId);
  if (it != m_becameVisibleGroups.end())
    m_becameVisibleGroups.erase(it);
  else
    m_becameInvisibleGroups.insert(groupId);
}

void BookmarkManager::MarksChangesTracker::AcceptDirtyItems()
{
  CHECK(m_updatedGroups.empty(), ());
  m_bmManager->GetDirtyGroups(m_updatedGroups);
  for (auto groupId : m_updatedGroups)
  {
    auto * userMarkLayer = m_bmManager->GetGroup(groupId);
    if (userMarkLayer->IsVisibilityChanged())
    {
      if (userMarkLayer->IsVisible())
        m_becameVisibleGroups.insert(groupId);
      else
        m_becameInvisibleGroups.insert(groupId);
    }
    userMarkLayer->ResetChanges();
  }

  kml::MarkIdSet dirtyMarks;
  for (auto const markId : m_updatedMarks)
  {
    auto const mark = m_bmManager->GetMark(markId);
    if (mark->IsDirty())
    {
      dirtyMarks.insert(markId);
      m_updatedGroups.insert(mark->GetGroupId());
      mark->ResetChanges();
    }
  }
  m_updatedMarks.swap(dirtyMarks);

  kml::TrackIdSet dirtyLines;
  for (auto const lineId : m_updatedLines)
  {
    auto const line = m_bmManager->GetTrack(lineId);
    if (line->IsDirty())
    {
      dirtyLines.insert(lineId);
      m_updatedGroups.insert(line->GetGroupId());
      line->ResetChanges();
    }
  }
  m_updatedLines.swap(dirtyLines);

  // Areas have no dirty flag: an area is changed once it's taken for edit.
  for (auto const areaId : m_updatedAreas)
  {
    auto const groupId = m_bmManager->GetAreaGroupId(areaId);
    ASSERT_NOT_EQUAL(groupId, kml::kInvalidMarkGroupId, (areaId));
    m_updatedGroups.insert(groupId);
  }

  for (auto const markId : m_createdMarks)
  {
    auto const mark = m_bmManager->GetMark(markId);
    CHECK(mark->IsDirty(), ());
    mark->ResetChanges();
  }

  for (auto const lineId : m_createdLines)
  {
    auto const line = m_bmManager->GetTrack(lineId);
    CHECK(line->IsDirty(), ());
    line->ResetChanges();
  }
}

bool BookmarkManager::MarksChangesTracker::HasChanges() const
{
  return !m_updatedGroups.empty() || !m_removedGroups.empty();
}

bool BookmarkManager::MarksChangesTracker::HasBookmarksChanges() const
{
  return HasBookmarkCategories(m_updatedGroups) || HasBookmarkCategories(m_removedGroups);
}

bool BookmarkManager::MarksChangesTracker::HasCategoriesChanges() const
{
  return HasBookmarkCategories(m_createdGroups) || HasBookmarkCategories(m_removedGroups);
}

void BookmarkManager::MarksChangesTracker::ResetChanges()
{
  m_createdGroups.clear();
  m_removedGroups.clear();

  m_updatedGroups.clear();
  m_becameVisibleGroups.clear();
  m_becameInvisibleGroups.clear();

  m_createdMarks.clear();
  m_removedMarks.clear();
  m_updatedMarks.clear();

  m_createdLines.clear();
  m_removedLines.clear();
  m_updatedLines.clear();

  m_createdAreas.clear();
  m_removedAreas.clear();
  m_updatedAreas.clear();

  m_attachedBookmarks.clear();
  m_detachedBookmarks.clear();
}

void BookmarkManager::MarksChangesTracker::AddChanges(MarksChangesTracker const & changes)
{
  if (!HasChanges())
  {
    *this = changes;
    return;
  }

  for (auto const groupId : changes.m_createdGroups)
    OnAddGroup(groupId);

  for (auto const groupId : changes.m_updatedGroups)
    OnUpdateGroup(groupId);

  for (auto const groupId : changes.m_becameVisibleGroups)
    OnBecomeVisibleGroup(groupId);

  for (auto const groupId : changes.m_becameInvisibleGroups)
    OnBecomeInvisibleGroup(groupId);

  for (auto const groupId : changes.m_removedGroups)
    OnDeleteGroup(groupId);

  for (auto const markId : changes.m_createdMarks)
    OnAddMark(markId);

  for (auto const markId : changes.m_updatedMarks)
    OnUpdateMark(markId);

  for (auto const markId : changes.m_removedMarks)
    OnDeleteMark(markId);

  for (auto const lineId : changes.m_createdLines)
    OnAddLine(lineId);

  for (auto const lineId : changes.m_removedLines)
    OnDeleteLine(lineId);

  for (auto const lineId : changes.m_updatedLines)
    OnUpdateLine(lineId);

  for (auto const areaId : changes.m_createdAreas)
    OnAddArea(areaId);

  for (auto const areaId : changes.m_updatedAreas)
    OnUpdateArea(areaId);

  for (auto const areaId : changes.m_removedAreas)
    OnDeleteArea(areaId);

  for (auto const & attachedInfo : changes.m_attachedBookmarks)
    for (auto const markId : attachedInfo.second)
      OnAttachBookmark(markId, attachedInfo.first);

  for (auto const & detachedInfo : changes.m_detachedBookmarks)
    for (auto const markId : detachedInfo.second)
      OnDetachBookmark(markId, detachedInfo.first);
}

bool BookmarkManager::Properties::GetProperty(std::string const & propertyName, std::string & value) const
{
  auto const it = m_values.find(propertyName);
  if (it == m_values.end())
    return false;
  value = it->second;
  return true;
}

bool BookmarkManager::Metadata::GetEntryProperty(std::string const & entryName, std::string const & propertyName,
                                                 std::string & value) const
{
  auto const it = m_entriesProperties.find(entryName);
  if (it == m_entriesProperties.end())
    return false;

  return it->second.GetProperty(propertyName, value);
}

BookmarkManager::EditSession::EditSession(BookmarkManager & manager) : m_bmManager(manager)
{
  m_bmManager.OnEditSessionOpened();
}

BookmarkManager::EditSession::~EditSession()
{
  m_bmManager.OnEditSessionClosed();
}

Bookmark * BookmarkManager::EditSession::CreateBookmark(kml::BookmarkData && bmData)
{
  return m_bmManager.CreateBookmark(std::move(bmData));
}

Bookmark * BookmarkManager::EditSession::CreateBookmark(kml::BookmarkData && bmData, kml::MarkGroupId groupId)
{
  return m_bmManager.CreateBookmark(std::move(bmData), groupId);
}

Track * BookmarkManager::EditSession::CreateTrack(kml::TrackData && trackData)
{
  return m_bmManager.CreateTrack(std::move(trackData));
}

Bookmark * BookmarkManager::EditSession::GetBookmarkForEdit(kml::MarkId bmId)
{
  return m_bmManager.GetBookmarkForEdit(bmId);
}

void BookmarkManager::EditSession::DeleteUserMark(kml::MarkId markId)
{
  m_bmManager.DeleteUserMark(markId);
}

void BookmarkManager::EditSession::DeleteBookmark(kml::MarkId bmId)
{
  m_bmManager.DeleteBookmark(bmId);
}

Track * BookmarkManager::EditSession::GetTrackForEdit(kml::TrackId trackId)
{
  return m_bmManager.GetTrackForEdit(trackId);
}

void BookmarkManager::EditSession::DeleteTrack(kml::TrackId trackId)
{
  m_bmManager.DeleteTrack(trackId);
}

void BookmarkManager::EditSession::DeleteArea(kml::AreaId areaId)
{
  m_bmManager.DeleteArea(areaId);
}

void BookmarkManager::EditSession::SetAreaParams(kml::AreaId areaId, std::optional<std::string> const & name,
                                                 std::optional<std::string> const & description, dp::Color color)
{
  m_bmManager.SetAreaParams(areaId, name, description, color);
}

void BookmarkManager::EditSession::DeleteBookmarksAndTracks(kml::MarkIdCollection const & bookmarkIds,
                                                            kml::TrackIdCollection const & trackIds,
                                                            kml::AreaIdCollection const & areaIds)
{
  bool deletedBookmark = false;
  for (auto const markId : bookmarkIds)
  {
    if (!m_bmManager.HasBookmark(markId))
      continue;
    m_bmManager.DeleteBookmark(markId);
    deletedBookmark = true;
  }

  for (auto const trackId : trackIds)
    if (m_bmManager.HasTrack(trackId))
      m_bmManager.DeleteTrack(trackId);

  for (auto const areaId : areaIds)
    if (m_bmManager.GetArea(areaId) != nullptr)
      m_bmManager.DeleteArea(areaId);

  // DeleteBookmark() stashes the last deleted bookmark so the Place Page can restore it, and a batch offers no
  // such undo. Reset only when this batch really stashed something: a tracks-only batch, or one whose bookmark
  // ids all turned out to be stale, must leave an unrelated single deletion's undo alone.
  if (deletedBookmark)
    m_bmManager.ResetRecentlyDeletedBookmark();
}

void BookmarkManager::EditSession::MoveBookmarksAndTracks(kml::MarkIdCollection const & bookmarkIds,
                                                          kml::TrackIdCollection const & trackIds,
                                                          kml::AreaIdCollection const & areaIds,
                                                          kml::MarkGroupId newGroupId)
{
  // The destination comes from a category list the UI snapshotted, so it can already be deleted; attaching to it
  // would fail a CHECK deeper down.
  if (!m_bmManager.HasBmCategory(newGroupId))
    return;

  for (auto const markId : bookmarkIds)
  {
    auto const * bookmark = m_bmManager.GetBookmark(markId);
    if (bookmark == nullptr)
      continue;
    // The current group is read from the core rather than trusted from the caller: MoveBookmark() detaches from
    // whatever group it is told, and a stale one would corrupt that category. It also skips the no-op move that
    // the chooser hands back when the current list is picked.
    auto const curGroupId = bookmark->GetGroupId();
    if (curGroupId != newGroupId)
      m_bmManager.MoveBookmark(markId, curGroupId, newGroupId);
  }

  for (auto const trackId : trackIds)
  {
    auto const * track = m_bmManager.GetTrack(trackId);
    if (track == nullptr)
      continue;
    auto const curGroupId = track->GetGroupId();
    if (curGroupId != newGroupId)
      m_bmManager.MoveTrack(trackId, curGroupId, newGroupId);
  }

  for (auto const areaId : areaIds)
  {
    auto const curGroupId = m_bmManager.GetAreaGroupId(areaId);
    if (curGroupId != kml::kInvalidMarkGroupId && curGroupId != newGroupId)
      m_bmManager.MoveArea(areaId, newGroupId);
  }
}

void BookmarkManager::EditSession::SetBookmarksAndTracksColor(kml::MarkIdCollection const & bookmarkIds,
                                                              kml::TrackIdCollection const & trackIds,
                                                              kml::AreaIdCollection const & areaIds, dp::Color color)
{
  bool recoloredBookmark = false;
  for (auto const markId : bookmarkIds)
  {
    if (auto * bookmark = m_bmManager.GetBookmarkForEdit(markId))
    {
      bookmark->SetColor(color);
      recoloredBookmark = true;
    }
  }

  for (auto const trackId : trackIds)
    if (auto * track = m_bmManager.GetTrackForEdit(trackId))
      track->SetColor(color);

  for (auto const areaId : areaIds)
    if (auto * area = m_bmManager.GetAreaForEdit(areaId))
      SetAreaColor(area->m_style, color);

  // The last edited bookmark color seeds the next new bookmark, so a batch that recolored tracks only - or whose
  // bookmark ids were all stale - must not move it. Reaching a live bookmark is enough: the user picked this color
  // for bookmarks, whether or not one of them already had it.
  if (recoloredBookmark)
    m_bmManager.SetLastEditedBmColor(kml::MakeCustomBookmarkColorData(color));
}

void BookmarkManager::EditSession::ClearGroup(kml::MarkGroupId groupId)
{
  m_bmManager.ClearGroup(groupId);
}

void BookmarkManager::EditSession::SetIsVisible(kml::MarkGroupId groupId, bool visible)
{
  m_bmManager.SetIsVisible(groupId, visible);
}

void BookmarkManager::EditSession::SetTrackVisibility(kml::TrackId trackId, bool visible)
{
  m_bmManager.SetTrackVisibility(trackId, visible);
}

void BookmarkManager::EditSession::SetAreaVisibility(kml::AreaId areaId, bool visible)
{
  m_bmManager.SetAreaVisibility(areaId, visible);
}

void BookmarkManager::EditSession::MoveBookmark(kml::MarkId bmID, kml::MarkGroupId curGroupID,
                                                kml::MarkGroupId newGroupID)
{
  m_bmManager.MoveBookmark(bmID, curGroupID, newGroupID);
}

void BookmarkManager::EditSession::UpdateBookmark(kml::MarkId bmId, kml::BookmarkData const & bm)
{
  return m_bmManager.UpdateBookmark(bmId, bm);
}

void BookmarkManager::EditSession::ChangeTrackColor(kml::TrackId trackId, dp::Color color)
{
  m_bmManager.ChangeTrackColor(trackId, color);
}

void BookmarkManager::EditSession::AttachBookmark(kml::MarkId bmId, kml::MarkGroupId groupId)
{
  m_bmManager.AttachBookmark(bmId, groupId);
}

void BookmarkManager::EditSession::DetachBookmark(kml::MarkId bmId, kml::MarkGroupId groupId)
{
  m_bmManager.DetachBookmark(bmId, groupId);
}

void BookmarkManager::EditSession::MoveTrack(kml::TrackId trackID, kml::MarkGroupId curGroupID,
                                             kml::MarkGroupId newGroupID)
{
  m_bmManager.MoveTrack(trackID, curGroupID, newGroupID);
}

void BookmarkManager::EditSession::AttachTrack(kml::TrackId trackId, kml::MarkGroupId groupId)
{
  m_bmManager.AttachTrack(trackId, groupId);
}

void BookmarkManager::EditSession::DetachTrack(kml::TrackId trackId, kml::MarkGroupId groupId)
{
  m_bmManager.DetachTrack(trackId, groupId);
}

void BookmarkManager::EditSession::SetCategoryName(kml::MarkGroupId categoryId, std::string const & name)
{
  m_bmManager.SetCategoryName(categoryId, name);
}

void BookmarkManager::EditSession::SetCategoryDescription(kml::MarkGroupId categoryId, std::string const & desc)
{
  m_bmManager.SetCategoryDescription(categoryId, desc);
}

void BookmarkManager::EditSession::SetCategoryTags(kml::MarkGroupId categoryId, std::vector<std::string> const & tags)
{
  m_bmManager.SetCategoryTags(categoryId, tags);
}

void BookmarkManager::EditSession::SetCategoryAccessRules(kml::MarkGroupId categoryId, kml::AccessRules accessRules)
{
  m_bmManager.SetCategoryAccessRules(categoryId, accessRules);
}

void BookmarkManager::EditSession::SetCategoryCustomProperty(kml::MarkGroupId categoryId, std::string const & key,
                                                             std::string const & value)
{
  m_bmManager.SetCategoryCustomProperty(categoryId, key, value);
}

void BookmarkManager::EditSession::SetCategoryBookmarksColor(kml::MarkGroupId groupId, dp::Color color)
{
  auto const & markIds = m_bmManager.GetUserMarkIds(groupId);
  for (auto const markId : markIds)
    if (auto * bm = m_bmManager.GetBookmarkForEdit(markId))
      bm->SetColor(color);
  m_bmManager.SetLastEditedBmColor(kml::MakeCustomBookmarkColorData(color));
}

void BookmarkManager::EditSession::SetCategoryTracksColor(kml::MarkGroupId groupId, dp::Color color)
{
  auto const & trackIds = m_bmManager.GetTrackIds(groupId);
  for (auto const trackId : trackIds)
    EditSession::ChangeTrackColor(trackId, color);
}

bool BookmarkManager::EditSession::DeleteBmCategory(kml::MarkGroupId groupId, bool permanently)
{
  return m_bmManager.DeleteBmCategory(groupId, permanently);
}

void BookmarkManager::EditSession::NotifyChanges()
{
  m_bmManager.NotifyChanges(true /* saveChangesOnDisk */);
}

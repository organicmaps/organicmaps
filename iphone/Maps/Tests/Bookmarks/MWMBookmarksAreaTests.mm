#import <XCTest/XCTest.h>

#import <CoreApi/Framework.h>
#import <CoreApi/MWMArea.h>
#import <CoreApi/MWMBookmark.h>
#import <CoreApi/MWMBookmarkGroup.h>
#import <CoreApi/MWMBookmarksManager.h>
#import <CoreApi/MWMTrack.h>

#include "map/bookmark_helpers.hpp"

#include "platform/settings.hpp"

#include "coding/reader.hpp"
#include "coding/writer.hpp"

@interface MWMBookmarksAreaTests : XCTestCase
{
  MWMMarkGroupID m_sourceId;
  MWMMarkGroupID m_destinationId;
  BOOL m_createdSource;
  BOOL m_createdDestination;
  NSUInteger m_changeCount;
  std::string m_savedMapLanguage;
  BOOL m_hadMapLanguage;
}
@end

@interface MWMBookmarksAreaTests () <MWMBookmarksObserver>
@end

@implementation MWMBookmarksAreaTests

- (void)setUp
{
  [super setUp];
  // Area texts follow the map language, and the fixture translates them into English.
  m_hadMapLanguage = settings::Get(settings::kMapLanguageCode, m_savedMapLanguage);
  settings::Set(settings::kMapLanguageCode, std::string("en"));

  std::string const input = R"(<kml><Document>
    <Placemark><name>Pin</name><Point><coordinates>2,2</coordinates></Point></Placemark>
    <Placemark><name>Walk</name><LineString><coordinates>1,1 2,2</coordinates></LineString></Placemark>
    <Placemark><name>Meadow</name><description>Imported notes</description>
      <Style><LineStyle><color>c0ff0000</color><width>3</width></LineStyle>
      <PolyStyle><color>800000ff</color></PolyStyle></Style>
      <MultiGeometry>
        <Polygon><outerBoundaryIs><LinearRing><coordinates>1,1 5,1 5,5 1,5 1,1</coordinates></LinearRing></outerBoundaryIs></Polygon>
        <Polygon><outerBoundaryIs><LinearRing><coordinates>10,9 13,9 10,13 10,9</coordinates></LinearRing></outerBoundaryIs></Polygon>
      </MultiGeometry>
    </Placemark>
    <Placemark><Style><PolyStyle><fill>0</fill></PolyStyle></Style>
      <Polygon><outerBoundaryIs><LinearRing><coordinates>10,1 12,1 10,3 10,1</coordinates></LinearRing></outerBoundaryIs></Polygon>
    </Placemark>
  </Document></kml>)";
  auto file = LoadKmlData(MemReader(input.data(), input.size()), FileType::Kml);
  XCTAssertTrue(file != nullptr);
  if (!file)
    return;

  auto const name = std::string(NSUUID.UUID.UUIDString.UTF8String);
  kml::SetDefaultStr(file->m_categoryData.m_name, name);
  file->m_categoryData.m_lastModified = kml::TimestampClock::now();
  auto const english = StringUtf8Multilang::GetLangIndex("en");
  file->m_areasData.front().m_name[english] = "Imported English name";
  file->m_areasData.back().m_description[english] = "Translated notes only";
  file->m_areasData.front().m_isMultiPolygon = true;

  auto & bm = GetFramework().GetBookmarkManager();
  BookmarkManager::KMLDataCollection files;
  files.emplace_back(name + ".kml", std::move(file));
  bm.CreateCategories(std::move(files));
  m_sourceId = bm.GetCategoryId(name);
  m_createdSource = YES;
  m_destinationId = bm.CreateBookmarkCategory(name + " destination", false /* autoSave */);
  m_createdDestination = YES;
  m_changeCount = 0;
  [MWMBookmarksManager.sharedManager addObserver:self];
}

- (void)tearDown
{
  [MWMBookmarksManager.sharedManager removeObserver:self];
  auto edit = GetFramework().GetBookmarkManager().GetEditSession();
  if (m_createdSource)
    edit.DeleteBmCategory(m_sourceId, true /* permanently */);
  if (m_createdDestination)
    edit.DeleteBmCategory(m_destinationId, true /* permanently */);
  if (m_hadMapLanguage)
    settings::Set(settings::kMapLanguageCode, m_savedMapLanguage);
  else
    settings::Delete(settings::kMapLanguageCode);

  [super tearDown];
}

- (void)onBookmarksChanged
{
  ++m_changeCount;
}

- (void)testAreaEditsAreAtomicAndPreserveUnchangedStyles
{
  auto * manager = MWMBookmarksManager.sharedManager;
  auto * original = [manager categoryWithId:m_sourceId].areas.firstObject;
  XCTAssertNotNil(original);
  auto const areaId = original.areaId;
  auto & bm = GetFramework().GetBookmarkManager();
  auto const * area = bm.GetArea(areaId);
  XCTAssertTrue(area != nullptr);
  if (!area)
    return;
  auto const polygons = area->m_polygons;
  auto const style = area->m_style;
  XCTAssertEqual(polygons.size(), 2);
  XCTAssertNotEqual(style.m_fillColor, style.m_outlineColor);
  XCTAssertEqualObjects(original.name, @"Imported English name");

  XCTAssertTrue([manager updateArea:original.areaId
                            groupId:m_destinationId
                               name:@""
                              notes:@"Updated notes"
                              color:original.color
                            visible:NO]);
  XCTAssertEqual(m_changeCount, 1);
  auto * updated = [manager areaWithId:areaId];
  XCTAssertEqual(updated.groupId, m_destinationId);
  XCTAssertEqualObjects(updated.name, @"");
  XCTAssertEqualObjects(updated.notes, @"Updated notes");
  XCTAssertFalse(updated.isVisible);
  XCTAssertTrue(bm.GetArea(areaId)->m_style == style);
  XCTAssertTrue(bm.GetArea(areaId)->m_polygons == polygons);
  XCTAssertEqual([manager categoryWithId:m_sourceId].areaCount, 1);
  XCTAssertEqual([manager categoryWithId:m_destinationId].areaCount, 1);

  XCTAssertFalse([manager updateArea:updated.areaId
                             groupId:m_destinationId
                                name:updated.name
                               notes:updated.notes
                               color:updated.color
                             visible:NO]);
  XCTAssertEqual(m_changeCount, 1);

  {
    auto edit = bm.GetEditSession();
    edit.DeleteBmCategory(m_sourceId, true /* permanently */);
  }
  m_createdSource = NO;
  XCTAssertFalse([manager updateArea:updated.areaId
                             groupId:m_sourceId
                                name:@"Should not be saved"
                               notes:@""
                               color:UIColor.greenColor
                             visible:YES]);
  XCTAssertEqualObjects([manager areaWithId:areaId].name, updated.name);
  XCTAssertFalse([manager areaWithId:areaId].isVisible);

  [manager deleteBookmarks:@[] tracks:@[] areas:@[@(areaId)]];
  XCTAssertFalse([manager updateArea:updated.areaId
                             groupId:m_destinationId
                                name:@"Deleted area"
                               notes:@""
                               color:UIColor.greenColor
                             visible:YES]);
  XCTAssertNil([manager areaWithId:areaId]);
}

- (void)testClearingNotesAndPreservingTranslationsOfOtherAreas
{
  auto * manager = MWMBookmarksManager.sharedManager;
  auto * group = [manager categoryWithId:m_sourceId];
  auto * areas = group.areas;
  XCTAssertEqual(areas.count, 2);
  if (areas.count != 2)
    return;

  XCTAssertEqualObjects(areas.firstObject.notes, @"Imported notes");
  XCTAssertEqualObjects(areas.lastObject.notes, @"Translated notes only");

  auto * area = areas.lastObject;
  XCTAssertTrue([manager updateArea:area.areaId
                            groupId:m_sourceId
                               name:@"Renamed area"
                              notes:area.notes
                              color:area.color
                            visible:area.isVisible]);
  XCTAssertEqualObjects([manager areaWithId:area.areaId].notes, @"Translated notes only");

  auto * original = areas.firstObject;
  XCTAssertTrue([manager updateArea:original.areaId
                            groupId:m_sourceId
                               name:original.name
                              notes:@""
                              color:original.color
                            visible:original.isVisible]);
  XCTAssertEqualObjects([manager areaWithId:original.areaId].notes, @"");

  std::string contents;
  MemWriter writer(contents);
  auto & bm = GetFramework().GetBookmarkManager();
  XCTAssertTrue(bm.SaveBookmarkCategory(m_sourceId, writer, FileType::Kml));
  auto const reimported = LoadKmlData(MemReader(contents.data(), contents.size()), FileType::Kml);
  XCTAssertTrue(reimported != nullptr);
  if (reimported)
  {
    XCTAssertEqual(reimported->m_areasData.size(), 2);
    if (reimported->m_areasData.size() == 2)
    {
      XCTAssertTrue(reimported->m_areasData.front().m_description.empty());
      XCTAssertTrue(kml::GetStringForExport(reimported->m_areasData.back().m_description) == "Translated notes only");
    }
  }

  // The editor shows the English notes, so clearing them must remove them.
  XCTAssertTrue([manager updateArea:area.areaId
                            groupId:m_sourceId
                               name:@"Renamed area"
                              notes:@""
                              color:area.color
                            visible:area.isVisible]);
  XCTAssertTrue(bm.GetArea(area.areaId)->m_description.empty());
}

- (void)testAbandonedTrackShareRemovesOnlyItsOwnFile
{
  auto * manager = MWMBookmarksManager.sharedManager;
  auto const trackId = [manager categoryWithId:m_sourceId].tracks.firstObject.trackId;
  XCTestExpectation * shared = [self expectationWithDescription:@"Exported the same track twice"];
  shared.expectedFulfillmentCount = 2;
  __block MWMBookmarkExport * active;
  __block NSString * abandonedPath;
  [manager shareTrack:trackId
             fileType:MWMFileTypeGpx
           completion:^(MWMBookmarksShareStatus status, MWMBookmarkExport * file) {
             XCTAssertEqual(status, MWMBookmarksShareStatusSuccess);
             active = file;
             [shared fulfill];
           }];
  [manager shareTrack:trackId
             fileType:MWMFileTypeGpx
           completion:^(MWMBookmarksShareStatus status, MWMBookmarkExport * file) {
             XCTAssertEqual(status, MWMBookmarksShareStatusSuccess);
             abandonedPath = file.fileURL.path;
             XCTAssertTrue([NSFileManager.defaultManager fileExistsAtPath:abandonedPath]);
             [shared fulfill];
           }];
  [self waitForExpectations:@[shared] timeout:5];
  NSString * path = active.fileURL.path;
  XCTAssertEqualObjects(path.lastPathComponent, abandonedPath.lastPathComponent);
  XCTAssertFalse([NSFileManager.defaultManager fileExistsAtPath:abandonedPath.stringByDeletingLastPathComponent]);
  XCTAssertTrue([NSFileManager.defaultManager fileExistsAtPath:path]);
  active = nil;
  XCTAssertFalse([NSFileManager.defaultManager fileExistsAtPath:path.stringByDeletingLastPathComponent]);
}

- (void)testBatchRecolorMoveAndDeleteUsesSeparateItemTypes
{
  auto * manager = MWMBookmarksManager.sharedManager;
  auto * group = [manager categoryWithId:m_sourceId];
  auto const markId = group.bookmarks.firstObject.bookmarkId;
  auto const trackId = group.tracks.firstObject.trackId;
  auto const areaId = group.areas.firstObject.areaId;
  auto const siblingId = group.areas.lastObject.areaId;
  // Zero is a valid-shaped ID that the allocators never assign.
  auto * markIds = @[@(markId), @0];
  auto * trackIds = @[@(trackId), @0];
  auto * areaIds = @[@(areaId), @0];
  auto & bm = GetFramework().GetBookmarkManager();
  auto const * sibling = bm.GetArea(siblingId);
  XCTAssertTrue(sibling != nullptr);
  if (!sibling)
    return;
  auto const siblingStyle = sibling->m_style;

  [manager setColor:UIColor.greenColor forBookmarks:markIds tracks:trackIds areas:areaIds];
  XCTAssertEqual(bm.GetBookmark(markId)->GetColorForRendering().GetRGBA(), 0x00FF00FF);
  XCTAssertEqual(bm.GetTrack(trackId)->GetColor(0).GetRGBA(), 0x00FF00FF);
  XCTAssertEqual(bm.GetArea(areaId)->m_style.m_fillColor, 0x00FF0080);
  XCTAssertEqual(bm.GetArea(areaId)->m_style.m_outlineColor, 0x00FF00C0);
  XCTAssertTrue(bm.GetArea(siblingId)->m_style == siblingStyle);

  [manager moveBookmarks:markIds tracks:trackIds areas:areaIds toGroupId:m_destinationId];
  XCTAssertEqual(bm.GetBookmark(markId)->GetGroupId(), m_destinationId);
  XCTAssertEqual(bm.GetTrack(trackId)->GetGroupId(), m_destinationId);
  XCTAssertEqual([manager areaWithId:areaId].groupId, m_destinationId);
  XCTAssertEqual([manager areaWithId:siblingId].groupId, m_sourceId);

  XCTestExpectation * shared = [self expectationWithDescription:@"Exported the mixed list as GeoJSON"];
  __block MWMBookmarkExport * exportFile;
  [manager shareCategory:m_destinationId
                fileType:MWMFileTypeGeoJson
              completion:^(MWMBookmarksShareStatus status, MWMBookmarkExport * file) {
                XCTAssertEqual(status, MWMBookmarksShareStatusSuccess);
                exportFile = file;
                [shared fulfill];
              }];
  [self waitForExpectations:@[shared] timeout:5];
  XCTAssertNotNil(exportFile);
  if (exportFile)
  {
    NSString * path = exportFile.fileURL.path;
    auto reimported = LoadKmlFile(path.UTF8String, FileType::GeoJson);
    XCTAssertTrue(reimported != nullptr && reimported->m_areasData.size() == 1);
    if (reimported && reimported->m_areasData.size() == 1)
    {
      auto const & exportedArea = reimported->m_areasData.front();
      auto const & savedArea = *bm.GetArea(areaId);
      XCTAssertTrue(exportedArea.m_polygons == savedArea.m_polygons);
      XCTAssertTrue(exportedArea.m_style == savedArea.m_style);
      XCTAssertTrue(kml::GetDefaultStr(exportedArea.m_name) == kml::GetStringForExport(savedArea.m_name));
      XCTAssertTrue(kml::GetDefaultStr(exportedArea.m_description) == kml::GetStringForExport(savedArea.m_description));
    }
    exportFile = nil;
    XCTAssertFalse([NSFileManager.defaultManager fileExistsAtPath:path]);
  }

  [manager deleteBookmarks:markIds tracks:trackIds areas:areaIds];
  XCTAssertFalse([manager hasBookmark:markId]);
  XCTAssertFalse([manager hasTrack:trackId]);
  XCTAssertNil([manager areaWithId:areaId]);
  XCTAssertNotNil([manager areaWithId:siblingId]);
}

@end

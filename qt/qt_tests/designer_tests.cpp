#include "testing/testing.hpp"

#include "qt/build_style/build_common.h"
#include "qt/build_style/build_style.h"

#include "tools/skin_generator/generator.hpp"

#include "map/framework.hpp"
#include "search/search_params.hpp"
#include "storage/storage.hpp"

#include "indexer/drules_format.hpp"

#include "platform/local_country_file_utils.hpp"
#include "platform/mwm_version.hpp"
#include "platform/platform.hpp"

#include "coding/files_container.hpp"

#include "base/scope_guard.hpp"

#include "defines.hpp"

#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtWidgets/QApplication>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <latch>
#include <stdexcept>

namespace designer_tests
{
namespace
{
void EnsureApp()
{
  static int argc = 0;
  static QApplication app(argc, nullptr);
}

void Write(QString const & path, QByteArray const & data)
{
  TEST(QDir().mkpath(QFileInfo(path).absolutePath()), (path.toStdString()));
  QFile file(path);
  TEST(file.open(QIODevice::WriteOnly), (path.toStdString()));
  TEST_EQUAL(file.write(data), data.size(), (path.toStdString()));
}

QByteArray Read(QString const & path)
{
  QFile file(path);
  TEST(file.open(QIODevice::ReadOnly), (path.toStdString()));
  return file.readAll();
}

struct Project
{
  QTemporaryDir m_dir;
  QString const m_data = m_dir.filePath(QStringLiteral("data \u6837\u5f0f"));
  QString const m_styles = m_data + "/styles";
  QString const m_resources = QString::fromStdString(GetPlatform().ResourcesDir());
  std::string const m_writable = GetPlatform().WritableDir();

  Project()
  {
    EnsureApp();
    TEST(m_dir.isValid(), ());
    QDir const root(m_resources + "styles");
    QDirIterator it(root.path(), {"*.mapcss", "*.prio.txt", "*.svg"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
    {
      auto const source = it.next();
      Write(m_styles + "/" + root.relativeFilePath(source), Read(source));
    }
    GetPlatform().SetWritableDirForTests(m_data.toStdString());
  }

  ~Project() { GetPlatform().SetWritableDirForTests(m_writable); }
};
}  // namespace

UNIT_TEST(Designer_CompilesRealStylesWithoutModifyingSources)
{
  Project project;
  auto const source = project.m_styles + "/default/light/style.mapcss";
  auto const priority = project.m_styles + "/default/include/priorities_4_overlays.prio.txt";
  Write(priority, Read(priority) + "\n# Keep this note in the source file.\n");
  auto const before = Read(priority);
  auto const oldEncoding = qgetenv("PYTHONIOENCODING");
  SCOPE_GUARD(restore, [&]
  {
    if (oldEncoding.isNull())
      qunsetenv("PYTHONIOENCODING");
    else
      qputenv("PYTHONIOENCODING", oldEncoding);
  });
  qputenv("PYTHONIOENCODING", "cp1252");
  TEST(build_style::RunPython({"-c", "print('\\u6837\\u5f0f')"}).trimmed() == QStringLiteral("\u6837\u5f0f"), ());

  auto const other = project.m_dir.filePath("other");
  Write(other + "/keep", "important");
#ifndef OMIM_OS_WINDOWS
  TEST(QFile::link(other, QFileInfo(source).absolutePath() + "/out"), ());
#endif
  bool eventDispatched = false;
  QTimer::singleShot(0, [&] { eventDispatched = true; });
  build_style::Session session(source);
  session.Build(nullptr, "Build");
  TEST(eventDispatched, ());
  TEST(Read(other + "/keep") == "important", ());
  TEST(Read(priority) == before, ());
  for (QString const name : {"drules_default.bin", "patterns.txt", "colors.txt"})
  {
    auto const generated = Read(project.m_data + "/" + name);
    auto const bundled = Read(project.m_resources + name);
    if (name.endsWith(".bin"))
      TEST(generated == bundled, (name.toStdString()));
    else
      TEST(QByteArray(generated).replace("\r\n", "\n") == QByteArray(bundled).replace("\r\n", "\n"),
           (name.toStdString()));
  }
  for (QString const name : {"classificator.txt", "types.txt"})
    TEST(!QFileInfo::exists(project.m_data + "/" + name), (name.toStdString()));

  // A stale device override in the writable directory must not shadow the build under test.
  Write(project.m_styles + "/symbols/mdpi/light/symbols.xml", "<root/>");
  TEST(session.RunTests().contains("All tests passed"), ());
}

UNIT_TEST(Designer_ExportsLastGoodFamilyAndBothSharedAtlases)
{
  Project project;
  auto const source = project.m_styles + "/vehicle/light/style.mapcss";
  auto const icons = project.m_styles + "/vehicle/include/Icons.mapcss";
  for (QString const theme : {"light", "dark"})
  {
    auto const dir = project.m_styles + "/default/" + theme + "/symbols/";
    Write(dir + "new-signal-m.svg", Read(dir + "traffic_signals-m.svg"));
  }
  Write(icons, Read(icons).replace("traffic_signals-m.svg", "new-signal-m.svg"));
  for (QString const name : {"types.txt", "classificator.txt"})
    Write(project.m_data + "/" + name, Read(project.m_resources + name));

  build_style::Session session(source);
  session.Build(nullptr, "Build");
  auto const rules = Read(project.m_data + "/drules_vehicle.bin");
  TEST(!rules.isEmpty(), ());
  for (QString const name : {"types.txt", "classificator.txt"})
    TEST(Read(project.m_data + "/" + name) == Read(project.m_resources + name), ());

  // A light-only geometry rule makes the family impossible to pack.
  Write(source, Read(source) + "\nnode|z12-[highway=traffic_signals] {icon-image: new-signal-m.svg;}\n");
  TEST_THROW(session.Build(nullptr, "Build"), std::runtime_error, ());
  TEST(Read(project.m_data + "/drules_vehicle.bin") == rules, ());

  auto const target = project.m_dir.filePath("export");
  auto const old = target + "/styles/drules_default.bin";
  Write(old, "previous");
  TEST(session.ExportPhonePackage(target, [] { return false; }).isEmpty(), ());
  TEST(Read(old) == "previous", ());
  auto const package = session.ExportPhonePackage(target, [] { return true; });
  TEST(!QFileInfo::exists(old), ());
  TEST(Read(package + "/drules_vehicle.bin") == rules, ());
  for (auto const & dpi : tools::kSkinDpis)
    for (QString const theme : {"light", "dark"})
    {
      auto const base = package + "/symbols/" + dpi.m_name + "/" + theme + "/symbols";
      TEST(Read(base + ".xml").contains("new-signal-m"), ());
      TEST(QFileInfo(base + ".png").size() > 0, ());
    }

  auto const other = project.m_dir.filePath("other");
  Write(other + "/styles/default/light/style.mapcss", "another project");
  auto const neverConfirm = []
  {
    TEST(false, ("Unexpected overwrite prompt"));
    return true;
  };
  TEST_THROW(session.ExportPhonePackage(project.m_data, neverConfirm), std::runtime_error, ());
  TEST_THROW(session.ExportPhonePackage(other, neverConfirm), std::runtime_error, ());
#ifndef OMIM_OS_WINDOWS
  TEST(QFile::link(package, project.m_dir.filePath("styles")), ());
  TEST_THROW(session.ExportPhonePackage(project.m_dir.path(), neverConfirm), std::runtime_error, ());
#endif
  TEST(Read(package + "/drules_vehicle.bin") == rules, ());
}

#ifdef TEST_DESIGNER_RECALCULATION
UNIT_TEST(Designer_ReindexesWithSavedEditsAndRegistersWorld)
{
  Project project;
  auto const source = project.m_styles + "/vehicle/light/style.mapcss";
  build_style::Session session(source);
  session.Build(nullptr, "Build");
  auto const icons = project.m_styles + "/vehicle/include/Icons.mapcss";
  Write(icons, Read(icons).replace("z15-[highway=traffic_signals]", "z12-[highway=traffic_signals]"));

  storage::Storage storage;
  auto const latest = storage.GetCurrentDataVersion();
  session.Build(nullptr, "Recalculate", latest);
  drule::DrulesFormat merged;
  TEST(drule::DecodeDrules(Read(project.m_data + "/drules_merged.bin").toStdString(), merged), ());
  auto const signalType = std::ranges::find(merged.types, "highway-traffic_signals", &drule::TypeEntry::name);
  TEST(signalType != merged.types.end(), ());
  TEST(std::ranges::any_of(signalType->elements, [](auto const & e) { return e.scale == 12; }), ());

  auto const world = project.m_data + "/" + QString::number(latest) + "/World.mwm";
  auto const bundled = project.m_resources + "World.mwm";
  TEST_EQUAL(QFileInfo(world).size(), QFileInfo(bundled).size(), ());
  auto const originalSize = QFileInfo(bundled).size();
  // Run the actual helper without a relaunch command so the test process can register the result.
  build_style::RunPython({build_style::GetScriptPath("recalculate_geom_index.py", "../tools/python"),
                          project.m_resources, project.m_data, build_style::GetHelperPath("generator_tool"),
                          QString::number(latest)});
  TEST_EQUAL(QFileInfo(bundled).size(), originalSize, ());
  storage.RegisterAllLocalMaps();
  std::vector<storage::LocalFilePtr> maps;
  storage.GetLocalMaps(maps);
  auto const it = std::ranges::find_if(maps, [](auto const & map) { return map->GetCountryName() == "World"; });
  TEST(it != maps.end(), ());
  TEST(!(*it)->IsInBundle(), ());
  TEST(FilesContainerR(world.toStdString()).IsExist(INDEX_FILE_TAG), ());
}
#endif

UNIT_TEST(Designer_EditableWorldFollowsBundledVersion)
{
  QTemporaryDir dir;
  TEST(dir.isValid(), ());
  auto const resources = dir.path() + "/bundle";
  auto const writable = dir.path() + "/data";
  TEST(QDir().mkpath(resources), ());
  TEST(QDir().mkpath(writable), ());
  auto & platform = GetPlatform();
  auto const oldResources = platform.ResourcesDir();
  auto const oldWritable = platform.WritableDir();
  SCOPE_GUARD(restore, [&]
  {
    platform.SetResourceDir(oldResources);
    platform.SetWritableDirForTests(oldWritable);
  });
  platform.SetResourceDir(resources.toStdString());
  platform.SetWritableDirForTests(writable.toStdString());

  auto const writeWorld = [](QString const & path, uint64_t timestamp)
  {
    FilesContainerW container(path.toStdString());
    auto writer = container.GetWriter(VERSION_FILE_TAG);
    version::WriteVersion(*writer, timestamp);
  };
  uint64_t constexpr kOldTimestamp = 1609459200;  // 2021-01-01 UTC.
  uint64_t constexpr kNewTimestamp = 1640995200;  // 2022-01-01 UTC.
  writeWorld(resources + "/World.mwm", kOldTimestamp);
  writeWorld(resources + "/WorldCoasts.mwm", kOldTimestamp);
  writeWorld(writable + "/World.mwm", kOldTimestamp);  // A legacy root copy must not shadow newer resources.

  build_style::PrepareEditableWorld();
  auto const editable = writable + "/210101/World.mwm";
  TEST(QFileInfo::exists(editable), ());
  TEST(!QFileInfo::exists(writable + "/WorldCoasts.mwm"), ());
  {
    FilesContainerW container(editable.toStdString(), FileWriter::OP_WRITE_EXISTING);
    auto writer = container.GetWriter("edited");
    writer->Write("index", 5);
  }
  build_style::PrepareEditableWorld();
  TEST(FilesContainerR(editable.toStdString()).IsExist("edited"), ());

  auto const findWorld = [](int64_t latestVersion)
  {
    std::vector<platform::LocalCountryFile> maps;
    platform::FindAllLocalMapsAndCleanup(latestVersion, maps);
    std::sort(maps.begin(), maps.end(), [](auto const & a, auto const & b) { return a.GetVersion() > b.GetVersion(); });
    for (auto const & map : maps)
      if (map.GetCountryName() == "World")
        return map;
    TEST(false, ("World not registered"));
    return platform::LocalCountryFile();
  };
  auto world = findWorld(210101);
  TEST(!world.IsInBundle(), ());
  TEST(FilesContainerR(platform::GetCountryReader(world, MapFileType::Map)).IsExist("edited"), ());

  writeWorld(resources + "/World.mwm", kNewTimestamp);
  world = findWorld(220101);
  TEST(world.IsInBundle(), ());
  TEST_EQUAL(world.GetVersion(), 220101, ());
  TEST_EQUAL(version::ReadVersionDate(ModelReaderPtr(platform::GetCountryReader(world, MapFileType::Map))), 220101, ());
  build_style::PrepareEditableWorld();
  TEST(QFileInfo::exists(writable + "/220101/World.mwm"), ());
  world = findWorld(220101);
  TEST(!world.IsInBundle(), ());
  TEST_EQUAL(world.GetVersion(), 220101, ());
}

#ifndef OMIM_OS_WINDOWS
UNIT_TEST(Designer_ResolvesScriptsThroughDataSymlinks)
{
  QTemporaryDir dir;
  auto const data = dir.path() + "/repository/data";
  auto const alias = dir.path() + "/build/data";
  TEST(QDir().mkpath(data), ());
  TEST(QDir().mkpath(QFileInfo(alias).absolutePath()), ());
  TEST(QFile::link(data, alias), ());
  auto const script = dir.path() + "/repository/tools/python/script with spaces.py";
  Write(script, "script");
  auto & platform = GetPlatform();
  auto const resources = platform.ResourcesDir();
  auto const writable = platform.WritableDir();
  SCOPE_GUARD(restore, [&]
  {
    platform.SetResourceDir(resources);
    platform.SetWritableDirForTests(writable);
  });
  platform.SetResourceDir(alias.toStdString());
  platform.SetWritableDirForTests(alias.toStdString());
  TEST_EQUAL(build_style::GetScriptPath("script with spaces.py", "../tools/python").toStdString(),
             QFileInfo(script).canonicalFilePath().toStdString(), ());
}
#endif

UNIT_TEST(Designer_SkinRejectsMalformedSvgAndOversizedInitialPage)
{
  EnsureApp();
  QTemporaryDir dir;
  auto const sources = dir.path() + "/symbols";
  auto const output = dir.path() + "/out";
  TEST(QDir().mkpath(output), ());
  Write(sources + "/good.svg",
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"18\" height=\"18\">"
        "<rect width=\"18\" height=\"18\" fill=\"red\"/></svg>");
  Write(sources + "/bad.svg", "<svg malformed");
  TEST_THROW(tools::BuildSkin(sources, 18, 4096, output), std::runtime_error, ());
  TEST(QFile::remove(sources + "/bad.svg"), ());
  TEST_THROW(tools::BuildSkin(sources, 18, 16, output), std::runtime_error, ());
  tools::BuildSkin(sources, 18, 4096, output);
  TEST(QFileInfo::exists(output + "/symbols.xml"), ());
}

UNIT_TEST(Designer_DrainsQueuedSearches)
{
  std::latch started(2);
  std::promise<void> releaseWorkers;
  auto const canFinish = releaseWorkers.get_future().share();
  std::atomic<int> finished = 0;

  FrameworkParams params;
  params.m_numSearchAPIThreads = 2;
  Framework framework(params, false);
  auto & engine = framework.GetSearchAPI().GetEngine();

  search::SearchParams query;
  query.m_query = "51.5, 0.1";
  query.m_inputLocale = "en";
  query.m_viewport = m2::RectD(-1, -1, 1, 1);
  query.m_onStarted = [&]
  {
    started.count_down();
    canFinish.wait();
  };
  query.m_onResults = [&](search::Results const & results)
  {
    if (results.IsEndMarker())
      ++finished;
  };
  engine.Search(query);
  engine.Search(query);
  started.wait();

  query.m_onStarted = {};
  engine.Search(std::move(query));
  auto drain = std::async(std::launch::async, [&] { engine.WaitForPendingTasks(); });
  auto const stayedBlocked = drain.wait_for(std::chrono::milliseconds(100)) == std::future_status::timeout;
  releaseWorkers.set_value();
  drain.get();

  TEST(stayedBlocked, ());
  TEST_EQUAL(finished.load(), 3, ());
}

UNIT_TEST(Designer_FixedStyleSurvivesDebugSearchCommands)
{
  FrameworkParams params;
  params.m_fixedMapStyle = MapStyleOutdoorsDark;
  Framework framework(params, false);
  TEST_EQUAL(framework.GetMapStyle(), MapStyleOutdoorsDark, ());
  search::SearchParams query;
  query.m_query = "?light";
  TEST(framework.ParseSearchQueryCommand(query), ());
  TEST_EQUAL(framework.GetMapStyle(), MapStyleOutdoorsDark, ());
  framework.MarkMapStyle(MapStyleVehicleLight);
  TEST_EQUAL(framework.GetMapStyle(), MapStyleOutdoorsDark, ());
}
}  // namespace designer_tests

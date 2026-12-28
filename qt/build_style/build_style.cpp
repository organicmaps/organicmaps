#include "qt/build_style/build_style.h"
#include "qt/build_style/build_common.h"
#include "qt/build_style/build_drules.h"

#include "tools/skin_generator/generator.hpp"

#include "indexer/drules_format.hpp"

#include "platform/mwm_version.hpp"
#include "platform/platform.hpp"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>

#include <future>
#include <stdexcept>
#include <vector>

namespace build_style
{
namespace
{
QStringList PhoneFiles(QString const & rules)
{
  QStringList files{rules};
  for (auto const & dpi : tools::kSkinDpis)
    for (QString const theme : {"light", "dark"})
      for (auto const * leaf : {"symbols.png", "symbols.xml"})
        files << QString("symbols/") + dpi.m_name + "/" + theme + "/" + leaf;
  return files;
}

QByteArray ReadFile(QString const & path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    throw std::runtime_error("Cannot open " + path.toStdString());
  auto bytes = file.readAll();
  if (bytes.isEmpty() || file.error() != QFileDevice::NoError)
    throw std::runtime_error("Empty or unreadable file " + path.toStdString());
  return bytes;
}

void ValidateSymbols(QString const & rules, QString const & defaultDir)
{
  drule::DrulesFormat format;
  if (!drule::DecodeDrules(ReadFile(rules).toStdString(), format) || format.VariantCount() != 2)
    throw std::runtime_error("Invalid drawing rules in " + rules.toStdString());

  // A family has one set of symbol references but separate light and dark atlases.
  for (QString const theme : {"light", "dark"})
  {
    QDir const dir(defaultDir + "/" + theme + "/symbols");
    QSet<QString> symbols;
    for (auto const & name : dir.entryList({"*.svg"}, QDir::Files))
      symbols.insert(name.chopped(4).toLower());

    auto const requireSymbol = [&](std::string const & name)
    {
      if (!symbols.contains(QString::fromStdString(name)))
        throw std::runtime_error("Missing symbol " + name + " in " + dir.path().toStdString());
    };
    for (auto const & type : format.types)
      for (auto const & element : type.elements)
      {
        if (element.symbol)
          requireSymbol(element.symbol->name);
        for (auto const & line : element.lines)
          if (line.pathsym)
            requireSymbol(line.pathsym->name);
      }
  }
}

void Publish(QTemporaryDir const & build, QStringList const & files)
{
  QDir const data(QString::fromStdString(GetPlatform().WritableDir()));
  // Finish all reads and writes before replacing any live files, including PNG/XML pairs.
  std::vector<std::unique_ptr<QSaveFile>> pending;
  for (auto const & name : files)
  {
    auto const bytes = ReadFile(build.filePath(name));
    QFileInfo const dest(data.filePath(name));
    auto & file = pending.emplace_back(std::make_unique<QSaveFile>(dest.filePath()));
    if (dest.isSymLink() || !data.mkpath(dest.absolutePath()) || !file->open(QIODevice::WriteOnly) ||
        file->write(bytes) != bytes.size() || !file->flush())
      throw std::runtime_error("Cannot write " + dest.filePath().toStdString());
  }
  for (auto & file : pending)
    if (!file->commit())
      throw std::runtime_error("Cannot replace " + file->fileName().toStdString());
}
}  // namespace

Session::Session(QString const & mapcssFile)
{
  QFileInfo const file(mapcssFile);
  auto dir = file.absoluteDir();
  auto const theme = dir.dirName();
  if (file.fileName() != "style.mapcss" || !file.isFile() || !dir.cdUp())
    throw std::runtime_error("Expected a style.mapcss file: " + mapcssFile.toStdString());
  m_source = file.absoluteFilePath();
  m_family = dir.dirName();
  if (!dir.cdUp() || (theme != "light" && theme != "dark"))
    throw std::runtime_error("Expected a light or dark style: " + m_source.toStdString());
  m_stylesRoot = dir.absolutePath();

  if (m_family == "default")
    m_style = MapStyleDefaultLight;
  else if (m_family == "outdoors")
    m_style = MapStyleOutdoorsLight;
  else if (m_family == "vehicle")
    m_style = MapStyleVehicleLight;
  else
    throw std::runtime_error("Unknown style family: " + m_family.toStdString());
  if (theme == "dark")
    m_style = GetDarkMapStyleVariant(m_style);
}

void Session::Build(QWidget * parent, QString const & title, int64_t indexVersion)
{
  auto build = std::make_unique<QTemporaryDir>();
  if (!build->isValid())
    throw std::runtime_error(build->errorString().toStdString());

  QStringList args;
  auto files = PhoneFiles(RulesFile());
  files << "patterns.txt" << "colors.txt";
  if (indexVersion)
  {
    auto const & platform = GetPlatform();
    auto const resources = QString::fromStdString(platform.ResourcesDir());
    auto const writable = QString::fromStdString(platform.WritableDir());
    args = {GetScriptPath("recalculate_geom_index.py", "../tools/python"),
            resources,
            writable,
            GetHelperPath("generator_tool"),
            QString::number(indexVersion),
            QCoreApplication::applicationFilePath(),
            "--designer=" + m_source,
            "--resources_path=" + resources,
            "--data_path=" + writable};
    files << "drules_merged.bin";
  }

  RunWithProgress(parent, title, [&]
  {
    auto const defaultDir = m_stylesRoot + "/default";
    auto const symbols = build->filePath("symbols");
    auto light = std::async(std::launch::async, tools::BuildSkins, defaultDir, symbols, "light");
    auto dark = std::async(std::launch::async, tools::BuildSkins, defaultDir, symbols, "dark");
    BuildDrawingRules(m_stylesRoot, m_family, build->path(), indexVersion != 0);
    light.get();
    dark.get();
    ValidateSymbols(build->filePath(RulesFile()), defaultDir);
    if (indexVersion)
      PrepareEditableWorld();
  });

  Publish(*build, files);
  m_build = std::move(build);
  m_reindexArgs = std::move(args);
}

void Session::RunPendingReindex() const
{
  if (!m_reindexArgs.isEmpty())
    RunPython(m_reindexArgs);
}

void PrepareEditableWorld()
{
  auto const & platform = GetPlatform();
  auto const source = platform.ReadPathForFile("World.mwm", "r");
  auto const versionDate = version::ReadVersionDate(ModelReaderPtr(platform.GetReader(source, "f")));
  auto const directory = QDir(QString::fromStdString(platform.WritableDir())).filePath(QString::number(versionDate));
  auto const destination = directory + "/World.mwm";
  if (QFileInfo::exists(destination))
    return;
  if (!QDir().mkpath(directory) || !QFile::copy(QString::fromStdString(source), destination))
    throw std::runtime_error("Cannot prepare editable World map: " + destination.toStdString());
}

QString Session::Statistics() const
{
  auto const mapping = GetPlatform().ReadPathForFile("mapcss-mapping.csv", "wr");
  return RunPython({GetScriptPath("drules_info.py", "../tools/python/stylesheet"), QString::fromStdString(mapping),
                    m_build->filePath(RulesFile())});
}

QString Session::RunTests() const
{
  // Use the successful build directly. A user's styles/ overrides must not shadow the preview.
  return RunHelper("style_tests", {"--user_resource_path=" + QString::fromStdString(GetPlatform().ResourcesDir()),
                                   "--data_path=" + m_build->path()});
}

QString Session::ExportPhonePackage(QString const & targetDir, std::function<bool()> const & confirmOverwrite) const
{
  auto const parent = QDir(targetDir).canonicalPath();
  auto const sources = QDir(m_stylesRoot).canonicalPath();
  if (parent.isEmpty() || sources.isEmpty())
    throw std::runtime_error("The output directory or style sources do not exist");

  auto const destination = parent + "/styles";
  QDir const dir(destination);
  auto const relative = QDir(sources).relativeFilePath(destination);
  if ((!QDir::isAbsolutePath(relative) && relative != ".." && !relative.startsWith("../")) ||
      QFileInfo(destination).isSymLink() || QFileInfo(destination).isJunction())
    throw std::runtime_error("Choose a separate output directory outside the style sources");

  bool const replace = dir.exists();
  if (replace)
  {
    // Never delete a style project or another unrelated directory selected as an export target.
    auto const entries = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    for (auto const & entry : entries)
    {
      auto const name = entry.fileName();
      if (entry.isDir() && name == "symbols" && !entry.isSymLink() && !entry.isJunction())
        continue;
      if (entry.isFile() && ((name.startsWith("drules_") && name.endsWith(".bin")) || name == ".DS_Store"))
        continue;
      throw std::runtime_error("Not a phone package: " + destination.toStdString());
    }
  }

  QTemporaryDir stage(parent + "/.designer-XXXXXX");
  if (!stage.isValid())
    throw std::runtime_error(stage.errorString().toStdString());
  auto const package = stage.filePath("styles");
  for (auto const & name : PhoneFiles(RulesFile()))
  {
    auto const source = m_build->filePath(name);
    auto const dest = package + "/" + name;
    if (QFileInfo(source).size() <= 0 || !QDir().mkpath(QFileInfo(dest).absolutePath()) || !QFile::copy(source, dest))
      throw std::runtime_error("Cannot export " + name.toStdString());
  }

  auto const backup = stage.filePath("previous");
  if (replace)
  {
    if (!confirmOverwrite())
      return {};
    if (!QDir().rename(destination, backup))
      throw std::runtime_error("Cannot move " + destination.toStdString());
  }
  if (!QDir().rename(package, destination))
  {
    if (replace && !QDir().rename(backup, destination))
    {
      stage.setAutoRemove(false);
      throw std::runtime_error("Cannot restore previous package. It is saved in " + backup.toStdString());
    }
    throw std::runtime_error("Cannot export " + destination.toStdString());
  }
  return destination;
}
}  // namespace build_style

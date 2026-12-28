#include "qt/build_style/build_drules.h"
#include "qt/build_style/build_common.h"

#include "base/logging.hpp"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include <stdexcept>

namespace build_style
{
namespace
{
void BuildVariant(QString const & root, QString const & family, QString const & theme, QString const & work)
{
  auto const dir = root + "/" + family;
  QDir const include(dir + "/include");
  // Kothic rewrites the priority files. Each invocation gets its own writable copies.
  QTemporaryDir priorities;
  if (!priorities.isValid())
    throw std::runtime_error(priorities.errorString().toStdString());
  for (auto const & file : include.entryList({"priorities_*.prio.txt"}, QDir::Files))
  {
    auto const source = include.filePath(file);
    auto const staged = priorities.filePath(file);
    if (!QFile::copy(source, staged) ||
        !QFile::setPermissions(staged, QFileDevice::ReadOwner | QFileDevice::WriteOwner))
      throw std::runtime_error("Cannot stage priority file " + source.toStdString());
  }

  auto const report =
      RunPython({GetScriptPath("libkomwm.py", "../tools/kothic/src"), "-s", dir + "/" + theme + "/style.mapcss", "-o",
                 work + "/" + family + "_" + theme, "-p", priorities.path(), "-d", work});
  for (auto const & line : report.split('\n'))
    if (line.startsWith("WARNING:"))
      LOG(LWARNING, (line.toStdString()));
}
}  // namespace

void BuildDrawingRules(QString const & root, QString const & family, QString const & output, bool forIndex)
{
  // Keep the compiler's type definitions separate from the fixed types used by the app and style tests.
  QTemporaryDir scratch;
  if (!scratch.isValid())
    throw std::runtime_error(scratch.errorString().toStdString());
  auto const work = scratch.path();
  // Kothic accumulates colors and patterns. Seed them with the other families and transit colors.
  for (auto const * input : {"mapcss-mapping.csv", "mapcss-dynamic.txt", "colors.txt", "patterns.txt"})
    CopyFromDataDir(input, work);

  BuildVariant(root, family, "light", work);
  BuildVariant(root, family, "dark", work);
  RunPython({GetScriptPath("merge_variants.py", "../tools/kothic/src"), output + "/drules_" + family, "light",
             work + "/" + family + "_light.bin", "dark", work + "/" + family + "_dark.bin"});

  for (QString const name : {"colors.txt", "patterns.txt"})
    if (!QFile::copy(work + "/" + name, output + "/" + name))
      throw std::runtime_error("Cannot stage " + name.toStdString());

  if (forIndex)
  {
    // The first input supplies the base rules. Match generate_drules.sh's merge order.
    QStringList args{GetScriptPath("merge_styles.py", "../tools/kothic/src")};
    for (QString const other : {"default", "vehicle", "outdoors"})
    {
      if (other != family)
        BuildVariant(root, other, "light", work);
      args << work + "/" + other + "_light.bin";
    }
    args << output + "/drules_merged.bin";
    RunPython(args);
  }
}
}  // namespace build_style

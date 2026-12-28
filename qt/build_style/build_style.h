#pragma once

#include "indexer/map_style.hpp"

#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>

#include <cstdint>
#include <functional>
#include <memory>

class QWidget;

namespace build_style
{
// One opened MapCSS file and its last successful build. Only the GUI thread publishes results.
class Session
{
public:
  explicit Session(QString const & mapcssFile);
  MapStyle GetMapStyle() const { return m_style; }
  QString const & Source() const { return m_source; }

  // A nonzero catalog version requests a geometry rebuild after Framework releases the maps.
  void Build(QWidget * parent, QString const & title, int64_t indexVersion = 0);
  void RunPendingReindex() const;
  QString Statistics() const;
  QString RunTests() const;
  QString ExportPhonePackage(QString const & targetDir, std::function<bool()> const & confirmOverwrite) const;

private:
  QString RulesFile() const { return "drules_" + m_family + ".bin"; }

  QString m_source;
  QString m_stylesRoot;
  QString m_family;
  MapStyle m_style;
  std::unique_ptr<QTemporaryDir> m_build;
  QStringList m_reindexArgs;
};

void PrepareEditableWorld();
}  // namespace build_style

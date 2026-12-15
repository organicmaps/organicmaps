#pragma once

#include <QtCore/QStringList>

class QLocale;
class QWidget;
class Framework;

namespace qt
{
void ImportMapFiles(QWidget * parent, Framework & framework, QStringList const & paths, QLocale const & locale);
}  // namespace qt

#pragma once

#include <QtCore/QString>

namespace build_style
{
// Compile both variants of the selected family. For indexing, also compile every other light variant.
void BuildDrawingRules(QString const & root, QString const & family, QString const & output, bool forIndex);
}  // namespace build_style

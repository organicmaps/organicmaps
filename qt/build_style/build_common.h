#pragma once

#include <QtCore/QStringList>

#include <functional>

class QWidget;

namespace build_style
{
// Run the worker while Qt continues painting and dispatching events. Rethrow failures on the GUI thread.
void RunWithProgress(QWidget * parent, QString const & title, std::function<void()> work);

QString RunPython(QStringList const & args);
QString RunHelper(QString const & program, QStringList const & args);
QString GetScriptPath(QString const & name, QString const & relativeDir);
QString GetHelperPath(QString const & name);
void CopyFromDataDir(QString const & name, QString const & destDir);
}  // namespace build_style

// The project built by Sphinx as one page, for the PDF: the app's build script
// (resources/sphinx/mysteditor_build.py --pdf), run with a Python that has Sphinx.
#pragma once

#include "Project.h"

#include <QList>
#include <QMap>
#include <QString>
#include <optional>

namespace Wysette {

struct BuildWarning {
  QString source; // relative to the source directory; empty if not located
  int line = 0; // 0: none
  QString level;
  QString message;
};

struct OnePage {
  QString html; // the page's file
  QMap<QString, QString> variables; // conf.py's values for the PDF's {name}s
  QString version;
  QString release;
  QList<BuildWarning> warnings;
};

// The Python to build with: `given`, else a virtualenv in or above the project (up
// to the opened folder), the active one, or python3. Throws when it has no Sphinx.
QString findPython(const std::optional<QString>& given, const QString& root, const Project& project);

OnePage buildOnePage(const Project& project, const QString& python, const QMap<QString, QString>& env, bool siteCss);

} // namespace Wysette

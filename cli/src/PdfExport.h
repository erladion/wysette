// A project's PDF, as File → Export PDF makes it (pdf/export.ts): the one-page build
// laid out with its [pdf] settings by the app's own layout script, and printed by
// Chrome twice (the first print's outline gives the contents' page numbers).
#pragma once

#include "Chrome.h"
#include "Project.h"
#include "Settings.h"
#include "SphinxBuild.h"

#include <QByteArray>
#include <functional>

namespace Wysette {

struct PdfResult {
  QByteArray pdf;
  int pages = 0;
  QList<BuildWarning> warnings; // the one-page build's
};

// A file name for the project's PDF: its name, without characters file systems refuse.
QString pdfName(const Project& project);

// Throws what went wrong. `build` makes the one page; `step` tells how it's going.
PdfResult makePdf(const QString& root, const PdfSettings& settings, const QString& projectName, const std::function<OnePage()>& build, Chrome& chrome, const std::function<void(const QString&)>& step);

} // namespace Wysette

// A project's [pdf] and [sphinx.env] settings, from its .wysette.toml files, read as
// the app reads them (core/editor-config.ts), with the same problems reported.
#pragma once

#include "Project.h"

#include <QList>
#include <QMap>
#include <QString>
#include <optional>

namespace Wysette {

// A part of the cover moved from its usual place: mm from the page's top-left corner.
struct CoverPlace {
  double x = 0;
  double y = 0;
  std::optional<double> width;
  std::optional<double> size; // pt
  QString align; // left, center, right; empty: as usual
};

struct CoverImage {
  QString file; // as written
  QString path; // relative to the opened folder; empty when it can't be told
  double x = 0;
  double y = 0;
  double width = 0;
  std::optional<double> height;
};

// A file named in the settings: as written, and relative to the opened folder (empty
// when it can't be told).
struct NamedFile {
  QString file;
  QString path;
};

struct PdfSettings {
  QString paper = "A4";
  NamedFile logo;
  std::optional<QString> title; // none: the root page's
  QString subtitle = "{date}";
  QString note;
  NamedFile coverBackground;
  QString coverColor;
  QList<CoverImage> coverImages;
  QMap<QString, CoverPlace> cover; // by part: logo, title, subtitle, note
  QString font;
  QString headingFont;
  QString codeFont;
  QList<NamedFile> fonts;
  QStringList header = {"", "", "{chapter}"};
  QStringList footer = {"", "{page}", ""};
  QString headersOn = "numbered";
  QString numbering = "content";
  int tocDepth = 2;
  bool siteCss = true;
  NamedFile css;
  QMap<QString, QString> variables;
};

struct SettingsProblem {
  QString file;
  QString message;
};

struct Settings {
  PdfSettings pdf;
  QMap<QString, QString> sphinxEnv;
  QList<SettingsProblem> problems;
};

// The settings files merged, outermost first.
Settings loadSettings(const QList<SettingsSource>& sources);

} // namespace Wysette

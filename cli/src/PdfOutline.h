// Which page each heading of a printed PDF is on, from its outline (Chromium makes an
// entry per heading), for the contents' page numbers. As pdf/outline.ts, with a reader
// for what Chromium writes (Skia's PDF 1.4: a classic xref table, its dictionaries
// uncompressed) in place of pdf-lib.
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace Wysette {

struct OutlineEntry {
  QString title;
  int page = 0; // from 1; 0 when not found
};

struct Outline {
  QList<OutlineEntry> entries;
  int pageCount = 0;
};

// Empty entries when the PDF can't be read this way.
Outline outlineOf(const QByteArray& pdf);

// The page of each heading (0 when not found): lined up with the outline's entries by
// their texts, and between those one for one where there are as many of each.
QList<int> headingPages(const QStringList& headings, const QList<OutlineEntry>& entries);

} // namespace Wysette

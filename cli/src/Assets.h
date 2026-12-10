// The files the PDF embeds: images as data: URLs (with their shape), font files as
// @font-face rules, and the PDF stylesheet with its references made absolute. As
// pdf/export.ts and pdf/fonts.ts do them.
#pragma once

#include <QByteArray>
#include <QString>

namespace Wysette {

struct ImageData {
  QString url; // a data: URL
  double ratio = 3; // width over height
};

// An image the settings name (relative to the opened folder); `what` names it in errors.
ImageData imageData(const QString& root, const QString& path, const QString& what);

struct LogoImages {
  QString cover; // as it is
  QString margin; // an SVG of the margins' height
};

LogoImages logoImages(const QString& root, const QString& logo);

// The project's PDF stylesheet, its url()s and @imports as file: URLs.
QString pdfStylesheet(const QString& root, const QString& path);

// An @font-face rule for a font file, named from its own tables.
QString fontFace(const QByteArray& bytes, const QString& file);

// A CSS string, quoted.
QString cssString(const QString& s);

} // namespace Wysette

#include "Assets.h"

#include "Common.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMap>
#include <QRegularExpression>
#include <QUrl>
#include <cmath>

namespace Wysette {

namespace {

const QHash<QString, QString> IMAGE_TYPES = {
  {"svg", "image/svg+xml"}, {"png", "image/png"}, {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"gif", "image/gif"}, {"webp", "image/webp"},
};

struct FontFormat {
  QString type;
  QString format;
};

const QHash<QString, FontFormat> FONT_FORMATS = {
  {"ttf", {"font/ttf", "truetype"}}, {"otf", {"font/otf", "opentype"}}, {"woff", {"font/woff", "woff"}}, {"woff2", {"font/woff2", "woff2"}},
};

// Big-endian reads that give 0 past the end: a damaged file isn't worth a crash.
quint32 u16(const QByteArray& b, QtSize at) {
  if (at < 0 || at + 2 > b.size()) {
    return 0;
  }
  return (quint8(b[at]) << 8) | quint8(b[at + 1]);
}

quint32 u32(const QByteArray& b, QtSize at) {
  return (u16(b, at) << 16) | u16(b, at + 2);
}

QByteArray readFile(const QString& path, const QString& missing) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    throw CliError{missing};
  }
  return file.readAll();
}

// A PNG's or JPEG's width over height (what Electron's nativeImage reads); 0 if unknown.
double rasterRatio(const QByteArray& b) {
  if (b.startsWith("\x89PNG")) {
    const double h = u32(b, 20);
    return h > 0 ? u32(b, 16) / h : 0;
  }
  if (b.startsWith("\xFF\xD8")) {
    for (QtSize at = 2; at + 9 < b.size();) {
      if (quint8(b[at]) != 0xFF) {
        return 0;
      }
      const int marker = quint8(b[at + 1]);
      // Start of frame: any SOFn but DHT (C4), JPG (C8) and DAC (CC).
      if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
        const double h = u16(b, at + 5);
        return h > 0 ? u16(b, at + 7) / h : 0;
      }
      at += 2 + u16(b, at + 2);
    }
  }
  return 0;
}

double svgRatio(const QString& svg) {
  static const QRegularExpression box(R"(viewBox\s*=\s*["']\s*[-\d.]+[\s,]+[-\d.]+[\s,]+([\d.]+)[\s,]+([\d.]+))");
  static const QRegularExpression width(R"(<svg[^>]*\swidth\s*=\s*["']([\d.]+))");
  static const QRegularExpression height(R"(<svg[^>]*\sheight\s*=\s*["']([\d.]+))");
  const QRegularExpressionMatch b = box.match(svg);
  if (b.hasMatch() && b.captured(2).toDouble() != 0) {
    return b.captured(1).toDouble() / b.captured(2).toDouble();
  }
  const QRegularExpressionMatch w = width.match(svg);
  const QRegularExpressionMatch h = height.match(svg);
  if (w.hasMatch() && h.hasMatch() && h.captured(1).toDouble() != 0) {
    return w.captured(1).toDouble() / h.captured(1).toDouble();
  }
  return 3;
}

// The font's tables by tag: TrueType and OpenType (the first font of a collection)
// and WOFF; none for what can't be read this way (WOFF2).
QMap<QByteArray, QByteArray> fontTables(const QByteArray& b) {
  QMap<QByteArray, QByteArray> out;
  const QByteArray sig = b.left(4);
  if (sig == "wOFF") {
    for (quint32 i = 0, n = u16(b, 12); i < n; i++) {
      const QtSize o = 44 + i * 20;
      const quint32 offset = u32(b, o + 4);
      const quint32 length = u32(b, o + 8);
      const quint32 original = u32(b, o + 12);
      QByteArray data = b.mid(offset, length);
      if (length < original) {
        // qUncompress wants zlib's data after its expected size.
        QByteArray sized(4, '\0');
        sized[0] = char(original >> 24);
        sized[1] = char(original >> 16);
        sized[2] = char(original >> 8);
        sized[3] = char(original);
        data = qUncompress(sized + data);
      }
      out.insert(b.mid(o, 4), data);
    }
    return out;
  }
  const QtSize base = sig == "ttcf" ? u32(b, 12) : 0;
  const QByteArray kind = b.mid(base, 4);
  if (kind != QByteArray("\0\x01\0\0", 4) && kind != "OTTO" && kind != "true") {
    return out;
  }
  for (quint32 i = 0, n = u16(b, base + 4); i < n; i++) {
    const QtSize o = base + 12 + i * 16;
    out.insert(b.mid(o, 4), b.mid(u32(b, o + 8), u32(b, o + 12)));
  }
  return out;
}

// A name from the name table: the first of `ids` there is, in English if it has it.
QString nameOf(const QByteArray& name, std::initializer_list<int> ids) {
  struct Found {
    QString text;
    bool english = false;
  };
  QHash<int, Found> found;
  const quint32 strings = u16(name, 4);
  for (quint32 i = 0, n = u16(name, 2); i < n; i++) {
    const QtSize o = 6 + i * 12;
    const quint32 platform = u16(name, o);
    const quint32 encoding = u16(name, o + 2);
    const quint32 language = u16(name, o + 4);
    const int id = int(u16(name, o + 6));
    const QByteArray bytes = name.mid(strings + u16(name, o + 10), u16(name, o + 8));
    QString text;
    if (platform == 0 || platform == 3) {
      for (QtSize k = 0; k + 1 < bytes.size(); k += 2) {
        text.append(QChar(char16_t((quint8(bytes[k]) << 8) | quint8(bytes[k + 1]))));
      }
    } else if (platform == 1 && encoding == 0) {
      text = QString::fromLatin1(bytes);
    } else {
      continue;
    }
    const bool english = platform == 1 || language == 0x409;
    if (!text.trimmed().isEmpty() && (!found.contains(id) || (english && !found[id].english))) {
      found[id] = {text.trimmed(), english};
    }
  }
  for (int id : ids) {
    if (found.contains(id)) {
      return found[id].text;
    }
  }
  return {};
}

struct FontInfo {
  QString family;
  QString weight; // "700", or "100 900" for a variable font
  QString style;
};

// From the file's name, for fonts whose tables can't be read: "Brand-BoldItalic.woff2".
FontInfo fromFileName(const QString& file) {
  const QString stem = QFileInfo(file).completeBaseName();
  static const QRegularExpression lastSeparator("[-_ ](?=[^-_ ]*$)");
  const QRegularExpressionMatch m = lastSeparator.match(stem);
  const QString family = m.hasMatch() ? stem.left(m.capturedStart()) : stem;
  const QString styles = m.hasMatch() ? stem.mid(m.capturedEnd()) : QString();
  static const QList<QPair<QRegularExpression, int>> weights = {
    {QRegularExpression("thin|hairline", QRegularExpression::CaseInsensitiveOption), 100},
    {QRegularExpression("extra-?light|ultra-?light", QRegularExpression::CaseInsensitiveOption), 200},
    {QRegularExpression("light", QRegularExpression::CaseInsensitiveOption), 300},
    {QRegularExpression("medium", QRegularExpression::CaseInsensitiveOption), 500},
    {QRegularExpression("semi-?bold|demi-?bold", QRegularExpression::CaseInsensitiveOption), 600},
    {QRegularExpression("extra-?bold|ultra-?bold", QRegularExpression::CaseInsensitiveOption), 800},
    {QRegularExpression("black|heavy", QRegularExpression::CaseInsensitiveOption), 900},
    {QRegularExpression("bold", QRegularExpression::CaseInsensitiveOption), 700},
  };
  int weight = 400;
  for (const auto& [re, w] : weights) {
    if (re.match(styles).hasMatch()) {
      weight = w;
      break;
    }
  }
  static const QRegularExpression italic("italic|oblique", QRegularExpression::CaseInsensitiveOption);
  return {styles.isEmpty() ? stem : family, QString::number(weight), italic.match(styles).hasMatch() ? "italic" : "normal"};
}

FontInfo fontInfo(const QByteArray& b, const QString& file) {
  const FontInfo guess = fromFileName(file);
  const QMap<QByteArray, QByteArray> tables = fontTables(b);
  if (tables.isEmpty()) {
    return guess;
  }
  const QByteArray name = tables.value("name");
  const QByteArray os2 = tables.value("OS/2");
  QString weight = os2.size() >= 6 ? QString::number(u16(os2, 4)) : guess.weight;
  const QByteArray fvar = tables.value("fvar");
  if (fvar.size() >= 16) {
    const quint32 axes = u16(fvar, 4);
    const quint32 count = u16(fvar, 8);
    const quint32 size = u16(fvar, 10);
    for (quint32 i = 0; i < count; i++) {
      const QtSize o = axes + i * size;
      if (fvar.mid(o, 4) == "wght") {
        const auto fixed = [&](QtSize at) { return std::lround(qint32(u32(fvar, at)) / 65536.0); };
        weight = QStringLiteral("%1 %2").arg(fixed(o + 4)).arg(fixed(o + 12));
      }
    }
  }
  const bool italic = os2.size() >= 64 ? (u16(os2, 62) & 1) == 1 : guess.style == "italic";
  const QString family = name.isEmpty() ? QString() : nameOf(name, {16, 1});
  return {family.isEmpty() ? guess.family : family, weight, italic ? "italic" : "normal"};
}

} // namespace

ImageData imageData(const QString& root, const QString& path, const QString& what) {
  const QString ext = QFileInfo(path).suffix().toLower();
  if (!IMAGE_TYPES.contains(ext)) {
    throw CliError{QStringLiteral("The %1 must be an SVG, PNG, JPEG, GIF or WebP image: %2").arg(what, path)};
  }
  const QString type = IMAGE_TYPES[ext];
  const QByteArray bytes = readFile(resolveForReading(root, path), QStringLiteral("There’s no %1 at %2.").arg(what, path));
  ImageData image;
  if (type == "image/svg+xml") {
    image.ratio = svgRatio(QString::fromUtf8(bytes));
  } else if (const double r = rasterRatio(bytes); r > 0) {
    image.ratio = r;
  }
  image.url = QStringLiteral("data:%1;base64,%2").arg(type, QString::fromLatin1(bytes.toBase64()));
  return image;
}

LogoImages logoImages(const QString& root, const QString& logo) {
  const ImageData image = imageData(root, logo, "logo");
  const int height = 30; // px, about 8 mm
  const long width = std::lround(height * image.ratio);
  const QString sized = QStringLiteral(R"(<svg xmlns="http://www.w3.org/2000/svg" width="%1" height="%2" viewBox="0 0 %1 %2"><image href="%3" width="%1" height="%2" preserveAspectRatio="xMidYMid meet"/></svg>)")
                          .arg(width)
                          .arg(height)
                          .arg(image.url);
  return {image.url, "data:image/svg+xml;base64," + QString::fromLatin1(sized.toUtf8().toBase64())};
}

QString pdfStylesheet(const QString& root, const QString& path) {
  const QString file = resolveForReading(root, path);
  QString css = QString::fromUtf8(readFile(file, QStringLiteral("There’s no PDF stylesheet at %1.").arg(path)));
  const QString dir = QFileInfo(file).path();
  // A stylesheet added to the page as text has no place of its own to resolve them against.
  const auto absolute = [&](const QString& ref) {
    static const QRegularExpression already(R"(^([a-z][\w+.-]*:|#|/))", QRegularExpression::CaseInsensitiveOption);
    if (already.match(ref).hasMatch()) {
      return ref;
    }
    return QUrl::fromLocalFile(QDir::cleanPath(dir + '/' + ref)).toString(QUrl::FullyEncoded);
  };
  const auto replaceAll = [](const QString& text, const QRegularExpression& re, const auto& with) {
    QString out;
    QtSize last = 0;
    for (QRegularExpressionMatchIterator it = re.globalMatch(text); it.hasNext();) {
      const QRegularExpressionMatch m = it.next();
      out += text.mid(last, m.capturedStart() - last) + with(m);
      last = m.capturedEnd();
    }
    return out + text.mid(last);
  };
  static const QRegularExpression url(R"(url\(\s*(['"]?)([^'")]+)\1\s*\))");
  static const QRegularExpression import(R"(@import\s+(['"])([^'"]+)\1)");
  css = replaceAll(css, url, [&](const QRegularExpressionMatch& m) { return QStringLiteral("url(%1%2%1)").arg(m.captured(1), absolute(m.captured(2).trimmed())); });
  return replaceAll(css, import, [&](const QRegularExpressionMatch& m) { return QStringLiteral("@import %1%2%1").arg(m.captured(1), absolute(m.captured(2))); });
}

QString cssString(const QString& s) {
  QString escaped = s;
  escaped.replace("\\", "\\\\").replace("\"", "\\\"");
  return '"' + escaped + '"';
}

QString fontFace(const QByteArray& bytes, const QString& file) {
  const FontInfo info = fontInfo(bytes, file);
  const FontFormat format = FONT_FORMATS.value(QFileInfo(file).suffix().toLower());
  return QStringLiteral("@font-face { font-family: %1; font-weight: %2; font-style: %3; src: url(data:%4;base64,%5) format(\"%6\"); }")
    .arg(cssString(info.family), info.weight, info.style, format.type, QString::fromLatin1(bytes.toBase64()), format.format);
}

} // namespace Wysette

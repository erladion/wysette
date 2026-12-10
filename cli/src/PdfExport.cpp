#include "PdfExport.h"

#include "Assets.h"
#include "Common.h"
#include "PdfOutline.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>

namespace Wysette {

namespace {

constexpr int LOAD_TIMEOUT_MS = 2 * 60 * 1000;

QByteArray resource(const QString& name) {
  QFile file(":/assets/" + name);
  if (!file.open(QIODevice::ReadOnly)) {
    throw CliError{"the build is missing " + name};
  }
  return file.readAll();
}

QJsonValue orNull(const QString& s) {
  return s.isEmpty() ? QJsonValue() : QJsonValue(s);
}

QJsonValue orNull(const std::optional<double>& v) {
  return v ? QJsonValue(*v) : QJsonValue();
}

QString jsString(const QString& s) {
  return QString::fromUtf8(QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact).chopped(1).mid(1));
}

// The locale the app formats {date} in (Electron's app.getLocale()).
QString locale() {
  const QLocale system = QLocale::system();
  return system.language() == QLocale::C ? "en-US" : system.bcp47Name();
}

// A page script's value; throws what it threw.
QJsonValue evaluate(Chrome& chrome, const QString& session, const QString& expression) {
  const QJsonObject result = chrome.call("Runtime.evaluate", {{"expression", expression}, {"awaitPromise", true}, {"returnByValue", true}}, session);
  if (result.contains("exceptionDetails")) {
    const QJsonObject details = result.value("exceptionDetails").toObject();
    const QString description = details.value("exception").toObject().value("description").toString();
    throw CliError{"The page’s layout failed: " + (description.isEmpty() ? details.value("text").toString() : description)};
  }
  return result.value("result").toObject().value("value");
}

QByteArray printToPdf(Chrome& chrome, const QString& session) {
  // Paper, margins, headers and footers are the page's CSS (layout.js).
  const QJsonObject params = {
    {"preferCSSPageSize", true},
    {"printBackground", true},
    // Tagged (accessible) PDF; Chromium makes the outline from its headings.
    {"generateTaggedPDF", true},
    {"generateDocumentOutline", true},
    // Read in parts: a long manual's PDF in one message could be more than a JSON
    // document holds (about 128 MB in Qt 5).
    {"transferMode", "ReturnAsStream"},
  };
  const QString stream = chrome.call("Page.printToPDF", params, session).value("stream").toString();
  QByteArray pdf;
  for (;;) {
    const QJsonObject part = chrome.call("IO.read", {{"handle", stream}, {"size", 4 * 1024 * 1024}}, session);
    const QByteArray data = part.value("data").toString().toLatin1();
    pdf += part.value("base64Encoded").toBool() ? QByteArray::fromBase64(data) : data;
    if (part.value("eof").toBool()) {
      break;
    }
  }
  chrome.call("IO.close", {{"handle", stream}}, session);
  return pdf;
}

PdfResult print(Chrome& chrome, const QString& htmlFile, QJsonObject layout, const QString& css, const std::function<void(const QString&)>& step) {
  const QString target = chrome.call("Target.createTarget", {{"url", "about:blank"}, {"width", 1000}, {"height", 1400}}).value("targetId").toString();
  PdfResult result;
  try {
    const QString session = chrome.call("Target.attachToTarget", {{"targetId", target}, {"flatten", true}}).value("sessionId").toString();
    chrome.call("Page.enable", {}, session);
    const QJsonObject navigated = chrome.call("Page.navigate", {{"url", QUrl::fromLocalFile(htmlFile).toString(QUrl::FullyEncoded)}}, session);
    if (navigated.contains("errorText")) {
      throw CliError{QStringLiteral("Chrome couldn’t open %1: %2").arg(htmlFile, navigated.value("errorText").toString())};
    }
    // Navigation has committed: wait for the page to finish loading.
    evaluate(chrome, session, "new Promise((r) => (document.readyState === 'complete' ? r() : addEventListener('load', () => r(), { once: true })))");

    // As Electron's insertCSS: before the page's stylesheets.
    evaluate(chrome, session, QStringLiteral("document.head.prepend(Object.assign(document.createElement('style'), { textContent: %1 }))").arg(jsString(QString::fromUtf8(resource("print.css")))));
    // The project's own, after them: it has the last word.
    if (!css.isEmpty()) {
      evaluate(chrome, session, QStringLiteral("document.head.append(Object.assign(document.createElement('style'), { textContent: %1 }))").arg(jsString(css)));
    }
    layout.insert("date", evaluate(chrome, session, QStringLiteral("new Date().toLocaleDateString(%1, { year: 'numeric', month: 'long', day: 'numeric' })").arg(jsString(locale()))).toString());
    layout.insert("rootDoc", QFileInfo(htmlFile).completeBaseName());
    const QString options = QString::fromUtf8(QJsonDocument(layout).toJson(QJsonDocument::Compact));
    const QString script = QString::fromUtf8(resource("layout.js")).replace("__WYSETTE_LAYOUT_OPTIONS__", options);
    const QJsonObject laidOut = evaluate(chrome, session, script).toObject();
    QStringList headings;
    for (const QJsonValue& h : laidOut.value("headings").toArray()) {
      headings.append(h.toString());
    }
    const int firstChapter = laidOut.value("firstChapter").toInt(-1);

    step("Laying out the pages…");
    const QByteArray first = printToPdf(chrome, session);
    const Outline outline = outlineOf(first);
    const QList<int> physical = headingPages(headings, outline.entries);
    result.pdf = first;
    result.pages = outline.pageCount;
    if (std::any_of(physical.begin(), physical.end(), [](int p) { return p > 0; })) {
      // Numbered from the first chapter: the pages before it (cover, contents, the
      // root page's own text) don't count.
      const int front = firstChapter >= 0 && firstChapter < physical.size() && physical[firstChapter] > 0 ? physical[firstChapter] - 1 : 0;
      QJsonArray numbers;
      for (int p : physical) {
        numbers.append(p > 0 ? p - front : 0);
      }
      step("Numbering the contents…");
      evaluate(chrome, session, QStringLiteral("window.__pdfNumber(%1); window.__pdfMargins(%2)").arg(QString::fromUtf8(QJsonDocument(numbers).toJson(QJsonDocument::Compact))).arg(outline.pageCount - front));
      result.pdf = printToPdf(chrome, session);
    }
  } catch (...) {
    try {
      chrome.call("Target.closeTarget", {{"targetId", target}});
    } catch (const CliError&) {
      // Chrome has gone: what went wrong first is the news
    }
    throw;
  }
  chrome.call("Target.closeTarget", {{"targetId", target}});
  return result;
}

} // namespace

QString pdfName(const Project& project) {
  static const QRegularExpression refused(R"([\\/:*?"<>|]+)");
  const QString name = QString(project.name).replace(refused, " ").trimmed();
  return name.isEmpty() ? "manual" : name;
}

PdfResult makePdf(const QString& root, const PdfSettings& settings, const QString& projectName, const std::function<OnePage()>& build, Chrome& chrome, const std::function<void(const QString&)>& step) {
  step("Building the pages with Sphinx…");
  if (!settings.css.file.isEmpty() && settings.css.path.isEmpty()) {
    throw CliError{"The PDF stylesheet must be in the opened folder: " + settings.css.file};
  }
  const QString css = settings.css.path.isEmpty() ? QString() : pdfStylesheet(root, settings.css.path);
  const OnePage page = build();
  if (!settings.logo.file.isEmpty() && settings.logo.path.isEmpty()) {
    throw CliError{"The logo must be in the opened folder: " + settings.logo.file};
  }
  if (!settings.coverBackground.file.isEmpty() && settings.coverBackground.path.isEmpty()) {
    throw CliError{"The cover background must be in the opened folder: " + settings.coverBackground.file};
  }
  const std::optional<LogoImages> logo = settings.logo.path.isEmpty() ? std::nullopt : std::optional(logoImages(root, settings.logo.path));
  const QString background = settings.coverBackground.path.isEmpty() ? QString() : imageData(root, settings.coverBackground.path, "cover background").url;

  // The project's font files, embedded: the PDF looks the same on every computer.
  QStringList faces;
  for (const NamedFile& f : settings.fonts) {
    if (f.path.isEmpty()) {
      throw CliError{"Font files must be in the opened folder: " + f.file};
    }
    QFile file(resolveForReading(root, f.path));
    if (!file.open(QIODevice::ReadOnly)) {
      throw CliError{QStringLiteral("There’s no font file at %1.").arg(f.path)};
    }
    faces.append(fontFace(file.readAll(), f.path));
  }
  const QJsonObject constants = QJsonDocument::fromJson(resource("constants.json")).object();
  const QString textFonts = constants.value("textFonts").toString();
  const QString codeFonts = constants.value("codeFonts").toString();
  const auto family = [](const QString& name, const QString& fallback) { return name.isEmpty() ? fallback : cssString(name) + ", " + fallback; };
  const QJsonObject fonts = {
    {"text", family(settings.font, textFonts)},
    {"heading", family(settings.headingFont.isEmpty() ? settings.font : settings.headingFont, textFonts)},
    {"code", family(settings.codeFont, codeFonts)},
    {"faces", faces.join('\n')},
  };
  QJsonArray graphics;
  for (const CoverImage& img : settings.coverImages) {
    if (img.path.isEmpty()) {
      throw CliError{"Graphics on the cover must be in the opened folder: " + img.file};
    }
    graphics.append(QJsonObject{{"src", imageData(root, img.path, "graphic").url}, {"x", img.x}, {"y", img.y}, {"width", img.width}, {"height", orNull(img.height)}});
  }
  QJsonObject places;
  for (auto it = settings.cover.begin(); it != settings.cover.end(); ++it) {
    places.insert(it.key(), QJsonObject{{"x", it->x}, {"y", it->y}, {"width", orNull(it->width)}, {"size", orNull(it->size)}, {"align", orNull(it->align)}});
  }
  QJsonObject variables;
  for (auto it = page.variables.begin(); it != page.variables.end(); ++it) {
    variables.insert(it.key(), it.value());
  }
  for (auto it = settings.variables.begin(); it != settings.variables.end(); ++it) {
    variables.insert(it.key(), it.value());
  }
  const QJsonObject layout = {
    {"paper", settings.paper},
    {"title", settings.title ? QJsonValue(*settings.title) : QJsonValue()},
    {"subtitle", settings.subtitle},
    {"note", settings.note},
    {"coverLogo", logo ? QJsonValue(logo->cover) : QJsonValue()},
    {"coverBackground", orNull(background)},
    {"coverColor", orNull(settings.coverColor)},
    {"coverImages", graphics},
    {"coverPlaces", places},
    {"marginLogo", logo ? QJsonValue(logo->margin) : QJsonValue()},
    {"fonts", fonts},
    {"header", QJsonArray::fromStringList(settings.header)},
    {"footer", QJsonArray::fromStringList(settings.footer)},
    {"headersOn", settings.headersOn},
    {"numbering", settings.numbering},
    {"tocDepth", settings.tocDepth},
    {"project", projectName},
    {"version", page.version},
    {"release", page.release},
    {"variables", variables},
    {"paperSize", constants.value("paperMm").toObject().value(settings.paper)},
  };
  PdfResult result = print(chrome, page.html, layout, css, step);
  result.warnings = page.warnings;
  return result;
}

} // namespace Wysette

#include "Settings.h"

#include "Common.h"

#include <QLocale>
#include <QRegularExpression>
#include <cmath>
#include <toml++/toml.hpp>

namespace Wysette {

namespace {

const QStringList SECTIONS = {"directives", "roles", "tables", "conditions", "sphinx", "asciidoctor", "pdf"};
const QStringList PDF_KEYS = {"paper", "logo", "title", "subtitle", "note", "cover_background", "cover_color", "cover_images", "cover", "font", "heading_font", "code_font", "fonts", "headers_on", "header", "footer", "numbering", "toc_depth", "site_css", "css", "variables"};
const QStringList PDF_PLACEHOLDERS = {"page", "pages", "chapter", "title", "date", "version", "release", "project", "logo"};
const QStringList COVER_PARTS = {"logo", "title", "subtitle", "note"};

QString str(const toml::key& key) {
  return QString::fromStdString(std::string(key.str()));
}

bool isNumber(const toml::node& node) {
  return node.is_integer() || node.is_floating_point();
}

double number(const toml::node& node) {
  return node.value<double>().value_or(0);
}

// As JavaScript's String(number) writes it.
QString numberText(double v) {
  if (std::floor(v) == v && std::fabs(v) < 1e21) {
    return QString::number(static_cast<qint64>(v));
  }
  return QString::number(v, 'g', QLocale::FloatingPointShortest);
}

bool isMm(const toml::node* node) {
  if (node == nullptr || !isNumber(*node)) {
    return false;
  }
  const double v = number(*node);
  return std::isfinite(v) && v >= -1000 && v <= 1000;
}

bool isStrings(const toml::node& node) {
  const toml::array* list = node.as_array();
  // is_homogeneous() is false for an empty list.
  return list != nullptr && (list->empty() || list->is_homogeneous(toml::node_type::string));
}

QStringList strings(const toml::node& node) {
  QStringList out;
  for (const toml::node& item : *node.as_array()) {
    out.append(QString::fromStdString(item.value<std::string>().value_or("")));
  }
  return out;
}

// `p` from the folder `dir` (both relative to the opened folder); empty if it climbs out.
QString joinPath(const QString& dir, const QString& p) {
  QStringList out;
  static const QRegularExpression slash(R"([\\/])");
  for (const QString& part : (dir + '/' + p).split(slash)) {
    if (part.isEmpty() || part == ".") {
      continue;
    }
    if (part == "..") {
      if (out.isEmpty()) {
        return {};
      }
      out.removeLast();
    } else {
      out.append(part);
    }
  }
  return out.join('/');
}

class PdfReader {
public:
  PdfReader(const toml::table& table, PdfSettings& pdf, const QString& file, QList<SettingsProblem>& problems)
      : m_table(table), m_pdf(pdf), m_file(file), m_problems(problems) {}

  void read() {
    if (const toml::node* paper = m_table.get("paper")) {
      const QString v = QString::fromStdString(paper->value<std::string>().value_or(""));
      if (paper->is_string() && (v == "A4" || v == "Letter")) {
        m_pdf.paper = v;
      } else {
        problem("[pdf] paper must be A4 or Letter");
      }
    }
    text("logo", [&](const QString& v) { m_pdf.logo = {v, near(v)}; });
    text("cover_background", [&](const QString& v) { m_pdf.coverBackground = {v, near(v)}; });
    text("cover_color", [&](const QString& v) {
      static const QRegularExpression hex("^#[0-9a-f]{3}([0-9a-f]{3})?$", QRegularExpression::CaseInsensitiveOption);
      static const QRegularExpression word("^[a-z]+$", QRegularExpression::CaseInsensitiveOption);
      if (v.isEmpty() || hex.match(v).hasMatch() || word.match(v).hasMatch()) {
        m_pdf.coverColor = v;
      } else {
        problem("[pdf] cover_color must be a colour, like \"#ffffff\" or \"white\"");
      }
    });
    text("font", [&](const QString& v) { m_pdf.font = v.trimmed(); });
    text("heading_font", [&](const QString& v) { m_pdf.headingFont = v.trimmed(); });
    text("code_font", [&](const QString& v) { m_pdf.codeFont = v.trimmed(); });
    readFonts();
    readCover();
    readCoverImages();
    text("title", [&](const QString& v) { m_pdf.title = v.isEmpty() ? std::nullopt : std::optional<QString>(v); });
    text("subtitle", [&](const QString& v) { m_pdf.subtitle = v; });
    text("note", [&](const QString& v) { m_pdf.note = v; });
    for (const char* key : {"header", "footer"}) {
      const toml::node* node = m_table.get(key);
      if (node == nullptr) {
        continue;
      }
      if (isStrings(*node) && node->as_array()->size() == 3) {
        (QString(key) == "header" ? m_pdf.header : m_pdf.footer) = strings(*node);
      } else {
        problem(QStringLiteral("[pdf] %1 must be three texts (left, centre, right), like [\"\", \"{page}\", \"\"]").arg(key));
      }
    }
    choice("headers_on", {"numbered", "not-cover", "all"}, m_pdf.headersOn, "[pdf] headers_on must be \"numbered\", \"not-cover\" or \"all\"");
    choice("numbering", {"content", "cover"}, m_pdf.numbering, "[pdf] numbering must be \"content\" or \"cover\"");
    if (const toml::node* depth = m_table.get("toc_depth")) {
      const double v = isNumber(*depth) ? number(*depth) : 0;
      if (std::floor(v) == v && v >= 1 && v <= 4) {
        m_pdf.tocDepth = static_cast<int>(v);
      } else {
        problem("[pdf] toc_depth must be 1, 2, 3 or 4");
      }
    }
    if (const toml::node* site = m_table.get("site_css")) {
      if (site->is_boolean()) {
        m_pdf.siteCss = site->value<bool>().value_or(true);
      } else {
        problem("[pdf] site_css must be true or false");
      }
    }
    text("css", [&](const QString& v) {
      if (!v.isEmpty() && !v.endsWith(".css", Qt::CaseInsensitive)) {
        problem("[pdf] css must be a stylesheet (.css)");
        return;
      }
      m_pdf.css = {v, near(v)};
    });
    readVariables();
    for (auto&& [key, value] : m_table) {
      if (!PDF_KEYS.contains(str(key))) {
        problem(QStringLiteral("[pdf] unknown setting \"%1\"").arg(str(key)));
      }
    }
  }

private:
  void problem(const QString& message) { m_problems.append({m_file, message}); }

  // A file named in the settings, relative to the opened folder (empty if absolute).
  QString near(const QString& v) const {
    static const QRegularExpression absolute(R"(^([a-z]:)?[\\/])", QRegularExpression::CaseInsensitiveOption);
    if (v.isEmpty() || absolute.match(v).hasMatch()) {
      return {};
    }
    const QtSize slash = m_file.lastIndexOf('/');
    return joinPath(slash < 0 ? QString() : m_file.left(slash), v);
  }

  template <typename Set>
  void text(const char* key, Set set) {
    const toml::node* node = m_table.get(key);
    if (node == nullptr) {
      return;
    }
    if (node->is_string()) {
      set(QString::fromStdString(node->value<std::string>().value_or("")));
    } else {
      problem(QStringLiteral("[pdf] %1 must be text").arg(key));
    }
  }

  void choice(const char* key, const QStringList& allowed, QString& out, const QString& message) {
    const toml::node* node = m_table.get(key);
    if (node == nullptr) {
      return;
    }
    const QString v = QString::fromStdString(node->value<std::string>().value_or(""));
    if (node->is_string() && allowed.contains(v)) {
      out = v;
    } else {
      problem(message);
    }
  }

  void readFonts() {
    const toml::node* node = m_table.get("fonts");
    if (node == nullptr) {
      return;
    }
    static const QRegularExpression fontFile(R"(\.(ttf|otf|woff2?)$)", QRegularExpression::CaseInsensitiveOption);
    bool ok = isStrings(*node);
    QStringList files = ok ? strings(*node) : QStringList();
    for (const QString& f : files) {
      ok = ok && fontFile.match(f).hasMatch();
    }
    if (!ok) {
      problem("[pdf] fonts must be a list of font files (.ttf, .otf, .woff or .woff2)");
      return;
    }
    m_pdf.fonts.clear();
    for (const QString& f : files) {
      m_pdf.fonts.append({f, near(f)});
    }
  }

  void readCover() {
    const toml::node* node = m_table.get("cover");
    if (node == nullptr) {
      return;
    }
    if (!node->is_table()) {
      problem("[pdf.cover] must be tables: [pdf.cover.title] and so on");
      return;
    }
    for (auto&& [key, value] : *node->as_table()) {
      const QString part = str(key);
      const QString where = QStringLiteral("[pdf.cover.%1]").arg(part);
      if (!COVER_PARTS.contains(part)) {
        problem(QStringLiteral("%1: the cover’s parts are logo, title, subtitle, note").arg(where));
        continue;
      }
      const toml::table* place = value.as_table();
      if (place != nullptr && place->empty()) {
        continue;
      }
      if (place == nullptr || !isMm(place->get("x")) || !isMm(place->get("y"))) {
        problem(QStringLiteral("%1: x and y are numbers of mm").arg(where));
        continue;
      }
      const toml::node* width = place->get("width");
      const toml::node* size = place->get("size");
      const bool sizeOk = size == nullptr || (isNumber(*size) && number(*size) > 0 && number(*size) <= 200);
      if ((width != nullptr && !isMm(width)) || !sizeOk) {
        problem(QStringLiteral("%1: width is mm, and size is points").arg(where));
        continue;
      }
      const toml::node* align = place->get("align");
      const QString alignText = align != nullptr ? QString::fromStdString(align->value<std::string>().value_or("")) : QString();
      if (align != nullptr && !(align->is_string() && QStringList{"left", "center", "right"}.contains(alignText))) {
        problem(QStringLiteral("%1: align is left, center or right").arg(where));
        continue;
      }
      CoverPlace at;
      at.x = number(*place->get("x"));
      at.y = number(*place->get("y"));
      if (width != nullptr) {
        at.width = number(*width);
      }
      if (size != nullptr) {
        at.size = number(*size);
      }
      at.align = alignText;
      m_pdf.cover[part] = at;
    }
  }

  void readCoverImages() {
    const toml::node* node = m_table.get("cover_images");
    if (node == nullptr) {
      return;
    }
    if (!node->is_array()) {
      problem("[pdf] cover_images must be a list, like [{ file = \"badge.svg\", x = 20, y = 200, width = 40 }]");
      return;
    }
    m_pdf.coverImages.clear();
    int i = 0;
    for (const toml::node& item : *node->as_array()) {
      const QString where = QStringLiteral("[pdf] cover_images, number %1").arg(++i);
      const toml::table* img = item.as_table();
      const toml::node* file = img != nullptr ? img->get("file") : nullptr;
      const QString name = file != nullptr ? QString::fromStdString(file->value<std::string>().value_or("")) : QString();
      if (img == nullptr || file == nullptr || !file->is_string() || name.isEmpty()) {
        problem(QStringLiteral("%1: needs a file").arg(where));
        continue;
      }
      const toml::node* height = img->get("height");
      if (!isMm(img->get("x")) || !isMm(img->get("y")) || !isMm(img->get("width")) || (height != nullptr && !isMm(height))) {
        problem(QStringLiteral("%1: x, y, width (and height) are numbers of mm").arg(where));
        continue;
      }
      CoverImage image;
      image.file = name;
      image.path = near(name);
      image.x = number(*img->get("x"));
      image.y = number(*img->get("y"));
      image.width = number(*img->get("width"));
      if (height != nullptr) {
        image.height = number(*height);
      }
      m_pdf.coverImages.append(image);
    }
  }

  void readVariables() {
    const toml::node* node = m_table.get("variables");
    if (node == nullptr) {
      return;
    }
    if (!node->is_table()) {
      problem("[pdf.variables] must be a table, like classification = \"Internal\"");
      return;
    }
    static const QRegularExpression word(R"(^\w+$)");
    for (auto&& [key, value] : *node->as_table()) {
      const QString name = str(key);
      if (!word.match(name).hasMatch()) {
        problem(QStringLiteral("[pdf.variables] %1: names are letters, digits and _").arg(name));
      } else if (PDF_PLACEHOLDERS.contains(name)) {
        problem(QStringLiteral("[pdf.variables] %1 is one of the PDF’s own placeholders").arg(name));
      } else if (value.is_string()) {
        m_pdf.variables[name] = QString::fromStdString(value.value<std::string>().value_or(""));
      } else if (isNumber(value)) {
        m_pdf.variables[name] = numberText(number(value));
      } else {
        problem(QStringLiteral("[pdf.variables] %1 must be text").arg(name));
      }
    }
  }

  const toml::table& m_table;
  PdfSettings& m_pdf;
  QString m_file;
  QList<SettingsProblem>& m_problems;
};

void readSphinx(const toml::node& node, Settings& settings, const QString& file) {
  auto problem = [&](const QString& message) { settings.problems.append({file, message}); };
  const toml::table* sx = node.as_table();
  if (sx == nullptr) {
    problem("[sphinx] must be a table");
    return;
  }
  for (auto&& [key, value] : *sx) {
    if (str(key) != "env") {
      problem(QStringLiteral("[sphinx] unknown setting \"%1\"").arg(str(key)));
    }
  }
  const toml::node* env = sx->get("env");
  if (env == nullptr) {
    return;
  }
  if (!env->is_table()) {
    problem("[sphinx.env] must be a table, like PRODUCT = \"enterprise\"");
    return;
  }
  static const QRegularExpression envName("^[A-Za-z_][A-Za-z0-9_]*$");
  for (auto&& [key, value] : *env->as_table()) {
    const QString name = str(key);
    if (!envName.match(name).hasMatch()) {
      problem(QStringLiteral("[sphinx.env] \"%1\" isn’t a valid variable name").arg(name));
    } else if (value.is_string()) {
      settings.sphinxEnv[name] = QString::fromStdString(value.value<std::string>().value_or(""));
    } else if (isNumber(value)) {
      settings.sphinxEnv[name] = numberText(number(value));
    } else if (value.is_boolean()) {
      settings.sphinxEnv[name] = value.value<bool>().value_or(false) ? "true" : "false";
    } else {
      problem(QStringLiteral("[sphinx.env] %1 must be text, a number or true/false").arg(name));
    }
  }
}

void applySettings(Settings& settings, const SettingsSource& source) {
  toml::table raw;
  try {
    raw = toml::parse(source.text.toStdString());
  } catch (const toml::parse_error& e) {
    settings.problems.append({source.file, QStringLiteral("Not valid TOML: %1").arg(QString::fromStdString(std::string(e.description())))});
    return;
  }
  for (auto&& [key, value] : raw) {
    if (!SECTIONS.contains(str(key))) {
      settings.problems.append({source.file, QStringLiteral("Unknown section [%1] (expected directives, roles, tables, conditions, sphinx, asciidoctor or pdf)").arg(str(key))});
    }
  }
  if (const toml::node* sphinx = raw.get("sphinx")) {
    readSphinx(*sphinx, settings, source.file);
  }
  if (const toml::node* pdf = raw.get("pdf")) {
    if (const toml::table* table = pdf->as_table()) {
      PdfReader(*table, settings.pdf, source.file, settings.problems).read();
    } else {
      settings.problems.append({source.file, "[pdf] must be a table"});
    }
  }
}

} // namespace

Settings loadSettings(const QList<SettingsSource>& sources) {
  Settings settings;
  for (const SettingsSource& source : sources) {
    applySettings(settings, source);
  }
  return settings;
}

} // namespace Wysette

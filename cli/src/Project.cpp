#include "Project.h"

#include "Common.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <optional>

namespace Wysette {

namespace {

constexpr int MAX_DEPTH = 6; // how deep conf.py is looked for
const QStringList SETTINGS_FILES = {".wysette.toml", ".mysteditor.toml"};
const QSet<QString> UNWATCHED_DIRS = {"_build", "node_modules", "__pycache__", "site-packages", "jupyter_execute"};
const QStringList PAGE_EXTENSIONS = {".md", ".adoc"};

QString readText(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {};
  }
  return QString::fromUtf8(file.readAll());
}

bool isPage(const QString& name) {
  return std::any_of(PAGE_EXTENSIONS.begin(), PAGE_EXTENSIONS.end(), [&](const QString& ext) { return name.endsWith(ext); });
}

// Hidden folders, dependencies, build output and Python environments.
bool skipDir(const QString& parent, const QString& name) {
  if (name.startsWith('.') || UNWATCHED_DIRS.contains(name) || name == "_static" || name == "_templates") {
    return true;
  }
  const QDir dir(QDir(parent).filePath(name));
  if (dir.exists("pyvenv.cfg") || dir.exists("conda-meta")) {
    return true;
  }
  // Build output, unless it holds pages ("Building" may be a documentation section).
  if (name == "build" || name == "dist") {
    const QStringList entries = dir.entryList(QDir::Files);
    return std::none_of(entries.begin(), entries.end(), isPage);
  }
  return false;
}

// The folders under `root` with a conf.py, following symlinks that stay inside it.
void findConfDirs(const QString& realRoot, const QString& dir, int depth, QStringList within, QStringList& found) {
  const QFileInfoList entries = QDir(dir).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
  QStringList subdirs;
  for (const QFileInfo& entry : entries) {
    if (entry.fileName().startsWith('.')) {
      continue;
    }
    QFileInfo target = entry;
    if (entry.isSymLink()) {
      const QString real = entry.canonicalFilePath();
      if (real.isEmpty() || !isInside(realRoot, real)) {
        continue;
      }
      target = QFileInfo(real);
      if (target.isDir() && within.contains(real)) {
        continue;
      }
    }
    if (target.isFile()) {
      if (entry.fileName() == "conf.py" && depth <= MAX_DEPTH) {
        found.append(dir);
      }
    } else if (target.isDir() && !skipDir(dir, entry.fileName())) {
      subdirs.append(entry.filePath());
    }
  }
  for (const QString& sub : subdirs) {
    const QString real = QFileInfo(sub).canonicalFilePath();
    findConfDirs(realRoot, sub, depth + 1, within + QStringList{real.isEmpty() ? sub : real}, found);
  }
}

// A conf.py that looks like Sphinx's, with its root document beside it: a Python
// package's conf.py module isn't documentation.
std::optional<QString> sphinxConf(const QString& dir) {
  QFile file(QDir(dir).filePath("conf.py"));
  if (!file.open(QIODevice::ReadOnly)) {
    return std::nullopt;
  }
  const QString text = QString::fromUtf8(file.readAll());
  static const QRegularExpression looksLike(R"(^\s*(extensions|project|html_theme|master_doc|root_doc|myst_enable_extensions)\s*=)", QRegularExpression::MultilineOption);
  if (!looksLike.match(text).hasMatch()) {
    return std::nullopt;
  }
  static const QRegularExpression rootDocRe(R"(^\s*(?:root_doc|master_doc)\s*=\s*["']([^"']+)["'])", QRegularExpression::MultilineOption);
  const QRegularExpressionMatch m = rootDocRe.match(text);
  const QString rootDoc = m.hasMatch() ? m.captured(1) : "index";
  for (const char* ext : {".md", ".rst", ".ipynb", ".txt"}) {
    if (QFileInfo::exists(QDir(dir).filePath(rootDoc + ext))) {
      return text;
    }
  }
  return std::nullopt;
}

} // namespace

QList<Project> findSphinxProjects(const QString& root) {
  QStringList dirs;
  const QString realRoot = QFileInfo(root).canonicalFilePath();
  findConfDirs(realRoot, root, 0, {realRoot}, dirs);
  std::sort(dirs.begin(), dirs.end());
  QList<Project> projects;
  for (const QString& sourceDir : dirs) {
    const std::optional<QString> conf = sphinxConf(sourceDir);
    if (!conf) {
      continue;
    }
    Project project;
    project.sourceDir = sourceDir;
    project.dir = relativePosix(root, sourceDir);
    static const QRegularExpression nameRe(R"(^\s*project\s*=\s*(["'])(.+?)\1)", QRegularExpression::MultilineOption);
    const QRegularExpressionMatch m = nameRe.match(*conf);
    project.name = m.hasMatch() ? m.captured(2) : QFileInfo(project.dir.isEmpty() ? root : sourceDir).fileName();
    project.marker = project.dir.isEmpty() ? "conf.py" : project.dir + "/conf.py";
    projects.append(project);
  }
  return projects;
}

QList<SettingsSource> settingsSources(const QString& root, const QString& dir) {
  QStringList dirs = {dir};
  for (QString d = dir; d != root && d.startsWith(root + '/');) {
    d = QFileInfo(d).path();
    dirs.prepend(d);
  }
  QList<SettingsSource> sources;
  for (const QString& d : dirs) {
    for (const QString& name : SETTINGS_FILES) {
      const QString path = QDir(d).filePath(name);
      if (QFileInfo(path).isFile()) {
        sources.append({relativePosix(root, path), readText(path)});
        break;
      }
    }
  }
  return sources;
}

std::variant<Project, QString> chooseProject(const QList<Project>& projects, const QString& root, const std::optional<QString>& wanted) {
  if (projects.isEmpty()) {
    return QStringLiteral("there’s no Sphinx project in %1: a folder with conf.py and a root page").arg(root);
  }
  QStringList lines;
  for (const Project& p : projects) {
    lines.append(QStringLiteral("  %1  (%2)").arg(p.dir.isEmpty() ? "." : p.dir, p.name));
  }
  const QString list = lines.join('\n');
  if (wanted) {
    const QString dir = relativePosix(root, QDir::cleanPath(QDir(root).absoluteFilePath(*wanted)));
    for (const Project& p : projects) {
      if (p.dir == dir) {
        return p;
      }
    }
    return QStringLiteral("there’s no project at %1. The folder has:\n%2").arg(*wanted, list);
  }
  for (const Project& p : projects) {
    if (p.dir.isEmpty()) {
      return p;
    }
  }
  if (projects.size() == 1) {
    return projects.first();
  }
  return QStringLiteral("the folder has several projects: say which with --project.\n%1").arg(list);
}

} // namespace Wysette

#include "SphinxBuild.h"

#include "Common.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>

namespace Wysette {

namespace {

constexpr int BUILD_TIMEOUT_MS = 20 * 60 * 1000;

QProcessEnvironment buildEnv(const QMap<QString, QString>& extra) {
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert("PYTHONUNBUFFERED", "1");
  env.insert("PYTHONDONTWRITEBYTECODE", "1");
  for (auto it = extra.begin(); it != extra.end(); ++it) {
    env.insert(it.key(), it.value());
  }
  return env;
}

bool hasSphinx(const QString& python) {
  QProcess probe;
  probe.setProcessEnvironment(buildEnv({}));
  probe.start(python, {"-c", "import sphinx, myst_parser"});
  return probe.waitForFinished(30000) && probe.exitStatus() == QProcess::NormalExit && probe.exitCode() == 0;
}

QString lastLines(const QString& text, int count) {
  const QStringList lines = text.trimmed().split('\n');
  return lines.mid(qMax(0, lines.size() - count)).join('\n');
}

} // namespace

QString findPython(const std::optional<QString>& given, const QString& root, const Project& project) {
  if (given) {
    const QString python = QFileInfo(*given).absoluteFilePath();
    if (!hasSphinx(python)) {
      throw CliError{QStringLiteral("%1 isn’t a Python with Sphinx and MyST-Parser installed").arg(*given)};
    }
    return python;
  }
  QStringList candidates;
  for (QString d = project.sourceDir;; d = QFileInfo(d).path()) {
    for (const char* name : {".venv", "venv", ".env", "env"}) {
      candidates.append(QDir(d).filePath(QStringLiteral("%1/bin/python").arg(name)));
    }
    if (d == root || !d.startsWith(root) || QFileInfo(d).path() == d) {
      break;
    }
  }
  if (qEnvironmentVariableIsSet("VIRTUAL_ENV")) {
    candidates.append(QDir(qEnvironmentVariable("VIRTUAL_ENV")).filePath("bin/python"));
  }
  for (const char* name : {"python3", "python"}) {
    const QString onPath = QStandardPaths::findExecutable(name);
    if (!onPath.isEmpty()) {
      candidates.append(onPath);
    }
  }
  for (const QString& python : candidates) {
    if (QFileInfo(python).isExecutable() && hasSphinx(python)) {
      return python;
    }
  }
  throw CliError{"there’s no Python with Sphinx and MyST-Parser here: give one with --python"};
}

OnePage buildOnePage(const Project& project, const QString& python, const QMap<QString, QString>& env, bool siteCss) {
  // Kept between runs, apart from the app's: the next build only reads what changed.
  const QString key = QString::fromLatin1(QCryptographicHash::hash(project.sourceDir.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
  const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/wysette-cli/builds/" + key + "/pdf";
  QDir().mkpath(dir);
  const QString resultFile = dir + "/result.json";
  QFile::remove(resultFile);

  const QString driver = dir + "/mysteditor_build.py";
  QFile::remove(driver);
  if (!QFile::copy(":/sphinx/mysteditor_build.py", driver)) {
    throw CliError{QStringLiteral("couldn’t write the build script to %1").arg(dir)};
  }

  QStringList args = {driver, "--srcdir", project.sourceDir, "--outdir", dir + "/html", "--doctreedir", dir + "/doctrees", "--result", resultFile, "--pdf"};
  if (!siteCss) {
    args.append("--no-site-css");
  }
  QProcess sphinx;
  sphinx.setWorkingDirectory(project.sourceDir);
  sphinx.setProcessEnvironment(buildEnv(env));
  sphinx.setProcessChannelMode(QProcess::MergedChannels);
  sphinx.start(python, args);
  if (!sphinx.waitForStarted()) {
    throw CliError{QStringLiteral("couldn’t start %1").arg(python)};
  }
  if (!sphinx.waitForFinished(BUILD_TIMEOUT_MS)) {
    sphinx.kill();
    sphinx.waitForFinished();
    throw CliError{"Sphinx took longer than 20 minutes and was stopped"};
  }
  const QString output = QString::fromUtf8(sphinx.readAll());

  QFile file(resultFile);
  if (!file.open(QIODevice::ReadOnly)) {
    throw CliError{"Sphinx stopped unexpectedly:\n" + lastLines(output, 12)};
  }
  const QJsonObject result = QJsonDocument::fromJson(file.readAll()).object();
  if (!result.value("ok").toBool()) {
    const QString error = result.value("error").toString();
    throw CliError{"The Sphinx build failed:\n" + lastLines(error.isEmpty() ? "Unknown error" : error, 3)};
  }

  OnePage page;
  const QString rootDoc = result.value("root_doc").toString("index");
  page.html = dir + "/html/" + rootDoc + ".html";
  const QJsonObject variables = result.value("variables").toObject();
  for (auto it = variables.begin(); it != variables.end(); ++it) {
    page.variables[it.key()] = it.value().toString();
  }
  page.version = result.value("version").toString();
  page.release = result.value("release").toString();
  for (const QJsonValue& w : result.value("warnings").toArray()) {
    const QJsonObject o = w.toObject();
    page.warnings.append({o.value("source").toString(), o.value("line").toInt(), o.value("level").toString(), o.value("message").toString()});
  }
  return page;
}

} // namespace Wysette

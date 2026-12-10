// wysette-cli: a Sphinx project's PDF, as Wysette's File → Export PDF makes it, for CI.
// Progress goes to stdout, warnings and errors to stderr; exits with 0 for a PDF, 1
// when it failed (or warned, with --fail-on-warning), 2 for a mistake in the options.
// As the app's own --export-pdf (main/cli.ts).
#include "Chrome.h"
#include "Common.h"
#include "Options.h"
#include "PdfExport.h"
#include "Project.h"
#include "Settings.h"
#include "SphinxBuild.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <csignal>
#include <cstdio>
#include <variant>

using namespace Wysette;

namespace {

void say(const QString& text) {
  std::fputs((text + '\n').toUtf8().constData(), stdout);
  std::fflush(stdout);
}

void warn(const QString& text) {
  std::fputs((text + '\n').toUtf8().constData(), stderr);
  std::fflush(stderr);
}

QString fromProject(const Project& project, const QString& path) {
  return project.dir.isEmpty() ? path : project.dir + '/' + path;
}

int run(const CliOptions& opts) {
  const QString folder = QDir::cleanPath(QDir::current().absoluteFilePath(opts.folder));
  if (!QFileInfo(folder).isDir()) {
    warn(QStringLiteral("%1: there’s no folder at %2").arg(COMMAND, folder));
    return 2;
  }
  const std::variant<Project, QString> chosen = chooseProject(findSphinxProjects(folder), folder, opts.project);
  if (const QString* error = std::get_if<QString>(&chosen)) {
    warn(QStringLiteral("%1: %2").arg(COMMAND, *error));
    return 2;
  }
  const Project project = std::get<Project>(chosen);
  say(QStringLiteral("Making a PDF of %1 (%2)").arg(project.name, project.marker));

  // Problems in the settings files, as the app shows them.
  const Settings settings = loadSettings(settingsSources(folder, project.sourceDir));
  for (const SettingsProblem& problem : settings.problems) {
    warn(QStringLiteral("%1: warning: %2").arg(problem.file, problem.message));
  }

  try {
    const QString python = findPython(opts.python, folder, project);
    Chrome chrome(Chrome::find(opts.chrome));
    const auto build = [&] { return buildOnePage(project, python, settings.sphinxEnv, settings.pdf.siteCss); };
    const PdfResult result = makePdf(folder, settings.pdf, project.name, build, chrome, say);
    for (const BuildWarning& w : result.warnings) {
      const QString where = w.source.isEmpty() ? QString() : fromProject(project, w.source) + (w.line > 0 ? QStringLiteral(":%1").arg(w.line) : QString()) + ": ";
      warn(QStringLiteral("%1%2: %3").arg(where, w.level, w.message));
    }
    const QString output = QDir::cleanPath(QDir::current().absoluteFilePath(opts.output.value_or(pdfName(project) + ".pdf")));
    QDir().mkpath(QFileInfo(output).path());
    QFile file(output);
    if (!file.open(QIODevice::WriteOnly) || file.write(result.pdf) != result.pdf.size()) {
      throw CliError{QStringLiteral("couldn’t write %1").arg(output)};
    }
    say(QStringLiteral("Saved %1 page%2 as %3").arg(result.pages).arg(result.pages == 1 ? "" : "s").arg(output));
    const qsizetype count = result.warnings.size() + settings.problems.size();
    if (opts.failOnWarning && count > 0) {
      warn(QStringLiteral("%1: %2 warning%3 (--fail-on-warning)").arg(COMMAND).arg(count).arg(count == 1 ? "" : "s"));
      return 1;
    }
    return 0;
  } catch (const CliError& e) {
    warn(QStringLiteral("%1: %2").arg(COMMAND, e.message));
    return 1;
  }
}

} // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  // A write to Chrome after it has gone is an error to report, not a reason to die.
  std::signal(SIGPIPE, SIG_IGN);
  const ParsedArgs parsed = parseArgs(app.arguments().mid(1));
  if (parsed.help) {
    std::fputs(USAGE, stdout);
    return 0;
  }
  if (!parsed.error.isEmpty()) {
    warn(QStringLiteral("%1: %2\n\n%3").arg(COMMAND, parsed.error, QString::fromUtf8(USAGE)));
    return 2;
  }
  return run(parsed.options);
}

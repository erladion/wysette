#include "Options.h"

#include "Common.h"

namespace Wysette {

const char* const USAGE = R"(Usage: wysette-cli --export-pdf <folder> [options]

Makes a PDF of a Sphinx project, as Wysette's File → Export PDF does. <folder> is
the project's (with its .wysette.toml), or a folder with projects under it, with
--project to say which. Chrome or Chromium (131 or newer) prints it.

Options:
  --project <dir>     the project's folder (with conf.py), relative to <folder>
  --output <file>     where the PDF goes (default: the project's name, here)
  --python <path>     a Python with Sphinx and MyST-Parser installed (default: a
                      virtualenv in or above the project, then python3)
  --chrome <path>     the browser that prints (default: $WYSETTE_CHROME, then
                      Chrome or Chromium on the PATH)
  --fail-on-warning   exit with 1 when the build or the settings warn about anything
  --help              show this
)";

ParsedArgs parseArgs(const QStringList& args) {
  ParsedArgs parsed;
  if (args.isEmpty() || args.contains("--help")) {
    parsed.help = true;
    return parsed;
  }
  const QStringList valued = {"--export-pdf", "--project", "--output", "--python", "--chrome"};
  std::optional<QString> values[5];
  for (int i = 0; i < args.size(); i++) {
    const QString& arg = args[i];
    if (!arg.startsWith("--")) {
      parsed.error = QStringLiteral("unexpected %1: options start with --").arg(arg);
      return parsed;
    }
    const QtSize eq = arg.indexOf('=');
    const QString name = eq < 0 ? arg : arg.left(eq);
    const QtSize which = valued.indexOf(name);
    if (which >= 0) {
      std::optional<QString> value;
      if (eq >= 0) {
        value = arg.mid(eq + 1);
      } else if (i + 1 < args.size() && !args[i + 1].startsWith("--")) {
        value = args[++i];
      }
      if (!value) {
        parsed.error = QStringLiteral("%1 needs a value").arg(name);
        return parsed;
      }
      if (values[which]) {
        parsed.error = QStringLiteral("%1 is given twice").arg(name);
        return parsed;
      }
      values[which] = value;
    } else if (name == "--fail-on-warning" && eq < 0) {
      parsed.options.failOnWarning = true;
    } else {
      parsed.error = QStringLiteral("unknown option %1").arg(name);
      return parsed;
    }
  }
  if (!values[0]) {
    parsed.error = "--export-pdf <folder> says which folder";
    return parsed;
  }
  parsed.options.folder = *values[0];
  parsed.options.project = values[1];
  parsed.options.output = values[2];
  parsed.options.python = values[3];
  parsed.options.chrome = values[4];
  return parsed;
}

} // namespace Wysette

// The command line's options, as the app's --export-pdf takes them (cli-args.ts),
// with --chrome for the browser that prints.
#pragma once

#include <QString>
#include <QStringList>
#include <optional>

namespace Wysette {

struct CliOptions {
  QString folder; // the project's folder, or one with projects under it
  std::optional<QString> project; // which of them, relative to the folder
  std::optional<QString> output; // default: the project's name, in the current folder
  std::optional<QString> python; // a Python with Sphinx and MyST-Parser
  std::optional<QString> chrome; // Chrome or Chromium, 131 or newer
  bool failOnWarning = false;
};

struct ParsedArgs {
  bool help = false;
  QString error; // empty: the options are good
  CliOptions options;
};

extern const char* const USAGE;

// `args` without the program's own name.
ParsedArgs parseArgs(const QStringList& args);

} // namespace Wysette

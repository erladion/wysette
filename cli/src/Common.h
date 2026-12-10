// What the command line's parts share: its errors, and paths as the app treats them.
#pragma once

#include <QString>

namespace Wysette {

// What went wrong, in words for the writer.
struct CliError {
  QString message;
};

inline constexpr char COMMAND[] = "wysette-cli";

// `rel` resolved inside `base`, for reading a file the project refers to: it may not
// climb out with "..", but symlinks are followed wherever they lead.
QString resolveForReading(const QString& base, const QString& rel);

// Whether `path` is `base` or inside it.
bool isInside(const QString& base, const QString& path, bool orSame = false);

// `rel` from `dir`, POSIX style: "docs/x.md", or "" for `dir` itself.
QString relativePosix(const QString& dir, const QString& path);

} // namespace Wysette

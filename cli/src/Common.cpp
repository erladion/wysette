#include "Common.h"

#include <QDir>

namespace Wysette {

bool isInside(const QString& base, const QString& path, bool orSame) {
  if (orSame && path == base) {
    return true;
  }
  return path.startsWith(base.endsWith('/') ? base : base + '/');
}

QString resolveForReading(const QString& base, const QString& rel) {
  const QString root = QDir::cleanPath(QDir(base).absolutePath());
  const QString target = QDir::cleanPath(QDir(root).absoluteFilePath(rel));
  if (!isInside(root, target, true)) {
    throw CliError{QStringLiteral("Path is outside the project: %1").arg(rel)};
  }
  return target;
}

QString relativePosix(const QString& dir, const QString& path) {
  const QString rel = QDir(dir).relativeFilePath(path);
  return rel == "." ? QString() : rel;
}

} // namespace Wysette

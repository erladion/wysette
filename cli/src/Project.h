// The Sphinx projects in a folder, found as the app finds them (main/project.ts).
#pragma once

#include <QList>
#include <QString>
#include <optional>
#include <variant>

namespace Wysette {

struct Project {
  QString name; // conf.py's project, or its folder's name
  QString dir; // relative to the opened folder; "" for the folder itself
  QString sourceDir; // absolute
  QString marker; // "docs/conf.py"
};

// A .wysette.toml that applies to a project.
struct SettingsSource {
  QString file; // relative to the opened folder, for messages
  QString text;
};

QList<Project> findSphinxProjects(const QString& root);

// The settings files that apply to `dir`, from the opened folder down.
QList<SettingsSource> settingsSources(const QString& root, const QString& dir);

// The project to export: the one `wanted` names; else the folder's own; else the
// only one. Otherwise what's wrong.
std::variant<Project, QString> chooseProject(const QList<Project>& projects, const QString& root, const std::optional<QString>& wanted);

} // namespace Wysette

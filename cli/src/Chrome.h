// Headless Chrome, driven over the DevTools protocol on a pair of pipes
// (--remote-debugging-pipe: JSON messages, each ended by a NUL). Linux and macOS.
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QTemporaryDir>
#include <optional>
#include <sys/types.h>

namespace Wysette {

class Chrome {
public:
  // The browser to use: `given`, $WYSETTE_CHROME, or Chrome or Chromium on the PATH.
  static QString find(const std::optional<QString>& given);

  // Starts it; throws if it doesn't answer, or is older than the PDF needs.
  explicit Chrome(const QString& executable);
  ~Chrome();
  Chrome(const Chrome&) = delete;
  Chrome& operator=(const Chrome&) = delete;

  // A command's result; throws with the protocol's error.
  QJsonObject call(const QString& method, const QJsonObject& params = {}, const QString& sessionId = {});

  // The next event of this kind in this session (including ones that came while
  // waiting for a command's result).
  QJsonObject waitForEvent(const QString& method, const QString& sessionId, int timeoutMs);

  QString version() const { return m_version; }

  static constexpr int MinimumMajor = 131; // CSS page margin boxes (headers and footers)

private:
  void send(const QJsonObject& message);
  QJsonObject receive(int timeoutMs);
  void stop();

  pid_t m_pid = -1;
  int m_writeFd = -1;
  int m_readFd = -1;
  int m_nextId = 1;
  QByteArray m_buffer;
  QList<QJsonObject> m_events;
  QTemporaryDir m_profile;
  QString m_version;
};

} // namespace Wysette

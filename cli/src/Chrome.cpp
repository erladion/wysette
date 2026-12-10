#include "Chrome.h"

#include "Common.h"

#include <QDeadlineTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QStringList>
#include <QThread>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace Wysette {

namespace {

constexpr int START_TIMEOUT_MS = 30 * 1000;
// Printing a long manual takes a while.
constexpr int CALL_TIMEOUT_MS = 10 * 60 * 1000;

// A file descriptor of at least 10 that closes on exec: the child's copies at 3 and 4
// are made with dup2, which would keep the flag if a descriptor were already there.
int highFd(int fd) {
  const int high = fcntl(fd, F_DUPFD_CLOEXEC, 10);
  close(fd);
  return high;
}

QString chromeLog(const QTemporaryDir& profile) {
  QFile log(profile.filePath("chrome.log"));
  if (!log.open(QIODevice::ReadOnly)) {
    return {};
  }
  const QStringList lines = QString::fromUtf8(log.readAll()).trimmed().split('\n');
  return lines.mid(qMax(0, lines.size() - 8)).join('\n');
}

} // namespace

QString Chrome::find(const std::optional<QString>& given) {
  const auto usable = [](const QString& path) { return QFileInfo(path).isFile() && QFileInfo(path).isExecutable(); };
  if (given) {
    if (!usable(*given)) {
      throw CliError{QStringLiteral("there’s no browser at %1").arg(*given)};
    }
    return QFileInfo(*given).absoluteFilePath();
  }
  const QString fromEnv = qEnvironmentVariable("WYSETTE_CHROME");
  if (!fromEnv.isEmpty()) {
    if (!usable(fromEnv)) {
      throw CliError{QStringLiteral("there’s no browser at %1 (WYSETTE_CHROME)").arg(fromEnv)};
    }
    return fromEnv;
  }
  for (const char* name : {"google-chrome-stable", "google-chrome", "chromium", "chromium-browser", "chrome", "chrome-headless-shell"}) {
    const QString path = QStandardPaths::findExecutable(name);
    if (!path.isEmpty()) {
      return path;
    }
  }
  for (const char* path : {"/opt/google/chrome/chrome", "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", "/Applications/Chromium.app/Contents/MacOS/Chromium"}) {
    if (usable(path)) {
      return path;
    }
  }
  throw CliError{QStringLiteral("Chrome or Chromium (%1 or newer) prints the PDF, and there isn’t one here: give it with --chrome").arg(MinimumMajor)};
}

Chrome::Chrome(const QString& executable) {
  if (!m_profile.isValid()) {
    throw CliError{"couldn’t make a folder for Chrome’s profile"};
  }
  int toChrome[2];
  int fromChrome[2];
  if (pipe(toChrome) != 0 || pipe(fromChrome) != 0) {
    throw CliError{"couldn’t make pipes to Chrome"};
  }
  const int childRead = highFd(toChrome[0]);
  const int childWrite = highFd(fromChrome[1]);
  m_writeFd = highFd(toChrome[1]);
  m_readFd = highFd(fromChrome[0]);

  QStringList args = {
    executable,
    "--headless",
    "--remote-debugging-pipe",
    "--user-data-dir=" + m_profile.path(),
    "--no-first-run",
    "--no-default-browser-check",
    "--disable-extensions",
    "--disable-background-networking",
    "--disable-component-update",
    "--disable-sync",
    "--hide-scrollbars",
    "--mute-audio",
  };
  // Chrome refuses to run as root (CI containers) with its sandbox.
  if (geteuid() == 0) {
    args.append("--no-sandbox");
  }
  args.append("about:blank");
  std::vector<std::string> storage;
  for (const QString& arg : args) {
    storage.push_back(arg.toStdString());
  }
  std::vector<char*> argv;
  for (std::string& arg : storage) {
    argv.push_back(arg.data());
  }
  argv.push_back(nullptr);
  const std::string log = m_profile.filePath("chrome.log").toStdString();

  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_adddup2(&actions, childRead, 3);
  posix_spawn_file_actions_adddup2(&actions, childWrite, 4);
  posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&actions, 2, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const int spawned = posix_spawn(&m_pid, argv[0], &actions, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  close(childRead);
  close(childWrite);
  if (spawned != 0) {
    m_pid = -1;
    stop();
    throw CliError{QStringLiteral("couldn’t start %1").arg(executable)};
  }

  try {
    const QJsonObject result = [&] {
      const int id = m_nextId++;
      send({{"id", id}, {"method", "Browser.getVersion"}});
      for (;;) {
        const QJsonObject message = receive(START_TIMEOUT_MS);
        if (message.value("id").toInt() == id) {
          return message.value("result").toObject();
        }
      }
    }();
    m_version = result.value("product").toString();
  } catch (const CliError& e) {
    const QString log = chromeLog(m_profile);
    stop();
    throw CliError{QStringLiteral("%1 didn’t start: %2%3").arg(executable, e.message, log.isEmpty() ? QString() : "\n" + log)};
  }
  // "HeadlessChrome/153.0.8010.12", "Chrome/131.0.6778.85"
  const int major = m_version.section('/', 1).section('.', 0, 0).toInt();
  if (major < MinimumMajor) {
    stop();
    throw CliError{QStringLiteral("%1 is %2: the PDF’s headers and footers need Chrome %3 or newer").arg(executable, m_version).arg(MinimumMajor)};
  }
}

Chrome::~Chrome() {
  stop();
}

void Chrome::stop() {
  // With its pipe closed, Chrome closes.
  if (m_writeFd >= 0) {
    close(m_writeFd);
    m_writeFd = -1;
  }
  if (m_pid > 0) {
    const QDeadlineTimer deadline(5000);
    int status = 0;
    while (waitpid(m_pid, &status, WNOHANG) == 0) {
      if (deadline.hasExpired()) {
        kill(m_pid, SIGKILL);
        waitpid(m_pid, &status, 0);
        break;
      }
      QThread::msleep(50);
    }
    m_pid = -1;
  }
  if (m_readFd >= 0) {
    close(m_readFd);
    m_readFd = -1;
  }
}

void Chrome::send(const QJsonObject& message) {
  const QByteArray data = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\0';
  for (qsizetype done = 0; done < data.size();) {
    const ssize_t n = write(m_writeFd, data.constData() + done, size_t(data.size() - done));
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      throw CliError{"Chrome stopped"};
    }
    done += n;
  }
}

QJsonObject Chrome::receive(int timeoutMs) {
  const QDeadlineTimer deadline(timeoutMs);
  for (;;) {
    const qsizetype end = m_buffer.indexOf('\0');
    if (end >= 0) {
      const QByteArray message = m_buffer.left(end);
      m_buffer.remove(0, end + 1);
      return QJsonDocument::fromJson(message).object();
    }
    pollfd fd = {m_readFd, POLLIN, 0};
    const int ready = poll(&fd, 1, int(qMin<qint64>(deadline.remainingTime(), 1000)));
    if (ready < 0 && errno == EINTR) {
      continue;
    }
    if (ready == 0) {
      if (deadline.hasExpired()) {
        throw CliError{"Chrome didn’t answer"};
      }
      continue;
    }
    char chunk[65536];
    const ssize_t n = read(m_readFd, chunk, sizeof chunk);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      const QString log = chromeLog(m_profile);
      throw CliError{"Chrome stopped" + (log.isEmpty() ? QString() : ":\n" + log)};
    }
    m_buffer.append(chunk, n);
  }
}

QJsonObject Chrome::call(const QString& method, const QJsonObject& params, const QString& sessionId) {
  const int id = m_nextId++;
  QJsonObject message = {{"id", id}, {"method", method}, {"params", params}};
  if (!sessionId.isEmpty()) {
    message.insert("sessionId", sessionId);
  }
  send(message);
  for (;;) {
    const QJsonObject reply = receive(CALL_TIMEOUT_MS);
    if (reply.contains("method")) {
      m_events.append(reply);
    } else if (reply.value("id").toInt() == id) {
      if (reply.contains("error")) {
        throw CliError{QStringLiteral("%1: %2").arg(method, reply.value("error").toObject().value("message").toString())};
      }
      return reply.value("result").toObject();
    }
  }
}

QJsonObject Chrome::waitForEvent(const QString& method, const QString& sessionId, int timeoutMs) {
  const auto matches = [&](const QJsonObject& event) { return event.value("method").toString() == method && event.value("sessionId").toString() == sessionId; };
  for (qsizetype i = 0; i < m_events.size(); i++) {
    if (matches(m_events[i])) {
      return m_events.takeAt(i).value("params").toObject();
    }
  }
  const QDeadlineTimer deadline(timeoutMs);
  for (;;) {
    const QJsonObject message = receive(int(qMax<qint64>(1, deadline.remainingTime())));
    if (matches(message)) {
      return message.value("params").toObject();
    }
    if (message.contains("method")) {
      m_events.append(message);
    }
  }
}

} // namespace Wysette

#include "ServiceManager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QtCore/qtcore-config.h>
#if QT_CONFIG(process)  // not on iOS
#include <QProcess>
#endif
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QtConcurrent>

#include "LogManager.h"
#include "SingleInstance.h"

namespace photon {

namespace {

constexpr int kCrashLimit = 5;  // crashes within kCrashWindowSecs: give up
constexpr int kCrashWindowSecs = 300;
constexpr int kRestartDelaySecs = 3;

void log(const QString& message, LogLevel level = PHOTON_INFO) {
  LogManager::instance()->log(QStringLiteral("[ ServiceManager.cpp ] - ") + message, level);
}

// What the service starts: the AppImage when running from one (its mount
// path changes on every start), else this executable.
QString executable() {
  const QString appImage = qEnvironmentVariable("APPIMAGE");
  return appImage.isEmpty() ? QCoreApplication::applicationFilePath() : appImage;
}

// The app's settings file (AppStateManager's format).
QSettings settings() {
  return QSettings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("Photon"),
                   QStringLiteral("Photon"));
}

QString dataDir() {
  return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

// The watchdog's record (Windows): since, restarts, gaveUp.
QString watchdogStatusPath() { return dataDir() + QStringLiteral("/server-status.json"); }

void writeWatchdogStatus(const QJsonObject& status) {
  QDir().mkpath(dataDir());
  QSaveFile f(watchdogStatusPath());
  if (f.open(QIODevice::WriteOnly)) {
    f.write(QJsonDocument(status).toJson(QJsonDocument::Compact));
    f.commit();
  }
}

QJsonObject readWatchdogStatus() {
  QFile f(watchdogStatusPath());
  if (!f.open(QIODevice::ReadOnly)) return {};
  return QJsonDocument::fromJson(f.readAll()).object();
}

#if QT_CONFIG(process)
// Runs a command; false (with its error output) if it fails.
bool run(const QString& program, const QStringList& args, QString* error,
         QString* output = nullptr) {
  QProcess p;
  p.start(program, args);
  if (!p.waitForStarted(5000)) {
    if (error) *error = QStringLiteral("%1 could not be started").arg(program);
    return false;
  }
  if (!p.waitForFinished(30000)) {
    p.kill();
    if (error) *error = QStringLiteral("%1 %2 did not finish").arg(program, args.join(' '));
    return false;
  }
  if (output) *output = QString::fromUtf8(p.readAllStandardOutput());
  if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
    if (error) {
      const QString err = QString::fromUtf8(p.readAllStandardError()).trimmed();
      *error = err.isEmpty() ? QStringLiteral("%1 %2 failed (%3)")
                                   .arg(program, args.join(' '))
                                   .arg(p.exitCode())
                             : err;
    }
    return false;
  }
  return true;
}
#endif

// The newest crash report: when and why.
void readLastCrash(ServiceManager::Status& s) {
  const QFileInfoList reports =
      QDir(dataDir() + QStringLiteral("/crashes"))
          .entryInfoList({QStringLiteral("*.txt")}, QDir::Files, QDir::Time);
  for (const QFileInfo& report : reports) {
    if (report.fileName().startsWith(QStringLiteral("last-crash"))) continue;
    QString reason;
    QFile f(report.absoluteFilePath());
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
      for (int i = 0; i < 4 && !f.atEnd(); ++i) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.startsWith(QStringLiteral("signal=")))
          reason = QStringLiteral("signal ") + line.mid(7);
        else if (line.startsWith(QStringLiteral("exception=")))
          reason = QStringLiteral("exception ") + line.mid(10);
      }
    }
    const QString when = QLocale().toString(report.lastModified(), QStringLiteral("d MMM HH:mm"));
    s.lastCrash = reason.isEmpty() ? when : QStringLiteral("%1 (%2)").arg(when, reason);
    s.lastCrashReport = report.absoluteFilePath();
    return;
  }
}

#if defined(Q_OS_LINUX)
constexpr auto kUnit = "photon.service";

QString unitPath() {
  return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
         QStringLiteral("/systemd/user/photon.service");
}

bool systemctl(QStringList args, QString* error, QString* output = nullptr) {
  args.prepend(QStringLiteral("--user"));
  return run(QStringLiteral("systemctl"), args, error, output);
}

QString unitText() {
  QString exe = executable();
  exe.replace('\\', QStringLiteral("\\\\")).replace('"', QStringLiteral("\\\""));
  return QStringLiteral(
             "# Written by Photon (Settings > Background & startup, or photon "
             "--install-service).\n"
             "[Unit]\n"
             "Description=Photon in the background (tray, remote access)\n"
             "PartOf=graphical-session.target\n"
             "After=graphical-session.target\n"
             "StartLimitIntervalSec=%1\n"
             "StartLimitBurst=%2\n"
             "\n"
             "[Service]\n"
             "ExecStart=\"%3\" --server\n"
             "Restart=on-failure\n"
             "RestartSec=%4\n"
             "\n"
             "[Install]\n"
             "WantedBy=graphical-session.target\n")
      .arg(kCrashWindowSecs)
      .arg(kCrashLimit)
      .arg(exe)
      .arg(kRestartDelaySecs);
}
#elif defined(Q_OS_WIN)
QSettings runKey() {
  return QSettings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                   QSettings::NativeFormat);
}
#endif

}  // namespace

ServiceManager::ServiceManager(bool serverMode, QObject* parent)
    : QObject(parent), m_serverMode(serverMode) {
  refresh();
}

bool ServiceManager::supported() {
// Android defines Q_OS_LINUX too, but has no login services.
#if (defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)) || defined(Q_OS_WIN)
  return true;
#else
  return false;
#endif
}

bool ServiceManager::usesWatchdog() {
#ifdef Q_OS_WIN
  return true;
#else
  return qEnvironmentVariableIntValue("PHOTON_SERVER_WATCHDOG") == 1;
#endif
}

ServiceManager::Status ServiceManager::queryStatus() {
  Status s;
  readLastCrash(s);
#if defined(Q_OS_LINUX)
  QString out;
  if (!systemctl({QStringLiteral("show"), QString::fromLatin1(kUnit), QStringLiteral("--timestamp=unix"),
                  QStringLiteral("-p"),
                  QStringLiteral("UnitFileState,ActiveState,NRestarts,ExecMainStartTimestamp")},
                 &s.error, &out))
    return s;
  QHash<QString, QString> props;
  for (const QString& line : out.split('\n', Qt::SkipEmptyParts)) {
    const int eq = line.indexOf('=');
    if (eq > 0) props.insert(line.left(eq), line.mid(eq + 1).trimmed());
  }
  s.installed = QFileInfo::exists(unitPath()) && props.value("UnitFileState") == QLatin1String("enabled");
  const QString active = props.value("ActiveState");
  s.running = active == QLatin1String("active") || active == QLatin1String("activating") ||
              active == QLatin1String("reloading");
  // Restart=on-failure restarts every crash, so "failed" means it gave up
  // (Result is the last crash's, e.g. core-dump, or start-limit-hit).
  s.gaveUp = active == QLatin1String("failed");
  s.restarts = props.value("NRestarts").toInt();
  const QString started = props.value("ExecMainStartTimestamp");
  if (s.running && started.startsWith('@'))
    s.since = QDateTime::fromSecsSinceEpoch(started.mid(1).toLongLong());
#elif defined(Q_OS_WIN)
  s.installed = runKey().contains(QStringLiteral("Photon"));
  s.running = SingleInstance::send("ping").startsWith("server");
  const QJsonObject w = readWatchdogStatus();
  s.restarts = w.value("restarts").toInt();
  s.gaveUp = !s.running && w.value("gaveUp").toBool();
  if (s.running && w.contains("since"))
    s.since = QDateTime::fromMSecsSinceEpoch(qint64(w.value("since").toDouble()));
#endif
  return s;
}

bool ServiceManager::install(QString* error) {
#if defined(Q_OS_LINUX)
  QDir().mkpath(QFileInfo(unitPath()).absolutePath());
  QSaveFile f(unitPath());
  if (!f.open(QIODevice::WriteOnly) || f.write(unitText().toUtf8()) < 0 || !f.commit()) {
    if (error) *error = QStringLiteral("cannot write %1").arg(unitPath());
    return false;
  }
  if (!systemctl({QStringLiteral("daemon-reload")}, error) ||
      !systemctl({QStringLiteral("enable"), QString::fromLatin1(kUnit)}, error))
    return false;
  log(QStringLiteral("installed %1").arg(unitPath()));
  return start(error);
#elif defined(Q_OS_WIN)
  QString command = QDir::toNativeSeparators(executable());
  runKey().setValue(QStringLiteral("Photon"), QStringLiteral("\"%1\" --server").arg(command));
  log(QStringLiteral("added Photon to the Run key"));
  return start(error);
#else
  if (error) *error = QStringLiteral("not available on this system");
  return false;
#endif
}

bool ServiceManager::remove(QString* error) {
#if defined(Q_OS_LINUX)
  // Disable and delete first: when this process is the service, the stop at
  // the end ends it.
  systemctl({QStringLiteral("disable"), QString::fromLatin1(kUnit)}, nullptr);
  if (QFileInfo::exists(unitPath()) && !QFile::remove(unitPath())) {
    if (error) *error = QStringLiteral("cannot remove %1").arg(unitPath());
    return false;
  }
  systemctl({QStringLiteral("daemon-reload")}, nullptr);
  log(QStringLiteral("removed %1").arg(unitPath()));
  return stop(error);
#elif defined(Q_OS_WIN)
  runKey().remove(QStringLiteral("Photon"));
  log(QStringLiteral("removed Photon from the Run key"));
  return stop(error);
#else
  if (error) *error = QStringLiteral("not available on this system");
  return false;
#endif
}

bool ServiceManager::start(QString* error) {
#if defined(Q_OS_LINUX)
  if (!QFileInfo::exists(unitPath())) {
    if (error) *error = QStringLiteral("the service is not installed");
    return false;
  }
  // After a give-up systemd refuses to start it until the failure is reset.
  systemctl({QStringLiteral("reset-failed"), QString::fromLatin1(kUnit)}, nullptr);
  return systemctl({QStringLiteral("start"), QStringLiteral("--no-block"), QString::fromLatin1(kUnit)},
                   error);
#elif defined(Q_OS_WIN)
  if (SingleInstance::send("ping").startsWith("server")) return true;
  if (!QProcess::startDetached(executable(), {QStringLiteral("--server")})) {
    if (error) *error = QStringLiteral("cannot start %1").arg(executable());
    return false;
  }
  return true;
#else
  if (error) *error = QStringLiteral("not available on this system");
  return false;
#endif
}

bool ServiceManager::stop(QString* error) {
#if defined(Q_OS_LINUX)
  return systemctl({QStringLiteral("stop"), QStringLiteral("--no-block"), QString::fromLatin1(kUnit)},
                   error);
#elif defined(Q_OS_WIN)
  // A clean exit: the watchdog ends with it.
  if (SingleInstance::send("ping").startsWith("server")) SingleInstance::send("quit");
  return true;
#else
  if (error) *error = QStringLiteral("not available on this system");
  return false;
#endif
}

int ServiceManager::runWatchdog(const QStringList& childArguments) {
#if !QT_CONFIG(process)
  Q_UNUSED(childArguments);
  return 1;
#else
  QList<qint64> crashes;
  QJsonObject status{{"restarts", 0}, {"gaveUp", false}};
  log(QStringLiteral("watchdog started (pid %1)").arg(QCoreApplication::applicationPid()));
  for (;;) {
    QProcess child;
    child.setProcessChannelMode(QProcess::ForwardedChannels);
    child.start(QCoreApplication::applicationFilePath(), childArguments);
    if (!child.waitForStarted(10000)) {
      log(QStringLiteral("watchdog: cannot start Photon: %1").arg(child.errorString()), PHOTON_ERROR);
      return 1;
    }
    status["since"] = double(QDateTime::currentMSecsSinceEpoch());
    writeWatchdogStatus(status);
    child.waitForFinished(-1);
    const bool clean = child.exitStatus() == QProcess::NormalExit;
    if (clean && child.exitCode() == 0) {
      log(QStringLiteral("watchdog: Photon quit, stopping"));
      return 0;
    }
    if (clean && child.exitCode() == kRestartExitCode) {
      log(QStringLiteral("watchdog: restart requested"));
      continue;
    }
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    crashes.append(now);
    while (!crashes.isEmpty() && now - crashes.first() > kCrashWindowSecs) crashes.removeFirst();
    status["restarts"] = status.value("restarts").toInt() + 1;
    if (crashes.size() >= kCrashLimit) {
      status["gaveUp"] = true;
      writeWatchdogStatus(status);
      log(QStringLiteral("watchdog: %1 crashes in %2 minutes, giving up")
              .arg(kCrashLimit)
              .arg(kCrashWindowSecs / 60),
          PHOTON_ERROR);
      return 1;
    }
    writeWatchdogStatus(status);
    log(QStringLiteral("watchdog: Photon exited (%1, code %2), restarting in %3 s")
            .arg(clean ? QStringLiteral("normal") : QStringLiteral("crash"))
            .arg(child.exitCode())
            .arg(kRestartDelaySecs),
        PHOTON_WARNING);
    QThread::sleep(kRestartDelaySecs);
  }
#endif
}

QString ServiceManager::describe(const Status& s) {
  QStringList lines;
  lines << QStringLiteral("installed: %1").arg(s.installed ? "yes" : "no")
        << QStringLiteral("running: %1").arg(s.running ? "yes" : "no");
  if (s.since.isValid()) lines << QStringLiteral("since: %1").arg(s.since.toString(Qt::ISODate));
  lines << QStringLiteral("restarts: %1").arg(s.restarts);
  if (s.gaveUp)
    lines << QStringLiteral("gave up: %1 crashes in %2 minutes").arg(kCrashLimit).arg(kCrashWindowSecs / 60);
  if (!s.lastCrash.isEmpty())
    lines << QStringLiteral("last crash: %1 (%2)").arg(s.lastCrash, s.lastCrashReport);
  if (!s.error.isEmpty()) lines << QStringLiteral("error: %1").arg(s.error);
  return lines.join('\n');
}

QString ServiceManager::statusText() const {
  if (!supported()) return QStringLiteral("Not available on this system");
  const Status& s = m_status;
  if (s.running) {
    QStringList parts{QStringLiteral("Running")};
    if (s.since.isValid()) {
      const bool today = s.since.date() == QDate::currentDate();
      parts << QStringLiteral("since ") +
                   QLocale().toString(s.since, today ? QStringLiteral("HH:mm")
                                                     : QStringLiteral("d MMM HH:mm"));
    }
    if (s.restarts > 0)
      parts << (s.restarts == 1 ? QStringLiteral("1 restart")
                                : QStringLiteral("%1 restarts").arg(s.restarts));
    if (!s.installed) parts << QStringLiteral("not started at login");
    return parts.join(QStringLiteral(" · "));
  }
  if (s.gaveUp)
    return QStringLiteral("Stopped after %1 crashes in %2 minutes").arg(kCrashLimit).arg(kCrashWindowSecs / 60);
  if (s.installed) return QStringLiteral("Stopped · starts at the next login");
  return QStringLiteral("Off");
}

void ServiceManager::runAsync(std::function<bool(QString*)> op) {
  if (m_busy) return;
  m_busy = true;
  emit busyChanged();
  auto* watcher = new QFutureWatcher<std::pair<QString, Status>>(this);
  connect(watcher, &QFutureWatcher<std::pair<QString, Status>>::finished, this, [this, watcher]() {
    const auto [error, status] = watcher->result();
    watcher->deleteLater();
    m_status = status;
    m_error = error;
    if (!error.isEmpty()) log(error, PHOTON_WARNING);
    m_busy = false;
    emit busyChanged();
    emit statusChanged();
  });
  watcher->setFuture(QtConcurrent::run([op]() {
    QString error;
    if (op) op(&error);
    // systemctl --no-block returns before the job ran.
    if (op) QThread::msleep(400);
    return std::make_pair(error, queryStatus());
  }));
}

void ServiceManager::refresh() { runAsync(nullptr); }

void ServiceManager::setStartAtLogin(bool enabled) {
  runAsync([enabled](QString* error) { return enabled ? install(error) : remove(error); });
}

void ServiceManager::startService() {
  runAsync([](QString* error) { return start(error); });
}

void ServiceManager::stopService() {
#ifndef Q_OS_LINUX
  // Windows: this process is the service; quitting ends the watchdog too.
  if (m_serverMode) {
    QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection);
    return;
  }
#endif
  runAsync([](QString* error) { return stop(error); });
}

void ServiceManager::restartService() {
  // Coming back from a restart asked for here: open the window again.
  settings().setValue(QStringLiteral("server/reopenWindow"), true);
#if defined(Q_OS_LINUX)
  runAsync([](QString* error) {
    return systemctl({QStringLiteral("restart"), QStringLiteral("--no-block"), QString::fromLatin1(kUnit)},
                     error);
  });
#else
  if (m_serverMode) {
    QMetaObject::invokeMethod(qApp, [] { QCoreApplication::exit(kRestartExitCode); },
                              Qt::QueuedConnection);
    return;
  }
  runAsync([](QString* error) { return start(error); });
#endif
}

}  // namespace photon

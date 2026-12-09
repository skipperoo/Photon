#pragma once

#include <QDateTime>
#include <functional>
#include <QObject>
#include <QString>

namespace photon {

// "Start Photon at login": a systemd user service on Linux (it also restarts
// Photon after a crash), the per-user Run key on Windows (the watchdog in
// `photon --server` restarts it there). The command-line flags and the
// Settings section both call the static operations below.
class ServiceManager : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool supported READ supported CONSTANT)
  Q_PROPERTY(bool serverMode READ serverMode CONSTANT)
  Q_PROPERTY(bool installed READ installed NOTIFY statusChanged)
  Q_PROPERTY(bool running READ running NOTIFY statusChanged)
  Q_PROPERTY(bool gaveUp READ gaveUp NOTIFY statusChanged)
  Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
  Q_PROPERTY(QString lastCrash READ lastCrash NOTIFY statusChanged)
  Q_PROPERTY(QString lastCrashReport READ lastCrashReport NOTIFY statusChanged)
  Q_PROPERTY(QString error READ error NOTIFY statusChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

 public:
  struct Status {
    bool installed = false;
    bool running = false;
    bool gaveUp = false;
    QDateTime since;  // when the running Photon started
    int restarts = 0;  // crashes restarted since it was last started by hand
    QString lastCrash;  // "8 Dec 14:03 (signal 11)", or empty
    QString lastCrashReport;  // its report file
    QString error;
  };

  ServiceManager(bool serverMode, QObject* parent = nullptr);

  static bool supported();
  static Status queryStatus();
  // Each returns false and sets `error` on failure. install() also starts it.
  static bool install(QString* error);
  static bool remove(QString* error);
  static bool start(QString* error);
  static bool stop(QString* error);
  // Exit code of a Photon that asks the watchdog to start it again at once.
  static constexpr int kRestartExitCode = 75;
  // The Windows supervisor: runs `photon --server` as a child and restarts it
  // after a crash (5 in 5 minutes at most). Returns the exit code.
  static int runWatchdog(const QStringList& childArguments);
  // Whether `photon --server` supervises itself (Windows; PHOTON_SERVER_WATCHDOG=1
  // elsewhere, for testing) instead of relying on systemd.
  static bool usesWatchdog();
  // One line per field, for --service-status.
  static QString describe(const Status& status);

  bool serverMode() const { return m_serverMode; }
  bool installed() const { return m_status.installed; }
  bool running() const { return m_status.running; }
  bool gaveUp() const { return m_status.gaveUp; }
  QString statusText() const;
  QString lastCrash() const { return m_status.lastCrash; }
  QString lastCrashReport() const { return m_status.lastCrashReport; }
  QString error() const { return m_error; }
  bool busy() const { return m_busy; }

  Q_INVOKABLE void refresh();
  Q_INVOKABLE void setStartAtLogin(bool enabled);
  Q_INVOKABLE void startService();
  Q_INVOKABLE void stopService();
  Q_INVOKABLE void restartService();

 signals:
  void statusChanged();
  void busyChanged();

 private:
  // Runs `op` on a worker thread, then refreshes the status.
  void runAsync(std::function<bool(QString*)> op);

  bool m_serverMode = false;
  Status m_status;
  QString m_error;
  bool m_busy = false;
};

}  // namespace photon

#pragma once

#include <QByteArray>
#include <QObject>
#include <QUrl>

class QLocalServer;

namespace photon {

// One Photon per user: the first process listens on a local socket; a later
// launch hands over to it ("show") and exits. Also how the service controls
// read the running instance (ping, quit).
class SingleInstance : public QObject {
  Q_OBJECT

 public:
  explicit SingleInstance(QObject* parent = nullptr);

  // Sends `command` to the running Photon; its one-line reply, or a null
  // QByteArray when no Photon answered within `timeoutMs`.
  static QByteArray send(const QByteArray& command, int timeoutMs = 1000);
  // Starts answering; false if another Photon already listens.
  bool listen();
  // What a "ping" answers with ("server" for photon --server, else "app").
  void setRole(const QByteArray& role) { m_role = role; }

 signals:
  void showRequested();
  void quitRequested();
  // "open <url>": a photon:// link a later launch was started with.
  void openRequested(const QUrl& url);

 private:
  static QString serverName();
  void onConnection();

  QLocalServer* m_server = nullptr;
  QByteArray m_role = "app";
};

}  // namespace photon

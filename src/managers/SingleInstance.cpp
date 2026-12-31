#include "SingleInstance.h"

#include <QCoreApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStandardPaths>

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

#include "LogManager.h"

namespace photon {

SingleInstance::SingleInstance(QObject* parent) : QObject(parent) {}

QString SingleInstance::serverName() {
#ifdef Q_OS_WIN
  return QStringLiteral("photon-") + qEnvironmentVariable("USERNAME");
#else
  // Per user: the runtime directory, or a uid-named socket in /tmp.
  const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
  return runtime.isEmpty() ? QStringLiteral("photon-%1").arg(getuid())
                           : runtime + QStringLiteral("/photon.sock");
#endif
}

QByteArray SingleInstance::send(const QByteArray& command, int timeoutMs) {
  QLocalSocket socket;
  socket.connectToServer(serverName());
  if (!socket.waitForConnected(timeoutMs)) return QByteArray();
  socket.write(command + '\n');
  if (!socket.waitForBytesWritten(timeoutMs)) return QByteArray();
  while (!socket.canReadLine()) {
    if (!socket.waitForReadyRead(timeoutMs)) return QByteArray();
  }
  return socket.readLine().trimmed();
}

bool SingleInstance::listen() {
  if (!send("ping", 300).isNull()) return false;
  // Nobody answered: a socket file left by a crashed Photon is stale.
  QLocalServer::removeServer(serverName());
  m_server = new QLocalServer(this);
  m_server->setSocketOptions(QLocalServer::UserAccessOption);
  if (!m_server->listen(serverName())) {
    LogManager::instance()->log(
        QStringLiteral("[ SingleInstance.cpp ] - cannot listen on %1: %2")
            .arg(serverName(), m_server->errorString()),
        PHOTON_WARNING);
    return true;  // run anyway, without the hand-over
  }
  connect(m_server, &QLocalServer::newConnection, this, &SingleInstance::onConnection);
  return true;
}

void SingleInstance::onConnection() {
  while (QLocalSocket* socket = m_server->nextPendingConnection()) {
    connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
    connect(socket, &QLocalSocket::readyRead, this, [this, socket]() {
      if (!socket->canReadLine()) return;
      const QByteArray command = socket->readLine().trimmed();
      QByteArray reply = "ok";
      if (command == "show") {
        emit showRequested();
      } else if (command == "quit") {
        emit quitRequested();
      } else if (command.startsWith("open ")) {
        emit openRequested(QUrl(QString::fromUtf8(command.mid(5))));
      } else if (command == "ping") {
        reply = m_role + ' ' + QByteArray::number(QCoreApplication::applicationPid());
      } else {
        reply = "unknown";
      }
      socket->write(reply + '\n');
      socket->flush();
      socket->disconnectFromServer();
    });
  }
}

}  // namespace photon

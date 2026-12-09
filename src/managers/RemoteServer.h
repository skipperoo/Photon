#pragma once

#include <QByteArray>
#include <QCache>
#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QSslCertificate>
#include <QSslKey>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <memory>

class QJsonObject;
class QPointingDevice;
class QUrlQuery;
class QSslSocket;
class QTcpServer;
class QWebSocket;
class QWebSocketServer;
class RemoteSession;
namespace photon::video {
class StreamEncoder;
}

// Remote mode: serves Photon's UI to a browser over HTTPS on one port.
// - GET /: the client page (a canvas that shows the streamed UI and sends
//   input back); GET /photon-remote-ca.crt: the certificate authority to
//   install on the device; plain HTTP is redirected to HTTPS.
// - GET /exports/{list,thumb,file}?t=<session token>: the open folder's
//   Export folder, read-only (files directly inside it, image and video
//   types only), for the page's Exports view; /exports/zip?name=…&name=…
//   downloads several as one .zip.
// - POST /upload?t=<token>&name=<file>: a photo (a type the Library opens)
//   into the open folder, never elsewhere; names are sanitized and never
//   overwrite (" (2)").
// - A WebSocket on the same port: login (password, then a session token for
//   reconnects), frames, input (pointer, wheel, keys, resize). Frames are an
//   H.264 stream when the client can decode it (WebCodecs) and the build has
//   FFmpeg: two in flight, then a sharp JPEG still once the screen settles;
//   otherwise JPEG, newest wins (the next once the client drew the previous).
// Local network only (IPv4); reach it from outside through a VPN, never by
// exposing the port. One client at a time (a new login takes over). The UI runs in
// RemoteSession while a client is connected and for a grace period after it
// drops, so a device waking from sleep resumes where it was.
class RemoteServer : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY stateChanged)
  Q_PROPERTY(bool running READ running NOTIFY stateChanged)
  Q_PROPERTY(int port READ port WRITE setPort NOTIFY stateChanged)
  Q_PROPERTY(bool hasPassword READ hasPassword NOTIFY stateChanged)
  Q_PROPERTY(QStringList addresses READ addresses NOTIFY stateChanged)
  Q_PROPERTY(bool clientConnected READ clientConnected NOTIFY clientChanged)
  Q_PROPERTY(QString clientAddress READ clientAddress NOTIFY clientChanged)
  Q_PROPERTY(QString error READ error NOTIFY stateChanged)

 public:
  RemoteServer(RemoteSession* session, const QString& certificateDir,
               QObject* parent = nullptr);
  ~RemoteServer() override;

  bool enabled() const { return m_enabled; }
  void setEnabled(bool on);
  bool running() const { return m_server != nullptr; }
  int port() const { return m_port; }
  void setPort(int port);
  bool hasPassword() const { return !m_passwordHash.isEmpty(); }
  // https://<address>:<port> for each local address.
  QStringList addresses() const;
  bool clientConnected() const { return m_client != nullptr; }
  QString clientAddress() const;
  QString error() const { return m_error; }

  // At least kMinPasswordLength characters; signs out every device.
  Q_INVOKABLE bool setPassword(const QString& password);
  // Disconnects the client and gives the UI back to the desktop.
  Q_INVOKABLE void endSession();

  static constexpr int kDefaultPort = 8443;
  static constexpr int kMinPasswordLength = 8;
  static constexpr int kPbkdf2Iterations = 210000;
  static constexpr qint64 kMaxUploadBytes = 4LL * 1024 * 1024 * 1024;

  // An uploaded file's name made safe: a plain file name (no path, control
  // or reserved characters, no leading dot, not a reserved Windows name) with
  // an extension Photon opens; "" when it is not one.
  static QString sanitizeUploadName(const QString& name);
  // The file types uploads accept (the Library's).
  static QStringList uploadExtensions();

 signals:
  void stateChanged();
  void clientChanged();
  // The pen's pressure (0..1) for the next pointer event; 1 when not pressing.
  void penPressure(qreal pressure);

 private:
  void start();
  void stop();
  void onNewConnection();
  void onEncryptedRequest(QSslSocket* socket);
  void onWebSocket();
  void onMessage(const QString& message);
  void onBinaryMessage(const QByteArray& message);
  void handleHello(QWebSocket* socket, const QJsonObject& msg);
  // After a valid token or password: a session (token "" = a new one), the
  // remote UI, and the first frame.
  void finishLogin(QWebSocket* socket, const QJsonObject& msg,
                   QByteArray token);
  void denyLogin(QWebSocket* socket, const QString& reason);
  // Drops failures older than the window and expired session tokens.
  void pruneLoginState();
  void handleInput(const QJsonObject& msg);
  void dropClient(const QString& reason);
  void onFrame(const QImage& frame, qint64 renderMs);
  void encodeNext();
  void sendHttp(QSslSocket* socket, int status, const QByteArray& type,
                const QByteArray& body, const QByteArray& extraHeaders = {});
  // POST /upload?t=…&name=…: one photo into the open folder (the body is
  // streamed to a hidden temporary file there, then renamed).
  void beginUpload(QSslSocket* socket, const QUrlQuery& query,
                   const QByteArray& contentLength);
  void serveExports(QSslSocket* socket, const QByteArray& path,
                    const QUrlQuery& query, const QByteArray& range);
  // downloadName: the name the browser saves it as ("" = the file's name).
  void sendFile(QSslSocket* socket, const QString& path,
                const QByteArray& range, bool download,
                const QString& downloadName = QString());
  bool validToken(const QByteArray& token) const;
  // <open folder>/Export, or "" when no folder is open.
  QString exportDir() const;
  // The path of an exported file by name, or "" when it is not one.
  QString exportFile(const QString& name) const;
  bool throttled(const QString& address) const;
  void noteFailure(const QString& address);
  void loadSettings();
  void saveSettings() const;

  RemoteSession* m_session = nullptr;
  QString m_certificateDir;
  bool m_enabled = false;
  int m_port = kDefaultPort;
  QByteArray m_passwordHash, m_passwordSalt;
  QString m_error;

  QTcpServer* m_server = nullptr;
  QWebSocketServer* m_ws = nullptr;
  QList<QSslCertificate> m_certificates;
  QSslKey m_key;
  QByteArray m_caPem;
  // The client page, with its version (a hash of its content) filled in; a
  // page that reconnects with another version reloads itself (home-screen
  // web apps keep running an old page across Photon updates).
  QByteArray m_page;
  QString m_pageVersion;
  // The home-screen icon (iOS): 180×180, opaque (iOS masks the corners).
  QByteArray m_touchIcon;

  QPointer<QWebSocket> m_client;
  QHash<QByteArray, QDateTime> m_tokens;  // session token -> expiry
  QHash<QString, QList<QDateTime>> m_failures;  // per address, recent
  QList<QDateTime> m_globalFailures;             // all addresses, recent
  int m_pendingLogins = 0;  // password checks queued or running
  QThreadPool m_hasher;     // PBKDF2 off the UI thread
  QTimer m_graceTimer;

  // Frames: the newest rendered frame waits until the client acknowledged
  // the previous one and the encoder is free.
  QImage m_pendingFrame;
  qint64 m_pendingRenderMs = 0;
  int m_inFlight = 0;  // frames sent, not yet drawn by the client
  bool m_encoding = false;
  quint64 m_frameId = 0;

  // H.264 stream (when the client can decode it): two frames in flight, a
  // keyframe only when needed, and a sharp JPEG still once the screen has
  // settled (H.264 at streaming rates is soft and 4:2:0).
  bool m_videoMode = false;
  bool m_needKeyframe = true;
  QString m_videoCodec;  // announced to the client
  std::shared_ptr<photon::video::StreamEncoder> m_video;
  QTimer m_settleTimer;
  QImage m_lastFrame;
  qint64 m_lastFrameRenderMs = 0;
  qint64 m_lastFrameSeq = 0;
  bool m_stillPending = false;
  QThreadPool m_encoder;
  // Exports view thumbnails (JPEG), by path + modification time.
  QCache<QString, QByteArray> m_thumbnails{64 * 1024 * 1024};
  QThreadPool m_thumbnailer;

  // Remote pointer input arrives from this device (a mouse), not from the
  // computer's default pointing device (often a touchpad, which Qt Quick
  // does not drag-flick with).
  QPointingDevice* m_mouse = nullptr;

  qint64 m_lastInputSeq = 0;
  qint64 m_pendingSeq = 0;
  Qt::MouseButtons m_buttons;
};

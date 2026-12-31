#include "PresetInstaller.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>

#include "LogManager.h"
#include "PresetManager.h"

#ifndef PHOTON_PRESETS_SITE
#define PHOTON_PRESETS_SITE "https://photon.rblabs.net"
#endif

namespace photon {

namespace {
void log(const QString& msg, LogLevel level = PHOTON_INFO) {
  LogManager::instance()->log(QStringLiteral("[ PresetInstaller.cpp ] - ") + msg, level);
}
constexpr qint64 kMaxReply = PresetManager::kMaxPresetBytes + 64 * 1024;
}  // namespace

PresetInstaller::PresetInstaller(PresetManager* presets, QObject* parent)
    : QObject(parent), m_presets(presets), m_net(new QNetworkAccessManager(this)) {
  // PHOTON_PRESETS_SITE in the environment: a test server.
  const QString env = qEnvironmentVariable("PHOTON_PRESETS_SITE");
  m_site = (env.isEmpty() ? QStringLiteral(PHOTON_PRESETS_SITE) : env);
  while (m_site.endsWith(QLatin1Char('/'))) m_site.chop(1);
}

QString PresetInstaller::presetId(const QUrl& url) {
  static const QRegularExpression id(QStringLiteral("^[a-z2-7]{10}$"));
  if (url.scheme() != QLatin1String("photon") || url.host() != QLatin1String("preset")) return QString();
  const QString path = url.path().mid(1);  // "/<id>"
  return id.match(path).hasMatch() ? path : QString();
}

QNetworkReply* PresetInstaller::get(const QString& path) {
  QNetworkRequest request(QUrl(m_site + path));
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
  request.setTransferTimeout(15000);
  return m_net->get(request);
}

QByteArray PresetInstaller::body(QNetworkReply* reply) {
  if (reply->error() != QNetworkReply::NoError) return QByteArray();
  const QByteArray data = reply->read(kMaxReply + 1);
  return data.size() > kMaxReply ? QByteArray() : data;
}

void PresetInstaller::handleUrl(const QUrl& url) {
  const QString id = presetId(url);
  if (id.isEmpty()) {
    log(QString("not a preset address: %1").arg(url.toString()), PHOTON_WARNING);
    emit failed(QStringLiteral("Photon can't open this link."));
    return;
  }
  log(QString("preset %1 from %2").arg(id, m_site));
  QNetworkReply* reply = get(QStringLiteral("/api/presets/") + id);
  connect(reply, &QNetworkReply::finished, this, [this, reply, id]() {
    reply->deleteLater();
    const QJsonObject answer = QJsonDocument::fromJson(body(reply)).object();
    const QJsonObject preset = answer.value(QStringLiteral("preset")).toObject();
    const QString name = preset.value(QStringLiteral("name")).toString().trimmed();
    if (name.isEmpty()) {
      log(QString("preset %1: %2").arg(id, reply->errorString()), PHOTON_WARNING);
      emit failed(reply->error() == QNetworkReply::ContentNotFoundError
                      ? QStringLiteral("This preset is no longer on the presets site.")
                      : QStringLiteral("The presets site can't be reached. Check the connection and try again."));
      return;
    }
    m_id = id;
    m_name = name;
    emit offered(name, preset.value(QStringLiteral("author")).toString(),
                 preset.value(QStringLiteral("description")).toString(),
                 int(answer.value(QStringLiteral("settings")).toObject().size()));
  });
}

void PresetInstaller::install() {
  if (m_id.isEmpty()) return;
  const QString id = m_id, name = m_name;
  m_id.clear();
  QNetworkReply* reply = get(QStringLiteral("/api/presets/%1/preset.json").arg(id));
  connect(reply, &QNetworkReply::finished, this, [this, reply, id, name]() {
    reply->deleteLater();
    const QString saved = m_presets->importCommunityPreset(body(reply), name);
    if (saved.isEmpty()) {
      log(QString("preset %1 not installed: %2").arg(id, reply->errorString()), PHOTON_WARNING);
      emit failed(QStringLiteral("%1 could not be installed. Try again from the presets site.").arg(name));
      return;
    }
    emit installed(saved);
  });
}

void PresetInstaller::dismiss() { m_id.clear(); }

}  // namespace photon

#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class PresetManager;

namespace photon {

// photon://preset/<id> from the community presets site: reads the preset's
// name and author from the site (PHOTON_PRESETS_SITE), offers it, and on
// install saves it in the "Community" preset folder. Only that site is asked.
class PresetInstaller : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString site READ site CONSTANT)

 public:
  PresetInstaller(PresetManager* presets, QObject* parent = nullptr);

  // The preset id in a photon://preset/<id> address; "" when it is not one.
  static QString presetId(const QUrl& url);
  QString site() const { return m_site; }

  // The installer for the offered preset (one at a time).
  Q_INVOKABLE void install();
  Q_INVOKABLE void dismiss();

 public slots:
  // QDesktopServices URL handler (Android, iOS), a second launch's argument
  // (desktop).
  void handleUrl(const QUrl& url);

 signals:
  void offered(const QString& name, const QString& author, const QString& description, int settingCount);
  void installed(const QString& name);
  void failed(const QString& message);

 private:
  QNetworkReply* get(const QString& path);
  // The reply's body when it came from the site and is small; else empty.
  static QByteArray body(QNetworkReply* reply);

  PresetManager* m_presets;
  QNetworkAccessManager* m_net;
  QString m_site;
  QString m_id, m_name;
};

}  // namespace photon

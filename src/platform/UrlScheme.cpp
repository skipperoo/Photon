#include "UrlScheme.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>

#include "../managers/LogManager.h"

namespace photon::urlscheme {

void registerHandler() {
#if defined(Q_OS_WIN)
  const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
  const QString command = QStringLiteral("\"%1\" \"%2\"").arg(exe, QStringLiteral("%1"));
  QSettings key(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\photon"), QSettings::NativeFormat);
  if (key.value(QStringLiteral("shell/open/command/Default")).toString() == command) return;
  key.setValue(QStringLiteral("Default"), QStringLiteral("URL:Photon"));
  key.setValue(QStringLiteral("URL Protocol"), QString());
  key.setValue(QStringLiteral("shell/open/command/Default"), command);
  LogManager::instance()->log(QStringLiteral("[ UrlScheme.cpp ] - photon:// opens %1").arg(exe));
#elif defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
  const QString appImage = qEnvironmentVariable("APPIMAGE");
  if (appImage.isEmpty()) return;  // a packaged install: Photon.desktop declares it
  const QString dir = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
  const QString file = dir + QStringLiteral("/photon-url-handler.desktop");
  const QByteArray entry = QStringLiteral(
                               "[Desktop Entry]\nType=Application\nName=Photon\nNoDisplay=true\n"
                               "Exec=\"%1\" %u\nMimeType=x-scheme-handler/photon;\n")
                               .arg(appImage)
                               .toUtf8();
  QFile current(file);
  if (current.open(QIODevice::ReadOnly) && current.readAll() == entry) return;
  current.close();
  QDir().mkpath(dir);
  QFile out(file);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(entry) != entry.size()) {
    LogManager::instance()->log(QStringLiteral("[ UrlScheme.cpp ] - Could not write %1").arg(file), PHOTON_WARNING);
    return;
  }
  out.close();
  QProcess::startDetached(QStringLiteral("xdg-mime"),
                          {QStringLiteral("default"), QStringLiteral("photon-url-handler.desktop"),
                           QStringLiteral("x-scheme-handler/photon")});
  LogManager::instance()->log(QStringLiteral("[ UrlScheme.cpp ] - photon:// opens %1").arg(appImage));
#endif
}

}  // namespace photon::urlscheme

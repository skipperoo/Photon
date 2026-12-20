#include "AppIcon.h"

#include <QtGlobal>  // Q_OS_*

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>

#include "../managers/LogManager.h"
#endif

// iOS: IosAppIcon.mm.
#ifndef Q_OS_IOS
namespace photon::appicon {

#ifdef Q_OS_ANDROID
bool supported() { return true; }

QString current() {
  QJniObject context = QNativeInterface::QAndroidApplication::context();
  QJniObject id = QJniObject::callStaticObjectMethod(
      "net/rblabs/photon/AppIcons", "current",
      "(Landroid/content/Context;)Ljava/lang/String;", context.object());
  QJniEnvironment().checkAndClearExceptions();
  return id.isValid() ? id.toString() : QStringLiteral("dark-p");
}

void set(const QString& id, std::function<void(bool)> done) {
  QJniObject context = QNativeInterface::QAndroidApplication::context();
  const bool ok = QJniObject::callStaticMethod<jboolean>(
      "net/rblabs/photon/AppIcons", "set", "(Landroid/content/Context;Ljava/lang/String;)Z",
      context.object(), QJniObject::fromString(id).object<jstring>());
  if (QJniEnvironment().checkAndClearExceptions() || !ok) {
    LogManager::instance()->log(QStringLiteral("[ AppIcon.cpp ] - could not set the icon %1").arg(id),
                                PHOTON_ERROR);
    done(false);
    return;
  }
  LogManager::instance()->log(QStringLiteral("[ AppIcon.cpp ] - icon set to %1").arg(id), PHOTON_INFO);
  done(true);
}
#else
bool supported() { return false; }
QString current() { return QStringLiteral("dark-p"); }
void set(const QString&, std::function<void(bool)> done) { done(false); }
#endif

}  // namespace photon::appicon
#endif

#include "Motion.h"

#include <QtGlobal>  // Q_OS_*

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#endif

// iOS: IosMotion.mm.
#ifndef Q_OS_IOS
namespace photon::motion {

bool reduced() {
#ifdef Q_OS_ANDROID
  QJniObject context = QNativeInterface::QAndroidApplication::context();
  QJniObject resolver =
      context.callObjectMethod("getContentResolver", "()Landroid/content/ContentResolver;");
  if (!resolver.isValid()) return false;
  const jfloat scale = QJniObject::callStaticMethod<jfloat>(
      "android/provider/Settings$Global", "getFloat", "(Landroid/content/ContentResolver;Ljava/lang/String;F)F",
      resolver.object(), QJniObject::fromString("animator_duration_scale").object<jstring>(), jfloat(1));
  QJniEnvironment().checkAndClearExceptions();
  return scale == 0;
#else
  return false;
#endif
}

}  // namespace photon::motion
#endif

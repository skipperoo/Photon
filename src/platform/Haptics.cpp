#include "Haptics.h"

#include <QtGlobal>  // Q_OS_*

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#endif

// iOS: IosHaptics.mm.
#ifndef Q_OS_IOS
namespace photon::haptics {

#ifdef Q_OS_ANDROID
static void perform(jint constant) {
  QNativeInterface::QAndroidApplication::runOnAndroidMainThread([constant]() {
    QJniObject activity = QNativeInterface::QAndroidApplication::context();
    QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
    if (!window.isValid()) return;
    QJniObject view = window.callObjectMethod("getDecorView", "()Landroid/view/View;");
    if (view.isValid()) view.callMethod<jboolean>("performHapticFeedback", "(I)Z", constant);
    QJniEnvironment().checkAndClearExceptions();
  });
}
#endif

void tick() {
#ifdef Q_OS_ANDROID
  perform(4);  // HapticFeedbackConstants.CLOCK_TICK
#endif
}

void detent() {
#ifdef Q_OS_ANDROID
  perform(1);  // HapticFeedbackConstants.VIRTUAL_KEY
#endif
}

}  // namespace photon::haptics
#endif

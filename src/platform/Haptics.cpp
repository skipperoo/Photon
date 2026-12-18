#include "Haptics.h"

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace photon::haptics {

void tick() {
#ifdef Q_OS_ANDROID
  QNativeInterface::QAndroidApplication::runOnAndroidMainThread([]() {
    QJniObject activity = QNativeInterface::QAndroidApplication::context();
    QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
    if (!window.isValid()) return;
    QJniObject view = window.callObjectMethod("getDecorView", "()Landroid/view/View;");
    // HapticFeedbackConstants.CLOCK_TICK
    if (view.isValid()) view.callMethod<jboolean>("performHapticFeedback", "(I)Z", jint(4));
    QJniEnvironment().checkAndClearExceptions();
  });
#endif
}

}  // namespace photon::haptics

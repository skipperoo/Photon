#include "Background.h"

#include <QtGlobal>  // Q_OS_*

// iOS: IosBackground.mm.
#ifndef Q_OS_IOS
namespace photon::background {

bool gpuAllowed() { return true; }
void setForeground(bool) {}

struct Activity::Impl {};
Activity::Activity(const QString&, std::function<double()>, std::function<void()>) {}
Activity::~Activity() = default;

}  // namespace photon::background
#endif

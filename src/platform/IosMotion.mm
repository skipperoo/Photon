#include "Motion.h"

#import <UIKit/UIKit.h>

namespace photon::motion {

bool reduced() { return UIAccessibilityIsReduceMotionEnabled(); }

}  // namespace photon::motion

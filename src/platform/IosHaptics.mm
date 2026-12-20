#include "Haptics.h"

#import <UIKit/UIKit.h>

namespace photon::haptics {

// Kept alive and prepared so the next feedback comes without delay. The QML
// callers run on the main thread, as UIKit requires.
static UISelectionFeedbackGenerator* selection() {
  static UISelectionFeedbackGenerator* g = [[UISelectionFeedbackGenerator alloc] init];
  return g;
}
static UIImpactFeedbackGenerator* impact() {
  static UIImpactFeedbackGenerator* g =
      [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleRigid];
  return g;
}

void tick() {
  [selection() selectionChanged];
  [selection() prepare];
}

void detent() {
  [impact() impactOccurred];
  [impact() prepare];
}

}  // namespace photon::haptics

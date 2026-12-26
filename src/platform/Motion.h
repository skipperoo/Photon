#pragma once

namespace photon::motion {

// The system asks for less motion: iOS Reduce Motion (IosMotion.mm), Android
// with animations off (animator duration scale 0, which "Remove animations"
// sets). False elsewhere. The UI then switches its transitions off.
bool reduced();

}  // namespace photon::motion

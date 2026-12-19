#pragma once

namespace photon::haptics {

// A light tick (the ruler passing a mark) and a firmer bump (the ruler
// landing on its default). Android: CLOCK_TICK / VIRTUAL_KEY feedback, which
// follow the system's touch-feedback setting. iOS: the selection and rigid
// impact generators (IosHaptics.mm). Nothing elsewhere.
void tick();
void detent();

}  // namespace photon::haptics

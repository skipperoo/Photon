#pragma once

namespace photon::haptics {

// A light tick (the ruler crossing a mark): Android's CLOCK_TICK feedback,
// which follows the system's touch-feedback setting. Nothing elsewhere.
void tick();

}  // namespace photon::haptics

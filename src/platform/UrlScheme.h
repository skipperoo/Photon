#pragma once

// photon:// links (community presets) open Photon. Windows: the per-user
// registry; Linux AppImage: a hidden .desktop handler in the user's
// applications (packaged installs declare it in Photon.desktop). Android and
// iOS declare the scheme in their manifest / Info.plist. Writes only when the
// registration is missing or points at another copy of Photon.
namespace photon::urlscheme {
void registerHandler();
}

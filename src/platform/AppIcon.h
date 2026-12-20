#pragma once

#include <QString>

#include <functional>

namespace photon::appicon {

// The home-screen icon, by id: "<mode>-<design>" ("dark-p" is the default;
// the variants are the masters in ios/Assets.xcassets, see
// scripts/app-icons.py). Android: one launcher alias per icon (AppIcons.java).
// iOS: the alternate icons of the asset catalog (IosAppIcon.mm); the system
// shows a short confirmation. Elsewhere: unsupported.
bool supported();
QString current();
// `done` runs on the GUI thread once the system has applied it (true) or
// refused it (false, logged).
void set(const QString& id, std::function<void(bool)> done);

}  // namespace photon::appicon

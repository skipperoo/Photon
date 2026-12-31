#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

// Community presets: checks a preset file and renders it on sample photos,
// without a window (`Photon --render-preset`, run by the presets server).
namespace photon::presetrender {

struct Cleaned {
  QJsonObject settings;  // what a shared preset keeps
  QStringList unknown;   // keys Photon has no setting for
  QStringList dropped;   // settings that belong to one photo (crop, masks, ...)
};

// The preset's Develop settings, without the keys of one photo (geometry,
// masks, spot removal, the lens) and without keys Photon does not know.
Cleaned clean(const QJsonObject& preset);

// Develops `raw` with `settings` (CPU, as the export) into a JPEG whose long
// edge is at most `longEdge`. False with *error set when it fails.
bool render(const QString& raw, const QJsonObject& settings, const QString& outJpg,
            int longEdge, QString* error);

// photon --render-preset <preset.json> <out dir> <photo>...
// Prints one JSON object: {"ok", "settings", "unknown", "dropped", "renders"
// or "error"}. Exit code 0 when the preset is valid and every photo rendered.
int run(int argc, char* argv[]);

}  // namespace photon::presetrender

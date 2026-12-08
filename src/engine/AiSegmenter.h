#pragma once

#include <QByteArray>
#include <QImage>
#include <QJsonArray>
#include <QPointF>
#include <QString>
#include <QStringList>

#include "Mask.h"

// AI masks: the Subject and Object components of a brush mask.
//
// - Subject: ISNet (DIS, Apache-2.0, Xuebin Qin et al.; the general-use
//   weights as published by rembg), salient object segmentation of the
//   whole photo at 1024 x 1024.
// - Object: EfficientViT-SAM-L0 (Apache-2.0, MIT Han Lab), promptable
//   segmentation: the photo is encoded once (512 px), each set of clicks is
//   decoded in milliseconds.
//
// Both look at the develop source before geometry (lens-corrected, spots
// healed), downscaled to kInputLongEdge and converted to 8-bit sRGB
// (prepareInput). A raster is keyed by the model, the prompt and the source
// (sourceKey: the file, the decode, and the edits that move or replace
// pixels before the masks: lens geometry, spots), kept in memory
// (photon::mask::registerAiRaster) and on disk in the photo's .PhotonData.
// The editor computes it once; the export, the library preview and a reopen
// read the same raster, whatever their decode size or denoise.
namespace photon::ai::segment {

enum class Kind { Subject, Object };

// Long edge of the image the models read (the Subject model's input size).
constexpr int kInputLongEdge = 1024;
// Bumped when the inputs, the outputs or the rasters change.
constexpr int kAlgorithmVersion = 1;

// True when the build has ncnn and the model's files are present (cheap).
bool modelPresent(Kind kind);
// "GPU: <name>" or "CPU" once a model ran; "" before.
QString deviceDescription();

// The models' input from a develop source with the sRGB curve on Rec.2020
// primaries (16-bit, 3 or 4 channels): box-downscaled to kInputLongEdge and
// converted to 8-bit sRGB (Format_RGB888).
QImage prepareInput(const quint16* rgb, int width, int height, int channels);
// The identity of a photo's model input: the file (path, size, mtime), the
// decode version, and from the edit state the lens geometry
// (lensProfileEnabled, lensProfileDistortion, lensProfileCA) and the spots.
// Tonal edits (and denoise) do not change it.
QByteArray sourceKey(const QString& photoPath, const QJsonObject& state);

// The raster of one component on `input` (blocking: run on a worker).
// Object components need at least one click with label 1.
bool computeRaster(const photon::mask::Component& component,
                   const QImage& input, photon::mask::AiRaster& out,
                   QString* error = nullptr);

// The cache key of a component's raster on a source (sourceKey).
QString rasterKey(const photon::mask::Component& component,
                  const QByteArray& sourceKey);
// The photo's AI mask cache folder (<folder>/.PhotonData/cache/aimasks).
QString cacheDir(const QString& photoPath);
bool saveRaster(const QString& file, const photon::mask::AiRaster& raster);
bool loadRaster(const QString& file, photon::mask::AiRaster& raster);

// Gives every AI component of `masks` (resolved masks JSON) its raster for
// the source: from memory, then from `cacheDir`, then, with an `input`
// (prepareInput of that source), by running the model (the disk cache is
// filled). Sets each component's "aiKey" (registered rasters only);
// components left without one are listed in `missing` as
// "<mask index>/<component index>". Without an input it only reads caches
// (cheap); with one it blocks while a model runs.
QJsonArray resolveMasks(const QJsonArray& masks, const QByteArray& sourceKey,
                        const QString& cacheDir, const QImage& input = QImage(),
                        QStringList* missing = nullptr,
                        QString* error = nullptr);

// True when any mask of `masks` (JSON) has a Subject or Object component.
bool hasAiComponents(const QJsonArray& masks);

}  // namespace photon::ai::segment

#pragma once

#include <QObject>
#include <atomic>
#include <QGuiApplication>
#include <QString>
#include <QThread>
#include <QtQml/qqml.h>
#include <libraw/libraw.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/stitching.hpp>
#include <opencv2/stitching/detail/exposure_compensate.hpp>
#include <opencv2/stitching/detail/blenders.hpp>
#include <opencv2/core/ocl.hpp>
#include <tiffio.h>

namespace photon {

struct ColorInfo {
    float matrix[9];      // XYZ→camera (for ColorMatrix1)
    float asShotNeutral[3]; // normalized WB

};

class Panorama : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  Q_PROPERTY(bool previewBusy READ previewBusy NOTIFY previewBusyChanged)
  // The running stitch or preview: its step ("Finding features (3/12)") and 0..1.
  Q_PROPERTY(QString stage READ stage NOTIFY progressChanged)
  Q_PROPERTY(double progress READ progress NOTIFY progressChanged)

private:
  struct Options {
    bool compensateExposure = false;
    int maxEdge = 0;           // 0 = full resolution
    bool previewOnly = false;  // a PNG at previewPath instead of the DNG
    QString previewPath;
  };

  // A photo as 16-bit linear BGR. RAWs decode from `bytes` when given (the
  // file read once), at half size when `halfSize`; `fullSize` gets the
  // full-resolution size either way, `color` the RAW's colour (or sRGB).
  static cv::Mat decodeLinear(const QString& file, const QByteArray& bytes, bool halfSize,
                              ColorInfo* color, cv::Size* fullSize);

  QVariantMap stitchPhotos(const QStringList& inputFiles, const Options& options);
  // Progress of the running stitch or preview (any thread).
  void report(const Options& options, const QString& stage, double progress);
  bool cancelled() const { return m_cancel.load(); }

  bool m_busy = false;
  bool m_previewBusy = false;
  QString m_stage;
  double m_progress = 0.0;
  std::atomic_bool m_cancel{false};

public:
  explicit Panorama(QObject* parent = nullptr) : QObject(parent) {}
  bool busy() const { return m_busy; }
  bool previewBusy() const { return m_previewBusy; }
  QString stage() const { return m_stage; }
  double progress() const { return m_progress; }

  // Emits stitchCompleted with {success, cancelled, message, filename, width, height}.
  Q_INVOKABLE void stitchAsync(const QStringList& inputFiles, bool compensateExposure = false);
  // Reduced-resolution stitch to check the result first; emits previewReady
  // with {success, message, filename} (a temporary PNG).
  Q_INVOKABLE void previewAsync(const QStringList& inputFiles, bool compensateExposure = false,
                                int maxEdge = 1024);
  // Stops the running stitch or preview at its next step.
  Q_INVOKABLE void cancel() { m_cancel = true; }

signals:
  void stitchCompleted(QVariantMap result);
  void previewReady(QVariantMap result);
  void busyChanged();
  void previewBusyChanged();
  void progressChanged();
};

}

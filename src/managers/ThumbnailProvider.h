#pragma once

#include <QDir>
#include <QFutureWatcher>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThreadPool>

class ThumbnailProvider : public QObject {
  Q_OBJECT

 public:
  explicit ThumbnailProvider(QObject* parent = nullptr);
  ~ThumbnailProvider() override;

  Q_INVOKABLE QImage getThumbnail(const QString& imagePath);
  Q_INVOKABLE QString getThumbnailPath(const QString& imagePath);
  Q_INVOKABLE void generateThumbnailAsync(const QString& imagePath);
  Q_INVOKABLE bool isThumbnailCached(const QString& imagePath);

 public slots:
  // PreviewManager rendered a photo's edited preview: its thumbnail changed.
  void onPreviewReady(const QString& rawPath, const QString& previewPath);

 signals:
  // The thumbnail of `imagePath` changed; image://thumbnail URLs carrying a
  // new "?rev=" suffix load the new one.
  void thumbnailChanged(const QString& imagePath);
  void thumbnailReady(const QString& imagePath, const QImage& thumbnail);
  void thumbnailGenerationFailed(const QString& imagePath,
                                 const QString& error);

 private:
  QString getCacheDirectory() const;
  QString getThumbnailCachePath(const QString& imagePath) const;
  bool saveThumbnailToCache(const QString& imagePath,
                            const QImage& thumbnail) const;
  QImage loadThumbnailFromCache(const QString& imagePath) const;
  QImage generateThumbnail(const QString& imagePath) const;
  // The edited preview to show for an edited photo, else "" (unedited
  // photos, or the preview is missing or older than the edits).
  QString editedPreviewPath(const QString& imagePath) const;
  // Identifies which image a thumbnail was made from (embedded preview or
  // an edited preview at a given time).
  QString thumbnailStamp(const QString& imagePath, QString* previewPath) const;

  struct CachedThumbnail {
    QImage image;
    QString stamp;
  };
  QHash<QString, CachedThumbnail> m_thumbnailCache;
  mutable QMutex m_cacheMutex;
  QThreadPool* m_threadPool;
};

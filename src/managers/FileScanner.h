#pragma once

#include <QDateTime>
#include <QFileInfo>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

class FileScanner : public QObject {
  Q_OBJECT

 public:
  explicit FileScanner(QObject* parent = nullptr);
  // The photo's capture time (LibRaw for RAW files, EXIF DateTimeOriginal
  // otherwise); invalid when the file has none.
  static QDateTime shotTime(const QString& file);

  struct RawFile {
    QString path;
    QString name;
    qint64 size;
    QDateTime modified;
  };

  // Each photo: {path, name, copyIndex, size, modified, imported, extension,
  // rating}, plus `shot` (capture time, the file's time when it has none) when
  // `shotDates` is set: read once per file and cached in
  // .PhotonData/cache/shot-dates.json. `imported` is the folder's date for an
  // import-day folder ("2026-12-26", with the file's time), else `modified`.
  Q_INVOKABLE QVariantList scanForRawFiles(const QString& folderPath) const;
  // The same scan on a worker thread (folders on a network mount stall the
  // UI); emits scanFinished with the result of the latest request only.
  Q_INVOKABLE void scanAsync(const QString& folderPath, bool shotDates = false);
  // Several folders as one list (the library, an album), emitted as
  // scanFinished(key, …); `only` (photo ids) keeps just those, when not empty.
  Q_INVOKABLE void scanCollectionAsync(const QString& key, const QStringList& folders,
                                       const QStringList& only, bool shotDates = false);
  // Thread-safe.
  static QVariantList scan(const QString& folderPath, const QStringList& extensions,
                           bool shotDates = false);

 signals:
  void scanFinished(const QString& folderPath, const QVariantList& files);

 private:
  QStringList m_supportedExtensions;
  quint64 m_scanId = 0;
};
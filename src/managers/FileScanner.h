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

  struct RawFile {
    QString path;
    QString name;
    qint64 size;
    QDateTime modified;
  };

  Q_INVOKABLE QVariantList scanForRawFiles(const QString& folderPath) const;
  // The same scan on a worker thread (folders on a network mount stall the
  // UI); emits scanFinished with the result of the latest request only.
  Q_INVOKABLE void scanAsync(const QString& folderPath);
  // Thread-safe.
  static QVariantList scan(const QString& folderPath, const QStringList& extensions);

 signals:
  void scanFinished(const QString& folderPath, const QVariantList& files);

 private:
  QStringList m_supportedExtensions;
  quint64 m_scanId = 0;
};
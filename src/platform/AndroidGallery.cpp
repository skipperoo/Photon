#include "AndroidGallery.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJniEnvironment>
#include <QJniObject>
#include <QMimeDatabase>

#include <unistd.h>

#include "../managers/LogManager.h"

namespace photon::android {
namespace {

QJniObject boxedInt(int value) {
  return QJniObject::callStaticObjectMethod(
      "java/lang/Integer", "valueOf", "(I)Ljava/lang/Integer;", jint(value));
}

void put(QJniObject& values, const char* key, const QString& value) {
  values.callMethod<void>("put", "(Ljava/lang/String;Ljava/lang/String;)V",
                          QJniObject::fromString(QString::fromLatin1(key)).object<jstring>(),
                          QJniObject::fromString(value).object<jstring>());
}

void put(QJniObject& values, const char* key, qint64 value) {
  const QJniObject boxed = QJniObject::callStaticObjectMethod(
      "java/lang/Long", "valueOf", "(J)Ljava/lang/Long;", jlong(value));
  values.callMethod<void>("put", "(Ljava/lang/String;Ljava/lang/Long;)V",
                          QJniObject::fromString(QString::fromLatin1(key)).object<jstring>(),
                          boxed.object());
}

void put(QJniObject& values, const char* key, int value) {
  values.callMethod<void>("put", "(Ljava/lang/String;Ljava/lang/Integer;)V",
                          QJniObject::fromString(QString::fromLatin1(key)).object<jstring>(),
                          boxedInt(value).object());
}

}  // namespace

QString albumFolder(const QString& album) {
  QString name = album;
  static const QString bad = QStringLiteral("/\\:*?\"<>|");
  for (QChar& c : name)
    if (bad.contains(c) || c.unicode() < 0x20) c = QLatin1Char('_');
  name = name.trimmed();
  while (name.startsWith(QLatin1Char('.'))) name.remove(0, 1);  // no hidden folder
  return name.isEmpty() ? QStringLiteral("Photon") : name;
}

bool addToGallery(const QString& file, const QDateTime& taken, const QString& album,
                  QString* error) {
  QFile source(file);
  if (!source.open(QIODevice::ReadOnly)) {
    *error = source.errorString();
    return false;
  }
  const QFileInfo info(file);
  QJniEnvironment env;
  QJniObject context = QNativeInterface::QAndroidApplication::context();
  QJniObject resolver = context.callObjectMethod(
      "getContentResolver", "()Landroid/content/ContentResolver;");

  // MediaStore.MediaColumns names; IS_PENDING hides the entry until written.
  QJniObject values("android/content/ContentValues");
  const QString mime = QMimeDatabase().mimeTypeForFile(info).name();
  put(values, "_display_name", info.fileName());
  put(values, "mime_type", mime);
  // DCIM/ takes images and videos alike (Android 10 refuses videos under Pictures/).
  const bool video = mime.startsWith(QLatin1String("video/"));
  put(values, "relative_path", QStringLiteral("DCIM/") + albumFolder(album));
  if (taken.isValid()) put(values, "datetaken", taken.toMSecsSinceEpoch());  // the capture, not the export
  put(values, "is_pending", 1);

  QJniObject collection = QJniObject::callStaticObjectMethod(
      video ? "android/provider/MediaStore$Video$Media"
                                               : "android/provider/MediaStore$Images$Media",
      "getContentUri",
      "(Ljava/lang/String;)Landroid/net/Uri;",
      QJniObject::fromString(QStringLiteral("external_primary")).object<jstring>());
  QJniObject uri = resolver.callObjectMethod(
      "insert",
      "(Landroid/net/Uri;Landroid/content/ContentValues;)Landroid/net/Uri;",
      collection.object(), values.object());
  if (env.checkAndClearExceptions() || !uri.isValid()) {
    *error = QStringLiteral("the gallery refused the file");
    return false;
  }

  QJniObject pfd = resolver.callObjectMethod(
      "openFileDescriptor",
      "(Landroid/net/Uri;Ljava/lang/String;)Landroid/os/ParcelFileDescriptor;",
      uri.object(), QJniObject::fromString(QStringLiteral("w")).object<jstring>());
  bool written = false;
  if (!env.checkAndClearExceptions() && pfd.isValid()) {
    const int fd = pfd.callMethod<jint>("detachFd");
    written = fd >= 0;
    while (written && !source.atEnd()) {
      const QByteArray chunk = source.read(1 << 20);
      qsizetype off = 0;
      while (written && off < chunk.size()) {
        const ssize_t n = ::write(fd, chunk.constData() + off, size_t(chunk.size() - off));
        written = n > 0;
        off += n > 0 ? n : 0;
      }
    }
    if (fd >= 0) written = ::close(fd) == 0 && written;
  }

  if (!written) {
    resolver.callMethod<jint>(
        "delete", "(Landroid/net/Uri;Ljava/lang/String;[Ljava/lang/String;)I",
        uri.object(), nullptr, nullptr);
    env.checkAndClearExceptions();
    *error = QStringLiteral("writing to the gallery failed");
    return false;
  }

  QJniObject done("android/content/ContentValues");
  put(done, "is_pending", 0);
  resolver.callMethod<jint>(
      "update",
      "(Landroid/net/Uri;Landroid/content/ContentValues;Ljava/lang/String;[Ljava/lang/String;)I",
      uri.object(), done.object(), nullptr, nullptr);
  env.checkAndClearExceptions();
  LogManager::instance()->log(
      QString("[ AndroidGallery.cpp ] - Added to the gallery: %1 (%2)")
          .arg(info.fileName(), uri.toString()));
  return true;
}

}  // namespace photon::android

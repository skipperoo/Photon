#pragma once

// Remote mode: the parts of request handling that read text from the
// network, kept free of sockets so tests can cover them (tst_RemoteHttp).

#include <QByteArray>
#include <QChar>
#include <QFileInfo>
#include <QHash>
#include <QString>
#include <QStringList>

namespace photon::remote {

// What the Exports view lists and serves (by extension).
inline const QHash<QString, QByteArray>& exportTypes() {
  static const QHash<QString, QByteArray> types = {
      {"jpg", "image/jpeg"},     {"jpeg", "image/jpeg"}, {"png", "image/png"},
      {"webp", "image/webp"},    {"tif", "image/tiff"},  {"tiff", "image/tiff"},
      {"avif", "image/avif"},    {"heic", "image/heic"}, {"mp4", "video/mp4"},
      {"mov", "video/quicktime"}};
  return types;
}

// The absolute path of `name` inside `dir` when it is a plain, visible file
// of a served type directly in `dir` (no separators, no symlink), else "".
inline QString exportFileIn(const QString& dir, const QString& name) {
  if (dir.isEmpty() || name.isEmpty() || name.contains(QLatin1Char('/')) ||
      name.contains(QLatin1Char('\\')) || name.startsWith(QLatin1Char('.')) ||
      !exportTypes().contains(QFileInfo(name).suffix().toLower()))
    return QString();
  const QFileInfo fi(dir + QLatin1Char('/') + name);
  // Symlinks could point outside the folder.
  if (!fi.isFile() || fi.isSymLink() ||
      fi.absolutePath() != QFileInfo(dir).absoluteFilePath())
    return QString();
  return fi.absoluteFilePath();
}

// One HTTP byte range ("bytes=a-b", "bytes=a-", "bytes=-n") over a file of
// `total` bytes. Anything else (no header, several ranges, garbage) is the
// whole file.
struct ByteRange {
  enum Kind { Whole, Partial, Unsatisfiable };
  Kind kind = Whole;
  qint64 start = 0;
  qint64 end = -1;  // inclusive
};

inline ByteRange parseRange(const QByteArray& header, qint64 total) {
  ByteRange r;
  r.end = total - 1;
  if (!header.startsWith("bytes=") || header.contains(',')) return r;
  const QByteArray spec = header.mid(6);
  const int dash = spec.indexOf('-');
  if (dash < 0) return r;
  bool okA = false, okB = false;
  const qint64 a = spec.left(dash).toLongLong(&okA);
  const qint64 b = spec.mid(dash + 1).toLongLong(&okB);
  if (okA && a >= 0) {
    r.start = a;
    r.end = okB ? qMin(b, total - 1) : total - 1;
  } else if (dash == 0 && okB) {
    if (b <= 0) {  // "bytes=-0": an empty suffix
      r.kind = ByteRange::Unsatisfiable;
      return r;
    }
    r.start = qMax<qint64>(0, total - b);
  } else {
    return r;  // not a range we understand: send the whole file
  }
  r.kind = (r.start > r.end || r.start >= total) ? ByteRange::Unsatisfiable
                                                 : ByteRange::Partial;
  return r;
}

// An uploaded file's name made safe: the last path component, without
// control or reserved characters, leading dots or trailing dots/spaces, the
// base capped at 180 characters, reserved Windows names prefixed with "_",
// and an extension from `extensions` (lower case). "" when it is not one.
inline QString sanitizeUploadName(const QString& name,
                                  const QStringList& extensions) {
  // The last path component only (browsers send a bare name; never trust it).
  const QString n = name.mid(qMax(name.lastIndexOf(QLatin1Char('/')),
                                  name.lastIndexOf(QLatin1Char('\\'))) +
                             1);
  QString clean;
  for (const QChar c : n) {
    if (c.unicode() < 0x20 || c.unicode() == 0x7f ||
        QStringLiteral("<>:\"|?*").contains(c))
      continue;
    clean += c;
  }
  clean = clean.trimmed();
  while (clean.startsWith(QLatin1Char('.'))) clean.remove(0, 1);
  while (clean.endsWith(QLatin1Char('.')) || clean.endsWith(QLatin1Char(' ')))
    clean.chop(1);
  const int dot = clean.lastIndexOf(QLatin1Char('.'));
  if (dot <= 0) return QString();
  const QString ext = clean.mid(dot + 1);
  QString base = clean.left(dot).trimmed().left(180);
  if (base.isEmpty() || !extensions.contains(ext.toLower())) return QString();
  static const QStringList reserved = {
      "CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4",
      "COM5", "COM6", "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3",
      "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
  if (reserved.contains(base.toUpper())) base.prepend(QLatin1Char('_'));
  return base + QLatin1Char('.') + ext;
}

// A Host header safe to echo in a redirect: a host name or IPv4 address
// with an optional port (letters, digits, '.', '-', ':'), at most 255 bytes.
inline bool validHost(const QByteArray& host) {
  if (host.isEmpty() || host.size() > 255) return false;
  for (const char c : host) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '.' || c == '-' || c == ':';
    if (!ok) return false;
  }
  return true;
}

}  // namespace photon::remote

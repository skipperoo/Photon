#pragma once

#include <QFileInfo>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

// Virtual copies: the same file listed again with its own edits. A library
// entry is identified by a path-like id: the file's path for the original,
// the path plus ".vc<N>" (N >= 1) for copy N, e.g. "/photos/DSC1234.ARW.vc2".
//
// Everything named after the photo in .PhotonData (edit sidecar, rating,
// previews, thumbnails) uses the id's file name, so each copy has its own
// (".PhotonData/edits/DSC1234.ARW.vc2.json"); whatever reads the file itself
// (decoding, EXIF, file size and date) goes through filePath(). Products of
// the file alone (AI denoise, camera look) are shared by keying them on
// filePath().
namespace photon::photo {

namespace detail {
inline const QRegularExpression& copySuffix() {
  // The original's name keeps an extension: "X.vc1" alone is not a copy.
  static const QRegularExpression re(QStringLiteral("^(.+\\.[^./\\\\]+)\\.vc([1-9][0-9]*)$"));
  return re;
}
}  // namespace detail

// The file a library id reads (the id itself for an original).
inline QString filePath(const QString& id) {
  const QRegularExpressionMatch m = detail::copySuffix().match(id);
  return m.hasMatch() ? m.captured(1) : id;
}

// The distinct files behind a list of ids (merges read each file once).
inline QStringList filePaths(const QStringList& ids) {
  QStringList files;
  for (const QString& id : ids) {
    const QString f = filePath(id);
    if (!files.contains(f)) files << f;
  }
  return files;
}

// 0 for an original, N for virtual copy N.
inline int copyIndex(const QString& id) {
  const QRegularExpressionMatch m = detail::copySuffix().match(id);
  return m.hasMatch() ? m.captured(2).toInt() : 0;
}

// The id of copy `n` of `file` (the file itself for n <= 0).
inline QString copyId(const QString& file, int n) {
  return n <= 0 ? file : file + QStringLiteral(".vc") + QString::number(n);
}

// The library's name of an id: "DSC1234.ARW", "DSC1234.ARW (copy 2)".
inline QString displayName(const QString& id) {
  const QString name = QFileInfo(filePath(id)).fileName();
  const int n = copyIndex(id);
  return n > 0 ? name + QStringLiteral(" (copy %1)").arg(n) : name;
}

// Base name for exported files: "DSC1234", "DSC1234-copy2".
inline QString exportBaseName(const QString& id) {
  const QString base = QFileInfo(filePath(id)).completeBaseName();
  const int n = copyIndex(id);
  return n > 0 ? base + QStringLiteral("-copy%1").arg(n) : base;
}

}  // namespace photon::photo

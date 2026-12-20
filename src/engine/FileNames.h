#pragma once

#include <QDir>
#include <QFileInfo>
#include <QString>

namespace photon::files {

// <dir>/<base>.<suffix>, or "<base> (2).<suffix>", "<base> (3)..." - the first
// name no file has yet and that is not `avoid` (the source being exported,
// so an export into the photo's own folder never replaces the original).
inline QString freePath(const QString& dir, const QString& base,
                        const QString& suffix, const QString& avoid = {}) {
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
  constexpr Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
  constexpr Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
  const QString avoidAbs =
      avoid.isEmpty() ? QString() : QFileInfo(avoid).absoluteFilePath();
  const QDir folder(dir);
  for (int i = 1;; ++i) {
    const QString dotSuffix = suffix.isEmpty() ? QString() : QLatin1Char('.') + suffix;
    const QString name = i == 1 ? base + dotSuffix
                                : QStringLiteral("%1 (%2)").arg(base).arg(i) + dotSuffix;
    const QString path = folder.filePath(name);
    if (QFileInfo::exists(path)) continue;
    if (!avoidAbs.isEmpty() &&
        QFileInfo(path).absoluteFilePath().compare(avoidAbs, cs) == 0)
      continue;
    return path;
  }
}

}  // namespace photon::files

#pragma once

// Dates in an exported JPEG / TIFF: DateTimeOriginal and DateTimeDigitized
// keep the photo's capture time (galleries, camera rolls and file managers
// order photos by it), DateTime is the export. The file's own modification
// time stays the export's.

#include <QByteArray>
#include <QDateTime>
#include <QFile>
#include <QString>
#include <tiffio.h>

namespace photon::exportdates {

inline QByteArray exifStamp(const QDateTime& t) {
  return t.toString(QStringLiteral("yyyy:MM:dd HH:mm:ss")).toLatin1();  // 19 chars + NUL
}

// A little-endian EXIF block: IFD0 (DateTime, Exif IFD pointer) and the Exif
// IFD (DateTimeOriginal, DateTimeDigitized).
inline QByteArray exifBlock(const QDateTime& shot, const QDateTime& exported) {
  QByteArray b;
  auto u16 = [&](quint16 v) { b.append(char(v & 0xff)).append(char(v >> 8)); };
  auto u32 = [&](quint32 v) { u16(quint16(v & 0xffff)); u16(quint16(v >> 16)); };
  auto entry = [&](quint16 tag, quint16 type, quint32 count, quint32 value) {
    u16(tag); u16(type); u32(count); u32(value);
  };
  constexpr quint32 kIfd0 = 8, kIfd0Size = 2 + 2 * 12 + 4;
  constexpr quint32 kDateTime = kIfd0 + kIfd0Size;           // 38
  constexpr quint32 kExifIfd = kDateTime + 20;               // 58
  constexpr quint32 kExifSize = 2 + 2 * 12 + 4;
  constexpr quint32 kOriginal = kExifIfd + kExifSize;        // 88
  constexpr quint32 kDigitized = kOriginal + 20;             // 108
  b.append("II*\0", 4);
  u32(kIfd0);
  u16(2);
  entry(0x0132, 2, 20, kDateTime);  // DateTime, ASCII
  entry(0x8769, 4, 1, kExifIfd);    // Exif IFD, LONG
  u32(0);
  b.append(exifStamp(exported)).append('\0');
  u16(2);
  entry(0x9003, 2, 20, kOriginal);   // DateTimeOriginal
  entry(0x9004, 2, 20, kDigitized);  // DateTimeDigitized
  u32(0);
  b.append(exifStamp(shot)).append('\0');
  b.append(exifStamp(shot)).append('\0');
  return b;
}

// Puts an APP1 Exif segment right after the JPEG's SOI marker (Qt's writer
// adds none).
inline bool writeJpeg(const QString& path, const QDateTime& shot,
                      const QDateTime& exported) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return false;
  QByteArray data = f.readAll();
  f.close();
  if (data.size() < 4 || quint8(data[0]) != 0xFF || quint8(data[1]) != 0xD8) return false;
  const QByteArray tiff = exifBlock(shot, exported);
  const int length = 2 + 6 + int(tiff.size());
  QByteArray app1;
  app1.append(char(0xFF)).append(char(0xE1));
  app1.append(char(length >> 8)).append(char(length & 0xff));
  app1.append("Exif\0\0", 6).append(tiff);
  data.insert(2, app1);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
  return f.write(data) == data.size();
}

// TIFF: DateTime in the first directory, the capture time in an EXIF
// directory written after it.
inline bool writeTiff(const QString& path, const QDateTime& shot,
                      const QDateTime& exported) {
  TIFF* tif = TIFFOpen(path.toLocal8Bit().constData(), "r+");
  if (!tif) return false;
  const QByteArray shotStamp = exifStamp(shot), exportStamp = exifStamp(exported);
  bool ok = TIFFCreateEXIFDirectory(tif) == 0 &&
            TIFFSetField(tif, EXIFTAG_DATETIMEORIGINAL, shotStamp.constData()) &&
            TIFFSetField(tif, EXIFTAG_DATETIMEDIGITIZED, shotStamp.constData());
  uint64_t exifOffset = 0;
  ok = ok && TIFFWriteCustomDirectory(tif, &exifOffset);
  ok = ok && TIFFSetDirectory(tif, 0) &&
       TIFFSetField(tif, TIFFTAG_DATETIME, exportStamp.constData()) &&
       TIFFSetField(tif, TIFFTAG_EXIFIFD, exifOffset) && TIFFRewriteDirectory(tif);
  TIFFClose(tif);
  return ok;
}

inline bool write(const QString& path, const QString& suffix,
                  const QDateTime& shot, const QDateTime& exported) {
  if (!shot.isValid()) return true;  // nothing to keep
  if (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg"))
    return writeJpeg(path, shot, exported);
  if (suffix.startsWith(QLatin1String("tif"))) return writeTiff(path, shot, exported);
  return true;
}

}  // namespace photon::exportdates

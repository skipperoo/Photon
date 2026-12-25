#include "DngProfile.h"

#include "ColorSpace.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QtConcurrent/QtConcurrentMap>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>

namespace photon::dngprofile {
namespace {

constexpr quint16 kNewSubFileType = 254;
constexpr quint16 kSubIfds = 330;
constexpr quint16 kBaselineExposure = 50730;
constexpr quint16 kProfileToneCurve = 50940;
constexpr quint16 kProfileGainTableMap = 52525;
constexpr int kMaxIfdEntries = 4096;
constexpr qint64 kMaxTagBytes = 64 << 20;

// Linear Rec.2020 (D65) -> RIMM / linear ProPhoto (D50, Bradford), where the
// gain table map's input weights apply.
constexpr float kRec2020ToRimm[9] = {0.8351873f, 0.0488688f, 0.1159438f,
                                     0.0540332f, 0.9289184f, 0.0170483f,
                                     -0.0023420f, 0.0363322f, 0.9660099f};

int typeSize(quint16 type) {
  switch (type) {
    case 1: case 2: case 6: case 7: return 1;
    case 3: case 8: return 2;
    case 4: case 9: case 11: case 13: return 4;
    case 5: case 10: case 12: return 8;
    default: return 0;
  }
}

struct Reader {
  QByteArray data;
  bool big = false;
  int pos = 0;
  bool ok = true;

  const uchar* take(int n) {
    if (pos < 0 || n < 0 || pos + n > data.size()) {
      ok = false;
      return nullptr;
    }
    const auto* p = reinterpret_cast<const uchar*>(data.constData()) + pos;
    pos += n;
    return p;
  }
  quint64 uint(int n) {
    const uchar* p = take(n);
    if (!p) return 0;
    quint64 v = 0;
    for (int i = 0; i < n; ++i) v |= quint64(p[big ? i : n - 1 - i]) << (8 * (n - 1 - i));
    return v;
  }
  float f32() {
    const quint32 v = quint32(uint(4));
    float f;
    std::memcpy(&f, &v, 4);
    return f;
  }
  double f64() {
    const quint64 v = uint(8);
    double d;
    std::memcpy(&d, &v, 8);
    return d;
  }
};

struct Entry {
  quint16 tag = 0;
  quint16 type = 0;
  quint32 count = 0;
  QByteArray value;  // the raw value bytes
};

struct Parser {
  const ReadAt& readAt;
  bool big = false;

  Reader reader(const QByteArray& bytes) const { return Reader{bytes, big}; }

  std::vector<Entry> ifd(quint32 offset) const {
    std::vector<Entry> out;
    Reader count = reader(readAt(offset, 2));
    const int n = int(count.uint(2));
    if (!count.ok || n <= 0 || n > kMaxIfdEntries) return out;
    Reader r = reader(readAt(qint64(offset) + 2, qint64(n) * 12));
    for (int i = 0; i < n && r.ok; ++i) {
      Entry e;
      e.tag = quint16(r.uint(2));
      e.type = quint16(r.uint(2));
      e.count = quint32(r.uint(4));
      const qint64 bytes = qint64(typeSize(e.type)) * e.count;
      const uchar* inlineValue = r.take(4);
      if (!r.ok || bytes <= 0 || bytes > kMaxTagBytes) continue;
      if (bytes <= 4) {
        e.value = QByteArray(reinterpret_cast<const char*>(inlineValue), int(bytes));
      } else {
        Reader at = reader(QByteArray(reinterpret_cast<const char*>(inlineValue), 4));
        e.value = readAt(qint64(at.uint(4)), bytes);
        if (e.value.size() != bytes) continue;
      }
      out.push_back(std::move(e));
    }
    return out;
  }
};

const Entry* find(const std::vector<Entry>& entries, quint16 tag) {
  for (const Entry& e : entries)
    if (e.tag == tag) return &e;
  return nullptr;
}

quint64 firstUint(const Parser& p, const Entry& e) {
  Reader r = p.reader(e.value);
  return r.uint(typeSize(e.type));
}

GainTableMap parseGainTableMap(const Parser& p, const QByteArray& bytes) {
  GainTableMap m;
  Reader r = p.reader(bytes);
  m.pointsV = int(r.uint(4));
  m.pointsH = int(r.uint(4));
  m.spacingV = r.f64();
  m.spacingH = r.f64();
  m.originV = r.f64();
  m.originH = r.f64();
  m.pointsN = int(r.uint(4));
  for (float& w : m.weights) w = r.f32();
  if (!r.ok || m.pointsV <= 0 || m.pointsH <= 0 || m.pointsN <= 1 ||
      qint64(m.pointsV) * m.pointsH * m.pointsN * 4 != bytes.size() - 64)
    return GainTableMap();
  m.gains.resize(size_t(m.pointsV) * m.pointsH * m.pointsN);
  for (float& g : m.gains) g = std::max(0.0f, r.f32());
  if (!r.ok || !m.valid()) return GainTableMap();
  return m;
}

}  // namespace

float GainTableMap::gain(float u, float v, float input) const {
  const float fv = std::clamp(float((v - originV) / spacingV), 0.0f, float(pointsV - 1));
  const float fh = std::clamp(float((u - originH) / spacingH), 0.0f, float(pointsH - 1));
  const float fn = std::clamp(input * float(pointsN), 0.0f, float(pointsN - 1));
  const int v0 = std::min(int(fv), pointsV - 1), v1 = std::min(v0 + 1, pointsV - 1);
  const int h0 = std::min(int(fh), pointsH - 1), h1 = std::min(h0 + 1, pointsH - 1);
  const int n0 = std::min(int(fn), pointsN - 1), n1 = std::min(n0 + 1, pointsN - 1);
  const float tv = fv - float(v0), th = fh - float(h0), tn = fn - float(n0);
  const auto table = [&](int vi, int hi) {
    const float* t = gains.data() + (size_t(vi) * pointsH + hi) * pointsN;
    return t[n0] + tn * (t[n1] - t[n0]);
  };
  const float top = table(v0, h0) + th * (table(v0, h1) - table(v0, h0));
  const float bottom = table(v1, h0) + th * (table(v1, h1) - table(v1, h0));
  return top + tv * (bottom - top);
}

Profile parse(const ReadAt& readAt) {
  Profile profile;
  const QByteArray header = readAt(0, 8);
  if (header.size() != 8 || (header.left(2) != "II" && header.left(2) != "MM")) return profile;
  Parser p{readAt, header.left(2) == "MM"};
  Reader h = p.reader(header);
  h.pos = 2;
  if (h.uint(2) != 42) return profile;
  const std::vector<Entry> ifd0 = p.ifd(quint32(h.uint(4)));

  if (const Entry* e = find(ifd0, kBaselineExposure); e && e->type == 10 && e->count >= 1) {
    Reader r = p.reader(e->value);
    const qint32 num = qint32(r.uint(4)), den = qint32(r.uint(4));
    if (r.ok && den != 0) profile.baselineExposure = float(double(num) / double(den));
  }
  if (const Entry* e = find(ifd0, kProfileToneCurve);
      e && e->type == 11 && e->count >= 4 && e->count % 2 == 0) {
    Reader r = p.reader(e->value);
    for (quint32 i = 0; i < e->count / 2 && r.ok; ++i) {
      const float x = r.f32();
      const float y = r.f32();
      profile.toneCurve.emplace_back(x, y);
    }
    if (!r.ok) profile.toneCurve.clear();
  }

  // The main raw IFD: IFD 0 itself or one of its SubIFDs (NewSubFileType 0).
  std::vector<std::vector<Entry>> candidates{ifd0};
  if (const Entry* e = find(ifd0, kSubIfds); e && (e->type == 4 || e->type == 13)) {
    Reader r = p.reader(e->value);
    for (quint32 i = 0; i < e->count && i < 16 && r.ok; ++i) {
      const quint32 offset = quint32(r.uint(4));
      if (r.ok) candidates.push_back(p.ifd(offset));
    }
  }
  for (const auto& entries : candidates) {
    const Entry* type = find(entries, kNewSubFileType);
    if (type && firstUint(p, *type) != 0) continue;
    if (const Entry* e = find(entries, kProfileGainTableMap)) {
      profile.gainTableMap = parseGainTableMap(p, e->value);
      break;
    }
  }
  return profile;
}

Profile read(const QString& path) {
  if (!path.endsWith(QLatin1String(".dng"), Qt::CaseInsensitive)) return Profile();
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return Profile();
  return parse([&file](qint64 offset, qint64 size) {
    if (offset < 0 || size < 0 || !file.seek(offset)) return QByteArray();
    return file.read(size);
  });
}

bool hasGainTableMap(const QString& path) {
  if (!path.endsWith(QLatin1String(".dng"), Qt::CaseInsensitive)) return false;
  const QFileInfo info(path);
  const QString key = info.absoluteFilePath() + QLatin1Char('|') + QString::number(info.size()) +
                      QLatin1Char('|') +
                      QString::number(info.lastModified().toMSecsSinceEpoch());
  static QMutex mutex;
  static QHash<QString, bool> cache;
  {
    QMutexLocker locker(&mutex);
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) return it.value();
  }
  const bool has = read(path).gainTableMap.valid();
  QMutexLocker locker(&mutex);
  cache.insert(key, has);
  return has;
}

void apply(const Profile& profile, uint16_t* rgb, int width, int height, int flip) {
  const GainTableMap& map = profile.gainTableMap;
  if (!rgb || width <= 0 || height <= 0 || !map.valid()) return;
  // The unrotated raw image's size, and LibRaw's flip_index: an output pixel's
  // position in it.
  const bool swap = flip & 4;
  const int rawW = swap ? height : width;
  const int rawH = swap ? width : height;
  const float exposure = std::exp2(profile.baselineExposure);
  static const std::vector<float> decode = [] {
    std::vector<float> lut(65536);
    for (int i = 0; i < 65536; ++i) lut[size_t(i)] = colorspace::decodeSrgb(float(i) / 65535.0f);
    return lut;
  }();
  // sRGB encode indexed by sqrt(linear): fine steps in the shadows, no pow
  // per pixel (a 48 MP photo took 3 s with it).
  constexpr int kEncodeSteps = 16384;
  static const std::vector<float> encode = [] {
    std::vector<float> lut(kEncodeSteps + 2);
    for (int i = 0; i <= kEncodeSteps + 1; ++i) {
      const float s = std::min(float(i) / kEncodeSteps, 1.0f);
      lut[size_t(i)] = colorspace::encodeSrgb(s * s) * 65535.0f;
    }
    return lut;
  }();
  const auto encode16 = [](float v) {
    const float s = std::sqrt(std::clamp(v, 0.0f, 1.0f)) * kEncodeSteps;
    const int i = int(s);
    const float t = s - float(i);
    return uint16_t(encode[size_t(i)] + t * (encode[size_t(i) + 1] - encode[size_t(i)]) + 0.5f);
  };

  const int N = map.pointsN, H = map.pointsH;
  const float* w = map.weights;
  const float* m = kRec2020ToRimm;
  // Table positions of each raw column and row (pixel centres).
  const auto positions = [](int size, double origin, double spacing, int points,
                            std::vector<int>& first, std::vector<float>& t) {
    first.resize(size_t(size));
    t.resize(size_t(size));
    for (int i = 0; i < size; ++i) {
      const float f = std::clamp(float((((i + 0.5) / size) - origin) / spacing), 0.0f,
                                 float(points - 1));
      first[size_t(i)] = std::min(int(f), std::max(points - 2, 0));
      t[size_t(i)] = f - float(first[size_t(i)]);
    }
  };
  std::vector<int> col0, row0;
  std::vector<float> colT, rowT;
  positions(rawW, map.originH, map.spacingH, H, col0, colT);
  positions(rawH, map.originV, map.spacingV, map.pointsV, row0, rowT);
  const int hStep = H > 1 ? N : 0;
  const int vStep = map.pointsV > 1 ? H * N : 0;
  std::vector<int> rows(static_cast<size_t>(height));
  std::iota(rows.begin(), rows.end(), 0);
  QtConcurrent::blockingMap(rows, [&](int y) {
    uint16_t* px = rgb + size_t(y) * width * 3;
    for (int x = 0; x < width; ++x, px += 3) {
      int row = y, col = x;
      if (swap) std::swap(row, col);
      if (flip & 2) row = rawH - 1 - row;
      if (flip & 1) col = rawW - 1 - col;
      const float r = decode[px[0]] * exposure;
      const float g = decode[px[1]] * exposure;
      const float b = decode[px[2]] * exposure;
      const float pr = m[0] * r + m[1] * g + m[2] * b;
      const float pg = m[3] * r + m[4] * g + m[5] * b;
      const float pb = m[6] * r + m[7] * g + m[8] * b;
      const float input = std::clamp(w[0] * pr + w[1] * pg + w[2] * pb +
                                         w[3] * std::min({pr, pg, pb}) +
                                         w[4] * std::max({pr, pg, pb}),
                                     0.0f, 1.0f);
      const float fn = std::min(input * float(N), float(N - 1));
      const int n0 = std::min(int(fn), N - 2);
      const float tn = fn - float(n0);
      const float* t00 =
          map.gains.data() + (size_t(row0[size_t(row)]) * H + col0[size_t(col)]) * N + n0;
      const auto lookup = [tn](const float* t) { return t[0] + tn * (t[1] - t[0]); };
      const float a = lookup(t00), b2 = lookup(t00 + hStep);
      const float c = lookup(t00 + vStep), d = lookup(t00 + vStep + hStep);
      const float th = colT[size_t(col)];
      const float top = a + th * (b2 - a), bottom = c + th * (d - c);
      const float k = top + rowT[size_t(row)] * (bottom - top);
      px[0] = encode16(r * k);
      px[1] = encode16(g * k);
      px[2] = encode16(b * k);
    }
  });
}

}  // namespace photon::dngprofile

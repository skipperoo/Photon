#include <jxl/encode.h>
#include <jxl/encode_cxx.h>
#include <libraw/libraw.h>

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <cstdint>
#include <memory>
#include <vector>

#include "JxlDng.h"
#include "RawDecode.h"

// A JPEG XL compressed DNG (DNG 1.7, Apple ProRAW from iOS 17 on) must develop
// exactly like the same raw data stored uncompressed: LibRaw has no JPEG XL
// decoder, JxlDng.h decodes the tiles and hands LibRaw an uncompressed copy.
class TestJxlDng : public QObject {
  Q_OBJECT

 private slots:
  void testDecodesLikeUncompressed();
  void testOtherFilesUntouched();
  void testHalfSizeLinear();
};

namespace {

constexpr int kWidth = 96, kHeight = 64, kTileW = 64,
              kTileH = 48;  // 2x2 tiles, cut edges

uint16_t sample(int x, int y, int c) {
  return uint16_t((x * 613 + y * 1021 + c * 20011 + (x * y) % 97) % 60000);
}

std::vector<uint8_t> encodeTile(int x0, int y0) {
  const int w = std::min(kTileW, kWidth - x0),
            h = std::min(kTileH, kHeight - y0);
  std::vector<uint16_t> pixels(size_t(w) * h * 3);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      for (int c = 0; c < 3; ++c)
        pixels[(size_t(y) * w + x) * 3 + c] = sample(x0 + x, y0 + y, c);
  JxlEncoderPtr encoder = JxlEncoderMake(nullptr);
  JxlBasicInfo info;
  JxlEncoderInitBasicInfo(&info);
  info.xsize = w;
  info.ysize = h;
  info.bits_per_sample = 16;
  info.num_color_channels = 3;
  info.uses_original_profile = JXL_TRUE;
  JxlEncoderSetBasicInfo(encoder.get(), &info);
  JxlColorEncoding color;
  JxlColorEncodingSetToLinearSRGB(&color, JXL_FALSE);
  JxlEncoderSetColorEncoding(encoder.get(), &color);
  JxlEncoderFrameSettings* settings =
      JxlEncoderFrameSettingsCreate(encoder.get(), nullptr);
  JxlEncoderSetFrameLossless(settings, JXL_TRUE);
  const JxlPixelFormat format{3, JXL_TYPE_UINT16, JXL_NATIVE_ENDIAN, 0};
  JxlEncoderAddImageFrame(settings, &format, pixels.data(), pixels.size() * 2);
  JxlEncoderCloseInput(encoder.get());
  std::vector<uint8_t> out(1 << 16);
  uint8_t* next = out.data();
  size_t available = out.size();
  while (JxlEncoderProcessOutput(encoder.get(), &next, &available) ==
         JXL_ENC_NEED_MORE_OUTPUT) {
    const size_t used = next - out.data();
    out.resize(out.size() * 2);
    next = out.data() + used;
    available = out.size() - used;
  }
  out.resize(next - out.data());
  return out;
}

// A little-endian linear DNG (3 samples, 16 bits, tiled), its raw data
// uncompressed or as JPEG XL tiles.
QByteArray writeDng(bool jxl) {
  std::vector<std::vector<uint8_t>> tiles;
  for (int y = 0; y < kHeight; y += kTileH)
    for (int x = 0; x < kWidth; x += kTileW) {
      if (jxl) {
        tiles.push_back(encodeTile(x, y));
        continue;
      }
      std::vector<uint8_t> tile(size_t(kTileW) * kTileH * 6, 0);
      for (int r = 0; r < kTileH && y + r < kHeight; ++r)
        for (int c = 0; c < kTileW && x + c < kWidth; ++c)
          for (int s = 0; s < 3; ++s) {
            const uint16_t v = sample(x + c, y + r, s);
            const size_t at = ((size_t(r) * kTileW + c) * 3 + s) * 2;
            tile[at] = uint8_t(v);
            tile[at + 1] = uint8_t(v >> 8);
          }
      tiles.push_back(std::move(tile));
    }

  QByteArray out("II*\0\x08\0\0\0", 8);
  struct Tag {
    uint16_t tag, type;
    uint32_t count;
    QByteArray data;  // little-endian values
  };
  auto u16 = [](std::initializer_list<uint16_t> values) {
    QByteArray b;
    for (uint16_t v : values) b.append(char(v)).append(char(v >> 8));
    return b;
  };
  auto u32 = [](const std::vector<uint32_t>& values) {
    QByteArray b;
    for (uint32_t v : values)
      for (int i = 0; i < 4; ++i) b.append(char(v >> (8 * i)));
    return b;
  };
  auto ascii = [](const char* s) { return QByteArray(s, int(strlen(s)) + 1); };
  std::vector<uint32_t> offsets, counts;
  // Tile data first, right after the header.
  QByteArray data;
  for (const auto& tile : tiles) {
    offsets.push_back(uint32_t(8 + data.size()));
    counts.push_back(uint32_t(tile.size()));
    data.append(reinterpret_cast<const char*>(tile.data()), int(tile.size()));
    if (data.size() % 2) data.append('\0');
  }
  std::vector<int32_t> matrix{10000, 0, 0, 0, 10000, 0, 0, 0, 10000};
  QByteArray colorMatrix;
  for (int32_t v : matrix) colorMatrix += u32({uint32_t(v), 10000});
  const std::vector<Tag> tags{
      {254, 4, 1, u32({0})},
      {256, 4, 1, u32({kWidth})},
      {257, 4, 1, u32({kHeight})},
      {258, 3, 3, u16({16, 16, 16})},
      {259, 3, 1, u16({uint16_t(jxl ? 52546 : 1)})},
      {262, 3, 1, u16({34892})},
      {271, 2, 6, ascii("Apple")},
      {272, 2, 5, ascii("Test")},
      {274, 3, 1, u16({1})},
      {277, 3, 1, u16({3})},
      {284, 3, 1, u16({1})},
      {322, 4, 1, u32({kTileW})},
      {323, 4, 1, u32({kTileH})},
      {324, 4, uint32_t(offsets.size()), u32(offsets)},
      {325, 4, uint32_t(counts.size()), u32(counts)},
      {50706, 1, 4, QByteArray("\x01\x07\x00\x00", 4)},
      {50708, 2, 11, ascii("Apple Test")},
      {50717, 4, 1, u32({65535})},
      {50721, 10, 9, colorMatrix},
      {50728, 5, 3, u32({1, 1, 1, 1, 1, 1})},
      {50778, 3, 1, u16({21})},
  };
  out.append(data);
  const uint32_t ifd = uint32_t(out.size());
  // Values over 4 bytes go after the IFD.
  uint32_t extra = ifd + 2 + uint32_t(tags.size()) * 12 + 4;
  QByteArray entries = u16({uint16_t(tags.size())}), values;
  for (const Tag& t : tags) {
    entries += u16({t.tag, t.type}) + u32({t.count});
    if (t.data.size() <= 4) {
      entries += t.data + QByteArray(4 - t.data.size(), '\0');
    } else {
      entries += u32({extra + uint32_t(values.size())});
      values += t.data;
      if (values.size() % 2) values.append('\0');
    }
  }
  out.append(entries).append(u32({0})).append(values);
  out.replace(4, 4, u32({ifd}));
  return out;
}

QString writeFile(const QTemporaryDir& dir, const QString& name,
                  const QByteArray& bytes) {
  const QString path = dir.filePath(name);
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size())
    return {};
  return path;
}

}  // namespace

void TestJxlDng::testDecodesLikeUncompressed() {
  QVERIFY(photon::jxldng::available());
  QTemporaryDir dir;
  const QString plainPath = writeFile(dir, "plain.dng", writeDng(false));
  const QString jxlPath = writeFile(dir, "jxl.DNG", writeDng(true));
  QVERIFY(!plainPath.isEmpty() && !jxlPath.isEmpty());

  // LibRaw alone reads the metadata but not the pixels.
  auto bare = std::make_unique<LibRaw>();
  QCOMPARE(bare->open_file(jxlPath.toLocal8Bit().constData()), LIBRAW_SUCCESS);
  QVERIFY(bare->unpack() != LIBRAW_SUCCESS);

  auto plain = std::make_unique<LibRaw>();
  auto viaJxl = std::make_unique<LibRaw>();
  photon::raw::configureDevelopDecode(*plain);
  photon::raw::configureDevelopDecode(*viaJxl);
  QByteArray plainBuffer, jxlBuffer;
  QCOMPARE(photon::raw::openFile(*plain, plainPath, plainBuffer),
           LIBRAW_SUCCESS);
  QVERIFY(plainBuffer.isEmpty());
  QCOMPARE(photon::raw::openFile(*viaJxl, jxlPath, jxlBuffer), LIBRAW_SUCCESS);
  QVERIFY(!jxlBuffer.isEmpty());
  QCOMPARE(photon::raw::unpack(*plain, plainBuffer), LIBRAW_SUCCESS);
  QCOMPARE(photon::raw::unpack(*viaJxl, jxlBuffer), LIBRAW_SUCCESS);
  QVERIFY(jxlBuffer.isEmpty());  // freed once unpacked; processing below must
                                 // not need it
  QCOMPARE(viaJxl->imgdata.sizes.width, kWidth);
  QCOMPARE(viaJxl->imgdata.sizes.height, kHeight);
  // The raw values are the ones written, edge tiles included.
  const auto* raw = viaJxl->imgdata.rawdata.color4_image;
  QVERIFY(raw);
  const int pitch = viaJxl->imgdata.sizes.raw_width;
  for (int y = 0; y < kHeight; y += 7)
    for (int x = 0; x < kWidth; x += 5)
      for (int c = 0; c < 3; ++c)
        QCOMPARE(raw[size_t(y) * pitch + x][c], sample(x, y, c));
  QCOMPARE(raw[size_t(kHeight - 1) * pitch + kWidth - 1][2],
           sample(kWidth - 1, kHeight - 1, 2));
  QCOMPARE(plain->dcraw_process(), LIBRAW_SUCCESS);
  QCOMPARE(viaJxl->dcraw_process(), LIBRAW_SUCCESS);

  int error = 0;
  libraw_processed_image_t* a = plain->dcraw_make_mem_image(&error);
  libraw_processed_image_t* b = viaJxl->dcraw_make_mem_image(&error);
  QVERIFY(a && b);
  QCOMPARE(b->width, a->width);
  QCOMPARE(b->height, a->height);
  QCOMPARE(b->data_size, a->data_size);
  QVERIFY(std::memcmp(a->data, b->data, a->data_size) == 0);
  LibRaw::dcraw_clear_mem(a);
  LibRaw::dcraw_clear_mem(b);
}

void TestJxlDng::testOtherFilesUntouched() {
  QTemporaryDir dir;
  QString error;
  QVERIFY(photon::jxldng::uncompressed(
              writeFile(dir, "plain.dng", writeDng(false)), &error)
              .isEmpty());
  QVERIFY(error.isEmpty());
  // Not a DNG at all.
  QVERIFY(photon::jxldng::uncompressed(writeFile(dir, "x.dng", "not a tiff"),
                                       &error)
              .isEmpty());
  QVERIFY(error.isEmpty());
  // A JPEG XL DNG with a corrupt tile: an error, no buffer.
  QByteArray broken = writeDng(true);
  broken.replace(8, 16, QByteArray(16, '\x55'));
  QVERIFY(
      photon::jxldng::uncompressed(writeFile(dir, "broken.dng", broken), &error)
          .isEmpty());
  QVERIFY(!error.isEmpty());
}

// LibRaw ignores half_size on linear DNGs; ensureHalfSize halves them like
// mosaic RAWs (2x2 average), and leaves an already halved image alone.
void TestJxlDng::testHalfSizeLinear() {
  QTemporaryDir dir;
  const QString path = writeFile(dir, "plain.dng", writeDng(false));
  auto decode = [&](bool half) {
    auto lr = std::make_unique<LibRaw>();
    photon::raw::configureDevelopDecode(*lr);
    lr->imgdata.params.half_size = half ? 1 : 0;
    QByteArray buffer;
    int error = 0;
    libraw_processed_image_t* image = nullptr;
    if (photon::raw::openFile(*lr, path, buffer) == LIBRAW_SUCCESS &&
        lr->unpack() == LIBRAW_SUCCESS && lr->dcraw_process() == LIBRAW_SUCCESS)
      image = lr->dcraw_make_mem_image(&error);
    photon::raw::ensureHalfSize(*lr, image);
    photon::raw::ensureHalfSize(*lr, image);  // already half: unchanged
    return image;
  };
  libraw_processed_image_t* full = decode(false);
  libraw_processed_image_t* half = decode(true);
  QVERIFY(full && half);
  QCOMPARE(int(full->width), kWidth);
  QCOMPARE(int(half->width), kWidth / 2);
  QCOMPARE(int(half->height), kHeight / 2);
  QCOMPARE(half->data_size, unsigned(kWidth / 2 * (kHeight / 2) * 6));
  const auto* f = reinterpret_cast<const uint16_t*>(full->data);
  const auto* h = reinterpret_cast<const uint16_t*>(half->data);
  for (int y = 0; y < kHeight / 2; y += 3)
    for (int x = 0; x < kWidth / 2; x += 5)
      for (int c = 0; c < 3; ++c) {
        auto at = [&](int yy, int xx) {
          return int(f[(size_t(yy) * kWidth + xx) * 3 + c]);
        };
        const int mean = (at(2 * y, 2 * x) + at(2 * y, 2 * x + 1) +
                          at(2 * y + 1, 2 * x) + at(2 * y + 1, 2 * x + 1) + 2) /
                         4;
        QCOMPARE(int(h[(size_t(y) * (kWidth / 2) + x) * 3 + c]), mean);
      }
  LibRaw::dcraw_clear_mem(full);
  LibRaw::dcraw_clear_mem(half);
}

QTEST_MAIN(TestJxlDng)
#include "tst_JxlDng.moc"

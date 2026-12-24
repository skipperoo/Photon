#include "JxlDng.h"

#include <QFile>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

#if PHOTON_JXL
#include <jxl/decode.h>
#include <jxl/decode_cxx.h>
#endif

namespace photon::jxldng {

#if PHOTON_JXL

namespace {

constexpr uint16_t kCompressionJxl = 52546;

// Classic TIFF (DNG is never BigTIFF), read with seeks: only the header and
// IFDs are touched until a JPEG XL raw IFD is found.
class Tiff {
 public:
  explicit Tiff(QFile& file) : m_file(file) {}

  bool open() {
    uint8_t header[8];
    if (!readAt(0, header, 8)) return false;
    if (header[0] == 'I' && header[1] == 'I')
      m_little = true;
    else if (header[0] == 'M' && header[1] == 'M')
      m_little = false;
    else
      return false;
    return value(header + 2, 2) == 42;
  }

  uint32_t firstIfd() {
    uint8_t bytes[4];
    return readAt(4, bytes, 4) ? value(bytes, 4) : 0;
  }

  bool readAt(qint64 offset, uint8_t* out, qint64 size) {
    return m_file.seek(offset) &&
           m_file.read(reinterpret_cast<char*>(out), size) == size;
  }

  uint32_t value(const uint8_t* bytes, int size) const {
    uint32_t v = 0;
    for (int i = 0; i < size; ++i)
      v |= uint32_t(bytes[m_little ? i : size - 1 - i]) << (8 * i);
    return v;
  }

  void put(uint8_t* bytes, uint32_t v, int size) const {
    for (int i = 0; i < size; ++i)
      bytes[m_little ? i : size - 1 - i] = uint8_t(v >> (8 * i));
  }

  bool little() const { return m_little; }

 private:
  QFile& m_file;
  bool m_little = true;
};

struct Entry {
  qint64 position = 0;  // of the 12-byte entry
  uint16_t type = 0;
  uint32_t count = 0;
  qint64 valueOffset = 0;  // inline (position + 8) when it fits 4 bytes
};

int typeSize(uint16_t type) {
  switch (type) {
    case 3:
      return 2;
    case 4:
    case 13:
      return 4;
    default:
      return 1;
  }
}

struct RawIfd {
  Entry compression, bitsPerSample, offsets, byteCounts;
  uint32_t width = 0, height = 0, tileWidth = 0, tileHeight = 0, samples = 1;
};

std::vector<uint32_t> readValues(Tiff& tiff, const Entry& e) {
  const int size = typeSize(e.type);
  if ((e.type != 3 && e.type != 4 && e.type != 13) || e.count == 0 ||
      e.count > (1u << 20))
    return {};
  std::vector<uint8_t> bytes(size_t(e.count) * size);
  if (!tiff.readAt(e.valueOffset, bytes.data(), qint64(bytes.size())))
    return {};
  std::vector<uint32_t> values(e.count);
  for (uint32_t i = 0; i < e.count; ++i)
    values[i] = tiff.value(bytes.data() + size_t(i) * size, size);
  return values;
}

// Depth-first over IFD chains and SubIFDs: the first full-resolution IFD
// (NewSubFileType 0) compressed with JPEG XL.
bool findJxlIfd(Tiff& tiff, uint32_t offset, int depth, RawIfd& out) {
  for (int chain = 0; offset != 0 && chain < 16 && depth < 4; ++chain) {
    uint8_t countBytes[2];
    if (!tiff.readAt(offset, countBytes, 2)) return false;
    const uint32_t count = tiff.value(countBytes, 2);
    std::vector<uint8_t> entries(size_t(count) * 12 + 4);
    if (count == 0 ||
        !tiff.readAt(offset + 2, entries.data(), qint64(entries.size())))
      return false;
    RawIfd ifd;
    uint32_t subfileType = 0, rowsPerStrip = 0, compression = 0;
    std::vector<uint32_t> subIfds;
    for (uint32_t i = 0; i < count; ++i) {
      const uint8_t* p = entries.data() + size_t(i) * 12;
      Entry e;
      e.position = offset + 2 + qint64(i) * 12;
      e.type = uint16_t(tiff.value(p + 2, 2));
      e.count = tiff.value(p + 4, 4);
      e.valueOffset = qint64(e.count) * typeSize(e.type) <= 4
                          ? e.position + 8
                          : tiff.value(p + 8, 4);
      const uint32_t first =
          e.type == 3 ? tiff.value(p + 8, 2) : tiff.value(p + 8, 4);
      switch (tiff.value(p, 2)) {
        case 254:
          subfileType = first;
          break;
        case 256:
          ifd.width = first;
          break;
        case 257:
          ifd.height = first;
          break;
        case 258:
          ifd.bitsPerSample = e;
          break;
        case 259:
          ifd.compression = e;
          compression = first;
          break;
        case 273:
        case 324:
          ifd.offsets = e;
          break;
        case 277:
          ifd.samples = first;
          break;
        case 278:
          rowsPerStrip = first;
          break;
        case 279:
        case 325:
          ifd.byteCounts = e;
          break;
        case 322:
          ifd.tileWidth = first;
          break;
        case 323:
          ifd.tileHeight = first;
          break;
        case 330:
          subIfds = readValues(tiff, e);
          break;
        default:
          break;
      }
    }
    if (compression == kCompressionJxl && subfileType == 0) {
      if (ifd.tileWidth == 0) {  // strips: one tile column
        ifd.tileWidth = ifd.width;
        ifd.tileHeight =
            rowsPerStrip ? std::min(rowsPerStrip, ifd.height) : ifd.height;
      }
      out = ifd;
      return true;
    }
    for (uint32_t sub : subIfds)
      if (findJxlIfd(tiff, sub, depth + 1, out)) return true;
    offset = tiff.value(entries.data() + size_t(count) * 12, 4);
  }
  return false;
}

// One tile's JPEG XL codestream to 16-bit samples (the codestream's own
// integer range, as the DNG's WhiteLevel expects) in the file's byte order,
// tileWidth x tileHeight, edge tiles zero-padded.
bool decodeTile(const uint8_t* data, size_t size, const RawIfd& ifd,
                bool little, uint8_t* out, QString& error) {
  JxlDecoderPtr decoder = JxlDecoderMake(nullptr);
  if (JxlDecoderSubscribeEvents(decoder.get(),
                                JXL_DEC_BASIC_INFO | JXL_DEC_FULL_IMAGE) !=
          JXL_DEC_SUCCESS ||
      JxlDecoderSetKeepOrientation(decoder.get(), JXL_TRUE) !=
          JXL_DEC_SUCCESS ||
      JxlDecoderSetInput(decoder.get(), data, size) != JXL_DEC_SUCCESS) {
    error = QStringLiteral("libjxl setup failed");
    return false;
  }
  JxlDecoderCloseInput(decoder.get());
  JxlBasicInfo info{};
  const JxlPixelFormat format{ifd.samples, JXL_TYPE_UINT16,
                              little ? JXL_LITTLE_ENDIAN : JXL_BIG_ENDIAN, 0};
  std::vector<uint8_t> pixels;
  for (;;) {
    switch (JxlDecoderProcessInput(decoder.get())) {
      case JXL_DEC_BASIC_INFO:
        if (JxlDecoderGetBasicInfo(decoder.get(), &info) != JXL_DEC_SUCCESS ||
            info.num_color_channels != ifd.samples ||
            info.xsize > ifd.tileWidth || info.ysize > ifd.tileHeight) {
          error = QStringLiteral("unexpected JPEG XL tile (%1 channels, %2x%3)")
                      .arg(info.num_color_channels)
                      .arg(info.xsize)
                      .arg(info.ysize);
          return false;
        }
        break;
      case JXL_DEC_NEED_IMAGE_OUT_BUFFER: {
        const JxlBitDepth depth{JXL_BIT_DEPTH_FROM_CODESTREAM, 0, 0};
        JxlDecoderSetImageOutBitDepth(decoder.get(), &depth);
        pixels.resize(size_t(info.xsize) * info.ysize * ifd.samples * 2);
        if (JxlDecoderSetImageOutBuffer(decoder.get(), &format, pixels.data(),
                                        pixels.size()) != JXL_DEC_SUCCESS) {
          error = QStringLiteral("libjxl output buffer refused");
          return false;
        }
        break;
      }
      case JXL_DEC_FULL_IMAGE:
        break;
      case JXL_DEC_SUCCESS: {
        const size_t rowBytes = size_t(info.xsize) * ifd.samples * 2;
        const size_t tileRowBytes = size_t(ifd.tileWidth) * ifd.samples * 2;
        for (uint32_t y = 0; y < info.ysize; ++y)
          std::memcpy(out + y * tileRowBytes, pixels.data() + y * rowBytes,
                      rowBytes);
        return true;
      }
      default:
        error = QStringLiteral("corrupt JPEG XL tile");
        return false;
    }
  }
}

}  // namespace

bool available() { return true; }

QByteArray uncompressed(const QString& path, QString* error) {
  if (!path.endsWith(QLatin1String(".dng"), Qt::CaseInsensitive)) return {};
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  Tiff tiff(file);
  RawIfd ifd;
  if (!tiff.open() || !findJxlIfd(tiff, tiff.firstIfd(), 0, ifd)) return {};

  auto fail = [&](const QString& message) {
    if (error) *error = message;
    return QByteArray();
  };
  const std::vector<uint32_t> offsets = readValues(tiff, ifd.offsets);
  const std::vector<uint32_t> counts = readValues(tiff, ifd.byteCounts);
  const uint32_t across =
      ifd.tileWidth ? (ifd.width + ifd.tileWidth - 1) / ifd.tileWidth : 0;
  const uint32_t down =
      ifd.tileHeight ? (ifd.height + ifd.tileHeight - 1) / ifd.tileHeight : 0;
  if (ifd.samples < 1 || ifd.samples > 4 || across == 0 || down == 0 ||
      offsets.size() != size_t(across) * down ||
      counts.size() != offsets.size() || ifd.offsets.type != 4 ||
      ifd.byteCounts.type != 4)
    return fail(QStringLiteral("unsupported JPEG XL DNG layout"));

  const qint64 tileBytes =
      qint64(ifd.tileWidth) * ifd.tileHeight * ifd.samples * 2;
  const qint64 fileSize = file.size();
  const qint64 total = fileSize + tileBytes * qint64(offsets.size());
  if (total > 0xffffffffLL)
    return fail(QStringLiteral("JPEG XL DNG too large"));
  for (size_t i = 0; i < offsets.size(); ++i)
    if (qint64(offsets[i]) + counts[i] > fileSize)
      return fail(QStringLiteral("JPEG XL tile outside the file"));

  QByteArray buffer;
  try {
    buffer.resize(total);
  } catch (const std::bad_alloc&) {
    return fail(QStringLiteral("out of memory"));
  }
  if (buffer.size() != total || !file.seek(0) ||
      file.read(buffer.data(), fileSize) != fileSize)
    return fail(QStringLiteral("cannot read the file"));
  auto* bytes = reinterpret_cast<uint8_t*>(buffer.data());

  // Tiles in parallel; libjxl's own threads would idle on these small images.
  std::atomic<size_t> next{0};
  std::atomic<bool> failed{false};
  QString tileError;
  std::atomic_flag errorTaken = ATOMIC_FLAG_INIT;
  auto worker = [&] {
    QString message;
    for (size_t i; !failed && (i = next++) < offsets.size();) {
      if (!decodeTile(bytes + offsets[i], counts[i], ifd, tiff.little(),
                      bytes + fileSize + tileBytes * qint64(i), message)) {
        failed = true;
        if (!errorTaken.test_and_set()) tileError = message;
      }
    }
  };
  const int threads = std::clamp(int(std::thread::hardware_concurrency()), 1,
                                 int(std::min<size_t>(offsets.size(), 16)));
  std::vector<std::thread> pool;
  for (int t = 1; t < threads; ++t) pool.emplace_back(worker);
  worker();
  for (std::thread& thread : pool) thread.join();
  if (failed) return fail(tileError);

  // The IFD now describes uncompressed 16-bit tiles appended after the file.
  for (size_t i = 0; i < offsets.size(); ++i) {
    tiff.put(bytes + ifd.offsets.valueOffset + 4 * i,
             uint32_t(fileSize + tileBytes * qint64(i)), 4);
    tiff.put(bytes + ifd.byteCounts.valueOffset + 4 * i, uint32_t(tileBytes),
             4);
  }
  tiff.put(bytes + ifd.compression.valueOffset, 1, 2);
  if (ifd.bitsPerSample.type == 3)
    for (uint32_t s = 0; s < ifd.bitsPerSample.count; ++s)
      tiff.put(bytes + ifd.bitsPerSample.valueOffset + 2 * s, 16, 2);
  return buffer;
}

#else

bool available() { return false; }

QByteArray uncompressed(const QString&, QString*) { return {}; }

#endif

}  // namespace photon::jxldng

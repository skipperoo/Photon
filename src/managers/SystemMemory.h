#pragma once

#include <algorithm>
#include <cstdint>

#include <QSemaphore>
#include <QThread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX  // windows.h would turn std::min / std::max into macros
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace photon {

// Physical RAM in bytes, 0 when unknown.
inline std::uint64_t totalMemoryBytes() {
#ifdef _WIN32
  MEMORYSTATUSEX status{};
  status.dwLength = sizeof(status);
  return GlobalMemoryStatusEx(&status) ? status.ullTotalPhys : 0;
#elif defined(_SC_PHYS_PAGES)
  const long pages = sysconf(_SC_PHYS_PAGES);
  const long pageSize = sysconf(_SC_PAGESIZE);
  return pages > 0 && pageSize > 0 ? std::uint64_t(pages) * std::uint64_t(pageSize) : 0;
#else
  return 0;
#endif
}

// Full RAW decodes + develops in the background (Library previews, rendered
// thumbnails) take ~0.5-2 GB each: one slot per ~3 GB of RAM, at most half the
// cores. Shared by every pool, so a phone never runs two at once.
class HeavyDecodeSlot {
 public:
  HeavyDecodeSlot() { gate().acquire(); }
  ~HeavyDecodeSlot() { gate().release(); }
  HeavyDecodeSlot(const HeavyDecodeSlot&) = delete;
  HeavyDecodeSlot& operator=(const HeavyDecodeSlot&) = delete;

  static int count() {
    const std::uint64_t ram = totalMemoryBytes();
    const int byMemory = ram == 0 ? 64 : int(ram / (3ull << 30));
    return std::max(1, std::min(QThread::idealThreadCount() / 2, byMemory));
  }

 private:
  static QSemaphore& gate() {
    static QSemaphore semaphore(count());
    return semaphore;
  }
};

}  // namespace photon

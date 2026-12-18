#pragma once

#include <QByteArray>
#include <QtGlobal>

#if defined(Q_OS_LINUX)  // Android too
#include <unistd.h>
#elif defined(Q_OS_DARWIN)
#include <sys/sysctl.h>
#elif defined(Q_OS_WIN)
#include <windows.h>
#endif

namespace photon {

// Physical memory in bytes (0 when unknown).
inline quint64 physicalMemory() {
#if defined(Q_OS_LINUX)
  const long pages = sysconf(_SC_PHYS_PAGES), size = sysconf(_SC_PAGE_SIZE);
  return pages > 0 && size > 0 ? quint64(pages) * quint64(size) : 0;
#elif defined(Q_OS_DARWIN)
  quint64 bytes = 0;
  size_t len = sizeof(bytes);
  return sysctlbyname("hw.memsize", &bytes, &len, nullptr, 0) == 0 ? bytes : 0;
#elif defined(Q_OS_WIN)
  MEMORYSTATUSEX s;
  s.dwLength = sizeof(s);
  return GlobalMemoryStatusEx(&s) ? quint64(s.ullTotalPhys) : 0;
#else
  return 0;
#endif
}

// Devices sold with less than 4 GB (they report under ~3.5 GiB; a "4 GB"
// phone reports about 3.7): the AI masks use their small models there.
// PHOTON_LOW_MEMORY=1 / 0 forces it either way.
inline bool lowMemoryDevice() {
  const QByteArray forced = qgetenv("PHOTON_LOW_MEMORY");
  if (!forced.isEmpty()) return forced == "1";
  const quint64 bytes = physicalMemory();
  return bytes > 0 && bytes < quint64(3584) * 1024 * 1024;
}

}  // namespace photon

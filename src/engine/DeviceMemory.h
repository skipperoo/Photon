#pragma once

#include <QByteArray>
#include <QtGlobal>

#if defined(Q_OS_LINUX)  // Android too
#include <unistd.h>
#elif defined(Q_OS_DARWIN)
#include <mach/mach.h>
#include <sys/sysctl.h>
#ifdef Q_OS_IOS
#include <os/proc.h>
#endif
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

// The app's memory as the system counts it against its limit (Darwin's
// physical footprint; 0 elsewhere): for diagnostics on iOS.
inline quint64 appFootprint() {
#if defined(Q_OS_DARWIN)
  task_vm_info_data_t info;
  mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
  return task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) ==
                 KERN_SUCCESS
             ? quint64(info.phys_footprint)
             : 0;
#else
  return 0;
#endif
}

// Devices sold with less than 4 GB (they report under ~3.5 GiB; a "4 GB"
// phone reports about 3.7): the AI masks use their small models there.
// iOS ends an app far below the physical memory (about 3 GB on a 4 GB
// iPhone), so there the app's own limit counts: what is left at the first
// call, early at startup. PHOTON_LOW_MEMORY=1 / 0 forces it either way.
inline bool lowMemoryDevice() {
  const QByteArray forced = qgetenv("PHOTON_LOW_MEMORY");
  if (!forced.isEmpty()) return forced == "1";
#ifdef Q_OS_IOS
  static const quint64 bytes = os_proc_available_memory();
#else
  const quint64 bytes = physicalMemory();
#endif
  return bytes > 0 && bytes < quint64(3584) * 1024 * 1024;
}

}  // namespace photon

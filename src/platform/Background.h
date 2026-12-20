#pragma once

#include <QString>
#include <functional>
#include <memory>

// Long jobs that must survive the app leaving the foreground (iOS suspends
// an app a few seconds after the screen locks), and the GPU rule that goes
// with it. Everything here is a no-op off iOS.
namespace photon::background {

// iOS refuses GPU work (Metal, so MoltenVK and ncnn's Vulkan) from an app in
// the background: the compute paths use the CPU while this is false.
bool gpuAllowed();
// Called by main.cpp on application state changes.
void setForeground(bool foreground);

// Held for the length of a job (RAII). iOS 26+: a continued-processing task
// (the system shows `title` and the progress until it ends, also with the
// screen locked); older iOS, or when the system refuses it: a background
// task (about 30 s more after leaving the app). `progress` (0..1) is read
// about once a second, on the main thread; `cancel` runs (on any thread) when
// the user stops the job from the system's progress view.
class Activity {
 public:
  Activity(const QString& title, std::function<double()> progress,
           std::function<void()> cancel = {});
  ~Activity();
  Activity(const Activity&) = delete;
  Activity& operator=(const Activity&) = delete;

 private:
  struct Impl;
  std::unique_ptr<Impl> d;
};

}  // namespace photon::background

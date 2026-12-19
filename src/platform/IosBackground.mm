#include "Background.h"

#include <algorithm>
#include <atomic>
#include <memory>

#import <BackgroundTasks/BackgroundTasks.h>
#import <UIKit/UIKit.h>

#include "../managers/LogManager.h"

namespace photon::background {

namespace {

std::atomic<bool> s_foreground{true};
std::atomic<int> s_jobCounter{0};

void log(const QString& msg, LogLevel level = PHOTON_INFO) {
  LogManager::instance()->log(QStringLiteral("[ IosBackground.mm ] - ") + msg, level);
}

// What the system's blocks share with the Activity (they may outlive it).
struct State {
  std::function<double()> progress;
  std::function<void()> cancel;
  std::atomic<bool> finished{false};
  UIBackgroundTaskIdentifier backgroundTask = UIBackgroundTaskInvalid;
  BGTask* task = nil;  // the continued-processing task, once started
  dispatch_source_t timer = nil;
};

void endBackgroundTask(const std::shared_ptr<State>& s) {
  if (s->backgroundTask == UIBackgroundTaskInvalid) return;
  [[UIApplication sharedApplication] endBackgroundTask:s->backgroundTask];
  s->backgroundTask = UIBackgroundTaskInvalid;
}

}  // namespace

bool gpuAllowed() { return s_foreground.load(); }
void setForeground(bool foreground) { s_foreground = foreground; }

struct Activity::Impl {
  std::shared_ptr<State> state = std::make_shared<State>();
};

Activity::Activity(const QString& title, std::function<double()> progress,
                   std::function<void()> cancel)
    : d(std::make_unique<Impl>()) {
  std::shared_ptr<State> s = d->state;
  s->progress = std::move(progress);
  s->cancel = std::move(cancel);
  NSString* nsTitle = title.toNSString();
  dispatch_async(dispatch_get_main_queue(), ^{
    if (s->finished) return;
    // The fallback: a little more time after the app leaves the foreground.
    s->backgroundTask = [[UIApplication sharedApplication]
        beginBackgroundTaskWithName:nsTitle
                  expirationHandler:^{ endBackgroundTask(s); }];
#if defined(__IPHONE_26_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= __IPHONE_26_0
    if (@available(iOS 26.0, *)) {
      // A unique identifier under the Info.plist's wildcard (one
      // registration per identifier and process). Read from the plist, not
      // built from the bundle id: sideloading tools change the bundle id only.
      NSString* prefix = nil;
      for (NSString* id in [[NSBundle mainBundle]
               objectForInfoDictionaryKey:@"BGTaskSchedulerPermittedIdentifiers"]) {
        if ([id hasSuffix:@".*"]) prefix = [id substringToIndex:id.length - 1];
      }
      NSString* ident = [NSString stringWithFormat:@"%@%d", prefix ?: @"", ++s_jobCounter];
      BGTaskScheduler* scheduler = [BGTaskScheduler sharedScheduler];
      const BOOL registered = prefix && [scheduler
          registerForTaskWithIdentifier:ident
                             usingQueue:dispatch_get_main_queue()
                          launchHandler:^(BGTask* task) {
                            if (s->finished) {
                              [task setTaskCompletedWithSuccess:YES];
                              return;
                            }
                            s->task = task;
                            BGContinuedProcessingTask* job = (BGContinuedProcessingTask*)task;
                            job.progress.totalUnitCount = 1000;
                            task.expirationHandler = ^{
                              // The user stopped it (or the system had to).
                              log(QStringLiteral("background job stopped by the system"),
                                  PHOTON_WARNING);
                              if (s->cancel && !s->finished) s->cancel();
                            };
                            s->timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0,
                                                              dispatch_get_main_queue());
                            dispatch_source_set_timer(s->timer, DISPATCH_TIME_NOW,
                                                      NSEC_PER_SEC, NSEC_PER_SEC / 4);
                            dispatch_source_set_event_handler(s->timer, ^{
                              if (s->finished) return;
                              const double p = s->progress ? s->progress() : 0.0;
                              job.progress.completedUnitCount =
                                  int64_t(1000.0 * std::clamp(p, 0.0, 1.0));
                            });
                            dispatch_resume(s->timer);
                          }];
      if (registered) {
        BGContinuedProcessingTaskRequest* request =
            [[BGContinuedProcessingTaskRequest alloc] initWithIdentifier:ident
                                                                   title:nsTitle
                                                                subtitle:@"Photon"];
        request.strategy = BGContinuedProcessingTaskRequestSubmissionStrategyFail;
        NSError* error = nil;
        if (![scheduler submitTaskRequest:request error:&error])
          log(QStringLiteral("continued processing refused: %1")
                  .arg(QString::fromNSString(error.localizedDescription)),
              PHOTON_WARNING);
      }
    }
#endif
  });
}

Activity::~Activity() {
  std::shared_ptr<State> s = d->state;
  s->finished = true;
  dispatch_async(dispatch_get_main_queue(), ^{
    if (s->timer) {
      dispatch_source_cancel(s->timer);
      s->timer = nil;
    }
    if (s->task) {
      [s->task setTaskCompletedWithSuccess:YES];
      s->task = nil;
    }
    endBackgroundTask(s);
  });
}

}  // namespace photon::background

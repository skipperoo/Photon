#include "AppIcon.h"

#import <UIKit/UIKit.h>

#include <QCoreApplication>
#include <QMetaObject>

#include "../managers/LogManager.h"

// The variants are the asset catalog's alternate icon sets "AppIcon-<id>"
// (Xcode lists them in Info.plist: ASSETCATALOG_COMPILER_INCLUDE_ALL_APPICON_ASSETS);
// the default "dark-p" is the primary icon (nil).
namespace photon::appicon {

static const QString kDefault = QStringLiteral("dark-p");

bool supported() {
  __block bool ok = false;
  auto ask = ^{ ok = UIApplication.sharedApplication.supportsAlternateIcons; };
  if (NSThread.isMainThread) ask();
  else dispatch_sync(dispatch_get_main_queue(), ask);
  return ok;
}

QString current() {
  __block NSString* name = nil;
  auto ask = ^{ name = UIApplication.sharedApplication.alternateIconName; };
  if (NSThread.isMainThread) ask();
  else dispatch_sync(dispatch_get_main_queue(), ask);
  if (!name || ![name hasPrefix:@"AppIcon-"]) return kDefault;
  return QString::fromNSString([name substringFromIndex:8]);
}

void set(const QString& id, std::function<void(bool)> done) {
  NSString* name = id == kDefault ? nil : [@"AppIcon-" stringByAppendingString:id.toNSString()];
  const QString wanted = id;
  dispatch_async(dispatch_get_main_queue(), ^{
    [UIApplication.sharedApplication
        setAlternateIconName:name
           completionHandler:^(NSError* error) {
             const bool ok = error == nil;
             QMetaObject::invokeMethod(qApp, [done, ok]() { done(ok); }, Qt::QueuedConnection);
             if (error)
               LogManager::instance()->log(
                   QStringLiteral("[ IosAppIcon.mm ] - could not set the icon %1: %2")
                       .arg(wanted, QString::fromNSString(error.localizedDescription)),
                   PHOTON_ERROR);
             else
               LogManager::instance()->log(QStringLiteral("[ IosAppIcon.mm ] - icon set to %1").arg(wanted),
                                           PHOTON_INFO);
           }];
  });
}

}  // namespace photon::appicon

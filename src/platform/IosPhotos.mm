#include "IosPhotos.h"

#include "../managers/LogManager.h"

#include <QDateTime>

#import <Photos/Photos.h>
#import <PhotosUI/PhotosUI.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

namespace {

void logPhotos(const QString& message, int level = photon::PHOTON_INFO) {
  photon::LogManager::instance()->log(QStringLiteral("[ IosPhotos.mm ] - ") + message, level);
}

UIViewController* topViewController() {
  UIViewController* root = nil;
  for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
    if (![scene isKindOfClass:UIWindowScene.class]) continue;
    for (UIWindow* window in static_cast<UIWindowScene*>(scene).windows) {
      if (window.isKeyWindow) root = window.rootViewController;
    }
  }
  while (root.presentedViewController) root = root.presentedViewController;
  return root;
}

// The original's type: its RAW when the asset has one, else its first image
// representation (the original HEIC / JPEG, listed first by fidelity).
NSString* originalType(NSItemProvider* provider) {
  for (NSString* identifier in provider.registeredTypeIdentifiers) {
    UTType* type = [UTType typeWithIdentifier:identifier];
    if (type && [type conformsToType:UTTypeRAWImage]) return identifier;
  }
  for (NSString* identifier in provider.registeredTypeIdentifiers) {
    UTType* type = [UTType typeWithIdentifier:identifier];
    if (type && [type conformsToType:UTTypeImage]) return identifier;
  }
  return nil;
}

}  // namespace

@interface PhotonPhotoPicker : NSObject <PHPickerViewControllerDelegate>
@property(nonatomic, copy) void (^completion)(NSArray<NSURL*>*);
@end

// The picker holds its delegate weakly: keep the active one alive here.
static PhotonPhotoPicker* s_activePicker = nil;

@implementation PhotonPhotoPicker

- (void)picker:(PHPickerViewController*)picker didFinishPicking:(NSArray<PHPickerResult*>*)results {
  [picker dismissViewControllerAnimated:YES completion:nil];
  void (^completion)(NSArray<NSURL*>*) = self.completion;
  s_activePicker = nil;
  logPhotos(QStringLiteral("picker finished: %1 item(s)").arg(int(results.count)));
  if (results.count == 0) {
    completion(@[]);
    return;
  }

  // A fresh folder per pick: the loaded files are temporary, so copy them;
  // the import copies them again into the library.
  NSFileManager* fm = NSFileManager.defaultManager;
  NSURL* base = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"PhotonImport"]
                           isDirectory:YES];
  [fm removeItemAtURL:base error:nil];

  NSMutableArray<NSURL*>* picked = [NSMutableArray array];
  NSLock* lock = [NSLock new];
  dispatch_group_t group = dispatch_group_create();
  for (PHPickerResult* result in results) {
    NSItemProvider* provider = result.itemProvider;
    NSString* type = originalType(provider);
    logPhotos(QStringLiteral("picked item types: %1, loading %2")
                  .arg(QString::fromNSString([provider.registeredTypeIdentifiers componentsJoinedByString:@" "]),
                       type ? QString::fromNSString(type) : QStringLiteral("nothing")));
    if (!type) continue;
    dispatch_group_enter(group);
    [provider loadFileRepresentationForTypeIdentifier:type
                                    completionHandler:^(NSURL* url, NSError* error) {
                                      if (url) {
                                        // Its own folder keeps the original name without collisions.
                                        NSURL* dir = [base URLByAppendingPathComponent:NSUUID.UUID.UUIDString
                                                                           isDirectory:YES];
                                        NSString* name = url.lastPathComponent;
                                        if (provider.suggestedName.length > 0 && url.pathExtension.length > 0)
                                          name = [provider.suggestedName
                                              stringByAppendingPathExtension:url.pathExtension];
                                        NSURL* target = [dir URLByAppendingPathComponent:name];
                                        NSError* copyError = nil;
                                        if ([fm createDirectoryAtURL:dir
                                                withIntermediateDirectories:YES
                                                                 attributes:nil
                                                                      error:&copyError] &&
                                            [fm copyItemAtURL:url toURL:target error:&copyError]) {
                                          [lock lock];
                                          [picked addObject:target];
                                          [lock unlock];
                                        } else {
                                          logPhotos(QStringLiteral("could not copy %1: %2")
                                                  .arg(QString::fromNSString(name),
                                                       QString::fromNSString(copyError.localizedDescription)),
                                              photon::PHOTON_WARNING);
                                        }
                                      } else {
                                        logPhotos(QStringLiteral("could not load a picked photo: %1")
                                                .arg(QString::fromNSString(error.localizedDescription)),
                                            photon::PHOTON_WARNING);
                                      }
                                      dispatch_group_leave(group);
                                    }];
  }
  dispatch_group_notify(group, dispatch_get_main_queue(), ^{
    completion(picked);
  });
}

@end

namespace photon::ios {

void pickPhotos(std::function<void(const QList<QUrl>&)> done) {
  UIViewController* top = topViewController();
  if (!top) {
    logPhotos(QStringLiteral("no view controller to show the photo picker"), photon::PHOTON_ERROR);
    done({});
    return;
  }
  PHPickerConfiguration* config = [PHPickerConfiguration new];
  config.selectionLimit = 0;  // any number
  config.filter = PHPickerFilter.imagesFilter;
  // Current: the original file (Compatible would transcode RAW / HEIC).
  config.preferredAssetRepresentationMode = PHPickerConfigurationAssetRepresentationModeCurrent;

  PhotonPhotoPicker* delegate = [PhotonPhotoPicker new];
  delegate.completion = ^(NSArray<NSURL*>* urls) {
    QList<QUrl> files;
    for (NSURL* url in urls) files << QUrl::fromLocalFile(QString::fromNSString(url.path));
    logPhotos(QStringLiteral("picked %1 photo(s) from the library").arg(files.size()));
    done(files);
  };
  s_activePicker = delegate;
  logPhotos(QStringLiteral("showing the photo picker"));
  PHPickerViewController* picker = [[PHPickerViewController alloc] initWithConfiguration:config];
  picker.delegate = delegate;
  [top presentViewController:picker animated:YES completion:nil];
}

static PHAuthorizationStatus authorization(PHAccessLevel level) {
  __block PHAuthorizationStatus status = [PHPhotoLibrary authorizationStatusForAccessLevel:level];
  if (status == PHAuthorizationStatusNotDetermined) {
    dispatch_semaphore_t answered = dispatch_semaphore_create(0);
    [PHPhotoLibrary requestAuthorizationForAccessLevel:level
                                               handler:^(PHAuthorizationStatus answer) {
                                                 status = answer;
                                                 dispatch_semaphore_signal(answered);
                                               }];
    dispatch_semaphore_wait(answered, DISPATCH_TIME_FOREVER);
  }
  return status;
}

static bool allowed(PHAuthorizationStatus s) {
  return s == PHAuthorizationStatusAuthorized || s == PHAuthorizationStatusLimited;
}

// The album with this title, created the first time. Nil when Photos refuses.
static PHAssetCollection* albumNamed(NSString* title) {
  PHFetchOptions* options = [PHFetchOptions new];
  options.predicate = [NSPredicate predicateWithFormat:@"title = %@", title];
  PHAssetCollection* album =
      [PHAssetCollection fetchAssetCollectionsWithType:PHAssetCollectionTypeAlbum
                                               subtype:PHAssetCollectionSubtypeAlbumRegular
                                               options:options].firstObject;
  if (album) return album;
  __block NSString* created = nil;
  NSError* failure = nil;
  [[PHPhotoLibrary sharedPhotoLibrary]
      performChangesAndWait:^{
        created = [PHAssetCollectionChangeRequest creationRequestForAssetCollectionWithTitle:title]
                      .placeholderForCreatedAssetCollection.localIdentifier;
      }
                      error:&failure];
  if (!created) return nil;
  return [PHAssetCollection fetchAssetCollectionsWithLocalIdentifiers:@[ created ] options:nil].firstObject;
}

bool addToPhotos(const QString& file, const QDateTime& taken, const QString& albumName,
                 QString* error) {
  // Reading the library is needed to find or create the album; without it
  // (or with it refused) the photo still goes to the library.
  const bool library = allowed(authorization(PHAccessLevelReadWrite));
  if (!library && !allowed(authorization(PHAccessLevelAddOnly))) {
    if (error) *error = QStringLiteral("Photon may not add to Photos (Settings > Privacy > Photos)");
    return false;
  }
  NSURL* url = [NSURL fileURLWithPath:file.toNSString()];
  const QString suffix = file.section(QLatin1Char('.'), -1).toLower();
  const bool video = suffix == QLatin1String("mp4") || suffix == QLatin1String("mov");
  const QString title = albumName.trimmed().isEmpty() ? QStringLiteral("Photon") : albumName.trimmed();
  PHAssetCollection* album = library ? albumNamed(title.toNSString()) : nil;
  NSDate* date = taken.isValid() ? taken.toNSDate() : nil;
  NSError* failure = nil;
  auto add = [&](PHAssetCollection* into) {
    NSError* e = nil;  // a local: ARC's write-back takes no captured variable
    const BOOL done = [[PHPhotoLibrary sharedPhotoLibrary]
      performChangesAndWait:^{
        PHAssetCreationRequest* request = [PHAssetCreationRequest creationRequestForAsset];
        [request addResourceWithType:video ? PHAssetResourceTypeVideo : PHAssetResourceTypePhoto
                             fileURL:url
                             options:nil];
        if (date) request.creationDate = date;  // the capture, not the export
        if (into && request.placeholderForCreatedAsset)
          [[PHAssetCollectionChangeRequest changeRequestForAssetCollection:into]
              addAssets:@[ request.placeholderForCreatedAsset ]];
      }
                      error:&e];
    if (!done) failure = e;
    return done;
  };
  BOOL ok = add(album);
  if (!ok && album) ok = add(nil);  // limited access may refuse the album: the photo still goes in
  if (!ok && error) *error = QString::fromNSString(failure.localizedDescription);
  if (ok && library && !album)
    LogManager::instance()->log(
        QStringLiteral("[ IosPhotos.mm ] - Added to Photos without the album %1 (Photos refused it)").arg(title),
        PHOTON_WARNING);
  return ok;
}

}  // namespace photon::ios

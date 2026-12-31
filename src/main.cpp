#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#include <sys/socket.h>
#endif

#include <clocale>
#include <csignal>
#ifndef PHOTON_NO_VULKAN  // iOS: Qt renders with Metal
#include <vulkan/vulkan.h>
#endif

#include <QCoreApplication>
#include <QApplication>
#include <QThreadPool>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QSettings>
#include <QStyleHints>
#include <QSysInfo>
#ifndef PHOTON_NO_VULKAN
#include <QVulkanFunctions>
#include <QVulkanInstance>
#endif
#include <QSocketNotifier>
#include <QTextStream>
#include <QThread>

#include <memory>

class QVulkanInstance;
#include <vector>

#include "components/RawViewport.h"
#include "components/MaskTexture.h"
#include "managers/AppStateManager.h"
#include "managers/CrashReporter.h"
#include "managers/EditVideoController.h"
#include "components/EditVideoPreview.h"
#include "managers/ExportManager.h"
#include "managers/PresetRender.h"
#include "managers/FileScanner.h"
#include "managers/LogManager.h"
#include "managers/SystemMemory.h"
#include "engine/DeviceMemory.h"
#include "platform/Background.h"
#include "managers/KeyTracker.h"
#include "managers/PresetManager.h"
#include "managers/PresetInstaller.h"
#include <QDesktopServices>
#include "platform/UrlScheme.h"
#include "managers/RemoteSession.h"
#ifdef PHOTON_HAS_REMOTE
#include "managers/RemoteServer.h"
#endif
#include "managers/PreviewManager.h"
#include "managers/ServiceManager.h"
#include "managers/SingleInstance.h"
#include "managers/ThumbnailImageProvider.h"
#include "managers/ThumbnailProvider.h"
#include "engine/Panorama.h"
#include "engine/HdrMerge.h"
#include "engine/AiDenoiser.h"
#include "components/ToneLutProvider.h"
#include "components/ToneMaskProvider.h"
#include "Version.h"

using namespace photon;

namespace {

QString cpuFeatures() {
  QStringList features;
#ifdef _WIN32
#ifdef PF_SSE4_2_INSTRUCTIONS_AVAILABLE
  if (IsProcessorFeaturePresent(PF_SSE4_2_INSTRUCTIONS_AVAILABLE))
    features << "sse4.2";
#endif
#ifdef PF_AVX_INSTRUCTIONS_AVAILABLE
  if (IsProcessorFeaturePresent(PF_AVX_INSTRUCTIONS_AVAILABLE))
    features << "avx";
#endif
#ifdef PF_AVX2_INSTRUCTIONS_AVAILABLE
  if (IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE))
    features << "avx2";
#endif
#elif defined(__x86_64__) || defined(__i386__)
  __builtin_cpu_init();
  if (__builtin_cpu_supports("sse4.2")) features << "sse4.2";
  if (__builtin_cpu_supports("avx")) features << "avx";
  if (__builtin_cpu_supports("avx2")) features << "avx2";
#endif
  return features.isEmpty() ? QStringLiteral("unknown") : features.join(", ");
}

QString totalMemory() {
  const std::uint64_t bytes = photon::totalMemoryBytes();
  return bytes == 0 ? QStringLiteral("unknown")
                    : QString("%1 GB").arg(double(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 1);
}

void logEnvironment(photon::LogManager* logManager,
                    AppStateManager* appState) {
  logManager->log(
      QString("[ App ] - Photon v%1 (%2), Qt %3")
          .arg(PHOTON_VERSION_STRING, PHOTON_GIT_COMMIT, qVersion()),
      PHOTON_INFO);
  logManager->log(
      QString("[ App ] - OS: %1 (%2), CPU features: %3, RAM: %4")
          .arg(QSysInfo::prettyProductName(),
               QSysInfo::currentCpuArchitecture(), cpuFeatures(),
               totalMemory()),
      PHOTON_INFO);
#ifdef Q_OS_IOS
  // iOS ends the app at its own limit, far below the RAM.
  logManager->log(QString("[ App ] - iOS memory available to the app: %1 MB, low-memory mode: %2")
                      .arg(os_proc_available_memory() / (1024 * 1024))
                      .arg(photon::lowMemoryDevice() ? "on" : "off"),
                  PHOTON_INFO);
#endif
  logManager->log(
      QString("[ App ] - GPUs: %1").arg(appState->availableGpus().join(", ")),
      PHOTON_INFO);
  logManager->log(
      QString("[ App ] - Crash reports: %1")
          .arg(photon::CrashReporter::crashDirectory()),
      PHOTON_INFO);
}

// --install-service, --remove-service, --stop-service, --service-status:
// no window; prints the service's status.
int runServiceCommand(int argc, char* argv[], const QString& action) {
  QCoreApplication app(argc, argv);
  QTextStream out(stdout);
  QTextStream err(stderr);
  if (!photon::ServiceManager::supported()) {
    err << "Photon: starting at login is not available on this system\n";
    return 2;
  }
  QString error;
  bool ok = true;
  if (action == QLatin1String("--install-service"))
    ok = photon::ServiceManager::install(&error);
  else if (action == QLatin1String("--remove-service"))
    ok = photon::ServiceManager::remove(&error);
  else if (action == QLatin1String("--stop-service"))
    ok = photon::ServiceManager::stop(&error);
  if (!ok) {
    err << "Photon: " << error << '\n';
    return 1;
  }
  // systemctl --no-block returns before the job ran.
  if (action != QLatin1String("--service-status")) QThread::msleep(800);
  out << photon::ServiceManager::describe(photon::ServiceManager::queryStatus()) << '\n';
  return 0;
}

#ifndef _WIN32
// SIGTERM (logout, systemctl stop) quits through the event loop, like Quit.
int g_sigtermFds[2] = {-1, -1};
void onSigterm(int) {
  const char c = 1;
  [[maybe_unused]] const auto n = ::write(g_sigtermFds[0], &c, 1);
}
#endif

}  // namespace

#ifndef PHOTON_NO_VULKAN
// Function pointer types for raw Vulkan discovery
typedef VkResult (VKAPI_PTR *PFN_vkCreateInstance_t)(const VkInstanceCreateInfo*,
                                           const VkAllocationCallbacks*,
                                           VkInstance*);
typedef VkResult (VKAPI_PTR *PFN_vkEnumeratePhysicalDevices_t)(VkInstance, uint32_t*,
                                                     VkPhysicalDevice*);
typedef void (VKAPI_PTR *PFN_vkGetPhysicalDeviceProperties_t)(
    VkPhysicalDevice, VkPhysicalDeviceProperties*);
typedef void (VKAPI_PTR *PFN_vkDestroyInstance_t)(VkInstance,
                                        const VkAllocationCallbacks*);
#endif

int main(int argc, char* argv[]) {

  // Enable RHI info and Vulkan logging
  // qputenv("QSG_INFO", "1");
  // qputenv("QSG_RHI_DEBUG", "1");
#ifndef PHOTON_NO_VULKAN
  qputenv("QSG_RHI_BACKEND", "vulkan");
#endif

  // Set basic app info early for QSettings
  QCoreApplication::setOrganizationName("Photon");
  QCoreApplication::setApplicationName("Photon");

  QStringList args;
  for (int i = 1; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
  for (const char* action : {"--install-service", "--remove-service", "--stop-service",
                             "--service-status"}) {
    if (args.contains(QLatin1String(action)))
      return runServiceCommand(argc, argv, QLatin1String(action));
  }
  // photon --render-preset: checks a preset and renders it on sample photos
  // (the community presets server), no window.
  if (args.contains(QLatin1String("--render-preset"))) return photon::presetrender::run(argc, argv);
  // photon --server: the tray, remote access on; started at login by the
  // service. On Windows this first process only supervises a child that
  // runs it, restarting it after a crash.
  const bool serverMode = args.contains(QLatin1String("--server"));
  if (serverMode && photon::ServiceManager::usesWatchdog() &&
      !args.contains(QLatin1String("--server-child"))) {
    QCoreApplication watchdogApp(argc, argv);
    return photon::ServiceManager::runWatchdog(
        {QStringLiteral("--server"), QStringLiteral("--server-child")});
  }

  // --- Aggressive GPU Selection ---
#ifndef PHOTON_NO_VULKAN
  {
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "Photon",
                       "Photon");
    QString preferredGpu =
        settings.value("performance/preferredGpu", "Auto").toString();

    if (preferredGpu != "Auto") {
#ifdef _WIN32
      HMODULE libvulkan = LoadLibraryA("vulkan-1.dll");
      if (libvulkan) {
        auto vkCreateInstance_ptr =
            (PFN_vkCreateInstance_t)GetProcAddress(libvulkan, "vkCreateInstance");
        auto vkEnumeratePhysicalDevices_ptr =
            (PFN_vkEnumeratePhysicalDevices_t)GetProcAddress(
                libvulkan, "vkEnumeratePhysicalDevices");
        auto vkGetPhysicalDeviceProperties_ptr =
            (PFN_vkGetPhysicalDeviceProperties_t)GetProcAddress(
                libvulkan, "vkGetPhysicalDeviceProperties");
        auto vkDestroyInstance_ptr =
            (PFN_vkDestroyInstance_t)GetProcAddress(libvulkan, "vkDestroyInstance");
#else
      void* libvulkan = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
      if (libvulkan) {
        auto vkCreateInstance_ptr =
            (PFN_vkCreateInstance_t)dlsym(libvulkan, "vkCreateInstance");
        auto vkEnumeratePhysicalDevices_ptr =
            (PFN_vkEnumeratePhysicalDevices_t)dlsym(
                libvulkan, "vkEnumeratePhysicalDevices");
        auto vkGetPhysicalDeviceProperties_ptr =
            (PFN_vkGetPhysicalDeviceProperties_t)dlsym(
                libvulkan, "vkGetPhysicalDeviceProperties");
        auto vkDestroyInstance_ptr =
            (PFN_vkDestroyInstance_t)dlsym(libvulkan, "vkDestroyInstance");
#endif

        if (vkCreateInstance_ptr && vkEnumeratePhysicalDevices_ptr &&
            vkGetPhysicalDeviceProperties_ptr && vkDestroyInstance_ptr) {
          VkInstance instance = VK_NULL_HANDLE;
          VkInstanceCreateInfo createInfo = {};
          createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;

          if (vkCreateInstance_ptr(&createInfo, nullptr, &instance) ==
              VK_SUCCESS) {
            uint32_t deviceCount = 0;
            vkEnumeratePhysicalDevices_ptr(instance, &deviceCount, nullptr);
            if (deviceCount > 0) {
              std::vector<VkPhysicalDevice> devices(deviceCount);
              vkEnumeratePhysicalDevices_ptr(instance, &deviceCount,
                                             devices.data());
              for (uint32_t i = 0; i < deviceCount; ++i) {
                VkPhysicalDeviceProperties props;
                vkGetPhysicalDeviceProperties_ptr(devices[i], &props);
                QString deviceName = QString::fromUtf8(props.deviceName);

                if (preferredGpu == deviceName) {
                  QByteArray idx = QByteArray::number(i);
                  qputenv("QSG_RHI_DEVICE_INDEX", idx);
                  qputenv("QT_VULKAN_DEVICE_INDEX", idx);

                  QByteArray deviceSelect =
                      QByteArray::number(props.vendorID, 16) + ":" +
                      QByteArray::number(props.deviceID, 16);
                  qputenv("MESA_VK_DEVICE_SELECT", deviceSelect);

                  if (deviceName.contains("NVIDIA", Qt::CaseInsensitive)) {
                    qputenv("__NV_PRIME_RENDER_OFFLOAD", "1");
                    qputenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia");
                    qputenv("__VK_LAYER_NV_optimus", "NVIDIA_only");
                    qputenv("QSG_RHI_PREFER_HIGH_PERFORMANCE_GPU", "1");
                  }
                  break;
                }
              }
            }
            vkDestroyInstance_ptr(instance, nullptr);
          }
        }
#ifdef _WIN32
        FreeLibrary(libvulkan);
#else
        dlclose(libvulkan);
#endif
      }
    }
  }
#endif

  // QApplication: the tray icon (KDE's and the fallback one) is built from widgets.
  // With a QApplication, KDE's platform theme also switches Qt Quick Controls
  // to its desktop style (other control sizes: thick progress bars). Keep the
  // style Qt picks for this platform otherwise.
#ifdef Q_OS_LINUX
  if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) QQuickStyle::setStyle("Fusion");
#endif
  QApplication app(argc, argv);
  // iOS: no GPU work once the app is in the background (Background.h).
  QObject::connect(&app, &QGuiApplication::applicationStateChanged, [](Qt::ApplicationState state) {
    photon::background::setForeground(state != Qt::ApplicationSuspended &&
                                      state != Qt::ApplicationHidden);
  });

  // One Photon per user. A later launch shows the running one's window; a
  // server started while the desktop app is open takes its place (the app
  // quits; the server opens its window).
  // A photon:// link (community presets) the desktop launched Photon with.
  QUrl launchUrl;
  for (const QString& a : args)
    if (a.startsWith(QLatin1String("photon://"))) launchUrl = QUrl(a);
  photon::SingleInstance instance;
  instance.setRole(serverMode ? "server" : "app");
  bool handedOver = false;
  if (const QByteArray running = photon::SingleInstance::send("ping", 500); !running.isNull()) {
    if (!serverMode) {
      if (!launchUrl.isEmpty()) photon::SingleInstance::send("open " + launchUrl.toEncoded());
      photon::SingleInstance::send("show");
      return 0;
    }
    if (running.startsWith("server")) {
      photon::LogManager::instance()->log(
          QStringLiteral("[ main.cpp ] - photon --server is already running (%1)")
              .arg(QString::fromUtf8(running)));
      return 0;
    }
    photon::SingleInstance::send("quit");
    for (int i = 0; i < 100 && !photon::SingleInstance::send("ping", 200).isNull(); ++i)
      QThread::msleep(100);
    handedOver = true;
  }
  instance.listen();
  QObject::connect(&instance, &photon::SingleInstance::quitRequested, &app,
                   &QCoreApplication::quit, Qt::QueuedConnection);
#ifndef _WIN32
  if (::socketpair(AF_UNIX, SOCK_STREAM, 0, g_sigtermFds) == 0) {
    auto* sigterm = new QSocketNotifier(g_sigtermFds[1], QSocketNotifier::Read, &app);
    QObject::connect(sigterm, &QSocketNotifier::activated, &app, [] {
      char c;
      [[maybe_unused]] const auto n = ::read(g_sigtermFds[1], &c, 1);
      photon::LogManager::instance()->log(QStringLiteral("[ main.cpp ] - SIGTERM: quitting"));
      QCoreApplication::quit();
    });
    std::signal(SIGTERM, onSigterm);
  }
#endif
  QThreadPool::globalInstance()->setStackSize(4 * 1024 * 1024);
  photon::CrashReporter::install();

  // Needed by OpenCL during panorama stitching!!
  std::setlocale(LC_NUMERIC, "C");

#ifndef PHOTON_NO_VULKAN
  QVulkanInstance vulkanInstance;
  vulkanInstance.setLayers({});
  if (!vulkanInstance.create()) {
    qWarning("Failed to create Vulkan instance");
  }

  QQuickWindow::setGraphicsApi(QSGRendererInterface::VulkanRhi);
  QVulkanInstance* const vulkan = &vulkanInstance;
#else
  QVulkanInstance* const vulkan = nullptr;
#endif

  QQmlApplicationEngine engine;

  ThumbnailProvider* thumbProvider = new ThumbnailProvider(&app);
  PresetManager* presetManager = new PresetManager(&app);
  photon::PreviewManager* previewManager = new photon::PreviewManager(&app);
  // Edited photos show their edited preview in the Library and filmstrip.
  QObject::connect(previewManager, &photon::PreviewManager::previewReady,
                   thumbProvider, &ThumbnailProvider::onPreviewReady);
  photon::ExportManager* exportManager = new photon::ExportManager(&app);
  auto* editVideo = new photon::EditVideoController(exportManager, &app);

  auto* appState = AppStateManager::instance();
  appState->setParent(&app);
  // The system's chrome (Android's status bar icons, Windows' title bar,
  // native dialogs) follows the app's own light/dark theme.
  const auto applyColorScheme = [appState]() {
    QGuiApplication::styleHints()->setColorScheme(
        appState->isDarkMode() ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
  };
  applyColorScheme();
  QObject::connect(appState, &AppStateManager::isDarkModeChanged, &app, applyColorScheme);
  // Project presets live in the open folder.
  presetManager->setProjectFolder(appState->currentFolder());
  QObject::connect(appState, &AppStateManager::currentFolderChanged, presetManager,
                   [appState, presetManager]() {
                     presetManager->setProjectFolder(appState->currentFolder());
                   });
  auto* logManager = photon::LogManager::instance();
  logManager->setParent(&app);

  const QString pendingCrash =
      photon::CrashReporter::takePendingCrashReport();
  if (!pendingCrash.isEmpty()) {
    logManager->log(
        QString("[ CrashReporter ] - Previous session crashed; report: %1")
            .arg(pendingCrash),
        PHOTON_WARNING);
  }
  logEnvironment(logManager, appState);

  engine.addImageProvider("thumbnail",
                          new ThumbnailImageProvider(thumbProvider));
  auto* toneLutProvider = new ToneLutProvider();
  engine.addImageProvider("tonelut", toneLutProvider);
  engine.addImageProvider("tonemask", new ToneMaskProvider());

  qmlRegisterSingletonType<AppStateManager>(
      "Main", 1, 0, "AppState", &AppStateManager::createQmlInstance);

  qmlRegisterSingletonInstance("Main", 1, 0, "Logger", logManager);
  auto *keyTracker = new KeyTracker(&app);
  auto *panorama = new photon::Panorama(&app);
  auto *hdrMerge = new HdrMerge(&app);
  qmlRegisterSingletonInstance("Main", 1, 0, "KeyTracker", keyTracker);
  auto* service = new photon::ServiceManager(serverMode, &app);
  qmlRegisterSingletonInstance("Main", 1, 0, "Service", service);
  // In the tray, closing the window keeps Photon running (Quit in the tray menu ends it).
  app.setQuitOnLastWindowClosed(!serverMode);
  qmlRegisterSingletonInstance("Main", 1, 0, "PresetManager", presetManager);
  auto* presetInstaller = new photon::PresetInstaller(presetManager, &app);
  qmlRegisterSingletonInstance("Main", 1, 0, "PresetInstaller", presetInstaller);
  // photon://preset/<id>: Android and iOS hand links to the URL handler; the
  // desktop passes them as an argument (to this launch, or to the running one).
  QDesktopServices::setUrlHandler(QStringLiteral("photon"), presetInstaller, "handleUrl");
  QObject::connect(&instance, &photon::SingleInstance::openRequested, presetInstaller,
                   &photon::PresetInstaller::handleUrl);
  if (!serverMode) photon::urlscheme::registerHandler();
  qmlRegisterSingletonInstance("Main", 1, 0, "PreviewManager", previewManager);
  qmlRegisterSingletonInstance("Main", 1, 0, "ExportManager", exportManager);
  qmlRegisterSingletonInstance("Main", 1, 0, "EditVideo", editVideo);
  qmlRegisterSingletonInstance("Main", 1, 0, "Panorama", panorama);
  qmlRegisterSingletonInstance("Main", 1, 0, "HdrMerge", hdrMerge);
  qmlRegisterType<RawViewport>("Main", 1, 0, "RawViewport");
  qmlRegisterType<EditVideoPreview>("Main", 1, 0, "EditVideoPreview");
  qmlRegisterType<MaskTexture>("Main", 1, 0, "MaskTexture");
  engine.rootContext()->setContextProperty("thumbnailProvider", thumbProvider);
  qmlRegisterType<FileScanner>("Main", 1, 0, "FileScanner");

  // Owned here, not by the application: locals are destroyed in reverse
  // order, so the remote server and session (its offscreen window, renderer
  // and the UI it created) go before the QML engine and the Vulkan instance.
  // As children of the application they outlived both, and quitting with a
  // remote session active crashed in the session's renderer teardown.
  const auto remote = std::make_unique<RemoteSession>(&engine, vulkan);
  qmlRegisterSingletonInstance("Main", 1, 0, "RemoteSession", remote.get());
#ifdef PHOTON_HAS_REMOTE
  const auto remoteServer = std::make_unique<RemoteServer>(
      remote.get(),
      QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/remote");
  qmlRegisterSingletonInstance("Main", 1, 0, "RemoteServer", remoteServer.get());
  // A pen on the remote page: its pressure drives the brush.
  QObject::connect(remoteServer.get(), &RemoteServer::penPressure, keyTracker,
                   &KeyTracker::setPenPressure);
  if (serverMode) {
    if (remoteServer->hasPassword())
      remoteServer->setEnabled(true);
    else
      logManager->log(QStringLiteral("[ main.cpp ] - photon --server: remote access needs a "
                                     "password (Settings > Remote Access)"),
                      PHOTON_WARNING);
  }
#endif

  // The window at start: always for the desktop app. photon --server starts
  // in the tray, except when it took over the open app, comes back from a
  // restart asked for in Settings, or crashed with its window open.
  bool showAtStart = !serverMode || handedOver;
  if (serverMode) {
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "Photon", "Photon");
    if (settings.value("server/reopenWindow", false).toBool()) showAtStart = true;
    if (!pendingCrash.isEmpty() && settings.value("server/windowOpen", false).toBool())
      showAtStart = true;
    settings.remove("server/reopenWindow");
  }

  const QUrl url(QStringLiteral("qrc:/Main/content/views/App.qml"));

  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreated, &app,
      [url, vulkan, previewManager, exportManager, &instance, showAtStart,
       serverMode](QObject* obj,
                                                            const QUrl& objUrl) {
        if (!obj && url == objUrl) QCoreApplication::exit(-1);

        QQuickWindow* window = qobject_cast<QQuickWindow*>(obj);
        if (window) {
#ifndef PHOTON_NO_VULKAN
          window->setVulkanInstance(vulkan);
#endif
          const auto show = [window]() { QMetaObject::invokeMethod(window, "showWindow"); };
          QObject::connect(&instance, &photon::SingleInstance::showRequested, window, show);
          if (serverMode) {
            // Remembered for a restart after a crash.
            QObject::connect(window, &QWindow::visibleChanged, window, [](bool visible) {
              QSettings(QSettings::IniFormat, QSettings::UserScope, "Photon", "Photon")
                  .setValue("server/windowOpen", visible);
            });
          }
          if (showAtStart) show();
          QObject::connect(window, &QQuickWindow::sceneGraphInitialized,
                           [window, previewManager, exportManager]() {
                             if (previewManager) {
                               previewManager->setRhi(window->rhi());
                               previewManager->setWindow(window);
                             }
                             if (exportManager) {
                               exportManager->setRhi(window->rhi());
                               exportManager->setWindow(window);
                             }
                           });
        }
      },
      Qt::QueuedConnection);

  engine.load(url);
  if (!launchUrl.isEmpty())
    QMetaObject::invokeMethod(presetInstaller, [presetInstaller, launchUrl]() { presetInstaller->handleUrl(launchUrl); },
                              Qt::QueuedConnection);

  // Release the AI denoise GPU context once the QML engine (and its photo
  // engines) are gone, before the Vulkan driver unloads.
  // Stop background preview jobs first: they use Qt's global thread pool,
  // which is destroyed with the application (a running job crashed there).
  QObject::connect(&app, &QCoreApplication::aboutToQuit, [previewManager]() {
    previewManager->cancelAll();
    photon::ai::shutdown();
  });

  return app.exec();
}

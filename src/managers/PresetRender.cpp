#include "PresetRender.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>
#include <QTextStream>

#include "../engine/ImageDeveloper.h"
#include "../engine/RawEngine.h"
#include "EditStack.h"
#include "ExportManager.h"
#include "LogManager.h"
#include "PresetManager.h"

namespace photon::presetrender {
namespace {

// Settings that describe one photo, not a look.
const QSet<QString>& photoKeys() {
  static const QSet<QString> keys = {
      QStringLiteral("cropRect"),        QStringLiteral("cropAspectRatio"),
      QStringLiteral("straightenAngle"), QStringLiteral("orientationSteps"),
      QStringLiteral("flipHorizontal"),  QStringLiteral("flipVertical"),
      QStringLiteral("masks"),           QStringLiteral("spots"),
      QStringLiteral("lensProfileMaker"), QStringLiteral("lensProfileLens"),
  };
  return keys;
}

void log(const QString& message, LogLevel level = PHOTON_INFO) {
  LogManager::instance()->log(QStringLiteral("[ PresetRender.cpp ] - ") + message, level);
}

}  // namespace

Cleaned clean(const QJsonObject& preset) {
  Cleaned out;
  const QStringList known = RawEngine::settingKeys();
  const QSet<QString> knownSet(known.begin(), known.end());
  for (auto it = preset.begin(); it != preset.end(); ++it) {
    if (photoKeys().contains(it.key()))
      out.dropped << it.key();
    else if (!knownSet.contains(it.key()) || it.key().startsWith(QLatin1String("__")))
      out.unknown << it.key();
    else
      out.settings.insert(it.key(), it.value());
  }
  return out;
}

bool render(const QString& raw, const QJsonObject& settings, const QString& outJpg,
            int longEdge, QString* error) {
  // The photo with only this preset as its edit: a link in a scratch folder
  // with its own sidecar, so the sample photo's folder is never written.
  QTemporaryDir scratch;
  if (!scratch.isValid()) {
    *error = QStringLiteral("no scratch folder");
    return false;
  }
  const QFileInfo source(raw);
  const QString photo = scratch.filePath(source.fileName());
  if (!QFile::link(source.absoluteFilePath(), photo) && !QFile::copy(source.absoluteFilePath(), photo)) {
    *error = QStringLiteral("%1 cannot be read").arg(raw);
    return false;
  }
  QDir().mkpath(QFileInfo(editstack::sidecarPath(photo)).absolutePath());
  QJsonObject state = settings;
  state.insert(QStringLiteral("__step"), QStringLiteral("Preset"));
  QSaveFile sidecar(editstack::sidecarPath(photo));
  if (!sidecar.open(QIODevice::WriteOnly) ||
      sidecar.write(QJsonDocument(QJsonArray{state, QJsonObject{{QStringLiteral("__index"), 0}}}).toJson()) < 0 ||
      !sidecar.commit()) {
    *error = QStringLiteral("the edit could not be written");
    return false;
  }

  DevelopSource developSource;
  if (!loadDevelopSource(photo, developSource)) {
    *error = QStringLiteral("%1 could not be decoded").arg(source.fileName());
    return false;
  }
  developSource.settings[QStringLiteral("denoiseMode")] = QStringLiteral("classic");  // no AI on the server
  developSource.settings[QStringLiteral("outputBits")] = 8;
  developSource.settings[QStringLiteral("outputColorSpace")] = QStringLiteral("srgb");
  QImage image = ImageDeveloper::develop(developSource.pixels.data(), developSource.width,
                                         developSource.height, developSource.settings);
  if (image.isNull()) {
    *error = QStringLiteral("%1 could not be developed").arg(source.fileName());
    return false;
  }
  if (std::max(image.width(), image.height()) > longEdge)
    image = image.width() >= image.height()
                ? image.scaledToWidth(longEdge, Qt::SmoothTransformation)
                : image.scaledToHeight(longEdge, Qt::SmoothTransformation);
  QImageWriter writer(outJpg, "jpg");
  writer.setQuality(88);
  if (!writer.write(image.convertToFormat(QImage::Format_RGB888))) {
    *error = writer.errorString();
    return false;
  }
  return true;
}

int run(int argc, char* argv[]) {
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
  QGuiApplication app(argc, argv);
  QTextStream out(stdout);
  const QStringList args = app.arguments();
  const int at = int(args.indexOf(QStringLiteral("--render-preset")));
  QJsonObject result{{QStringLiteral("ok"), false}};
  auto finish = [&](int code) {
    out << QJsonDocument(result).toJson(QJsonDocument::Compact) << '\n';
    return code;
  };
  if (at < 0 || args.size() < at + 4) {
    result[QStringLiteral("error")] =
        QStringLiteral("usage: Photon --render-preset <preset.json> <out dir> <photo>...");
    return finish(2);
  }
  QFile file(args.at(at + 1));
  if (file.size() > PresetManager::kMaxPresetBytes || !file.open(QIODevice::ReadOnly)) {
    result[QStringLiteral("error")] = QStringLiteral("the preset cannot be read (or is over 1 MB)");
    return finish(1);
  }
  QJsonParseError parseError;
  const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
  if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
    result[QStringLiteral("error")] = QStringLiteral("not a Photon preset (a JSON object)");
    return finish(1);
  }
  const Cleaned cleaned = clean(doc.object());
  result[QStringLiteral("settings")] = cleaned.settings;
  result[QStringLiteral("unknown")] = QJsonArray::fromStringList(cleaned.unknown);
  result[QStringLiteral("dropped")] = QJsonArray::fromStringList(cleaned.dropped);
  if (cleaned.settings.isEmpty()) {
    result[QStringLiteral("error")] = QStringLiteral("the preset changes no Develop settings");
    return finish(1);
  }

  const QString outDir = args.at(at + 2);
  if (!QDir().mkpath(outDir)) {
    result[QStringLiteral("error")] = QStringLiteral("cannot create %1").arg(outDir);
    return finish(1);
  }
  QJsonArray renders;
  for (int i = at + 3; i < args.size(); ++i) {
    const QString target = QDir(outDir).filePath(QFileInfo(args.at(i)).completeBaseName() + QStringLiteral(".jpg"));
    QString error;
    if (!render(args.at(i), cleaned.settings, target, 2000, &error)) {
      log(QStringLiteral("render failed: ") + error, PHOTON_ERROR);
      result[QStringLiteral("error")] = error;
      return finish(1);
    }
    renders.append(target);
  }
  result[QStringLiteral("renders")] = renders;
  result[QStringLiteral("ok")] = true;
  return finish(0);
}

}  // namespace photon::presetrender

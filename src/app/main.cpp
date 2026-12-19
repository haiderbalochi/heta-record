#include "audio/AudioTypes.h"
#include "capture/CaptureTypes.h"
#include "settings/AppSettings.h"
#include "ui/MainWindow.h"
#include "ui/ThemeManager.h"
#include "utilities/Logger.h"

#include <QApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QStandardPaths>
#include <QTranslator>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("HetaRecord"));
    app.setOrganizationName(QStringLiteral("HetaRecord"));
    app.setApplicationDisplayName(QStringLiteral("Heta Record"));
    app.setApplicationVersion(QStringLiteral(HETA_VERSION));

    qRegisterMetaType<CaptureSourceInfo>("CaptureSourceInfo");
    qRegisterMetaType<VideoFrame>("VideoFrame");
    qRegisterMetaType<AudioDeviceInfo>("AudioDeviceInfo");
    qRegisterMetaType<AudioCapabilities>("AudioCapabilities");
    qRegisterMetaType<AudioChunk>("AudioChunk");

    QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dataDir.isEmpty()) dataDir = QDir::homePath() + "/.local/share/HetaRecord";
    Logger::instance().init(QDir(dataDir).filePath(QStringLiteral("heta-record.log")));
    HETA_LOG_INFO("App", QString("Starting Heta Record v%1").arg(QStringLiteral(HETA_VERSION)));

    auto& settings = AppSettings::instance();
    settings.load();

    // Language-ready QTranslator setup (loads translations/heta_<lang>.qm if available)
    QTranslator translator;
    if (settings.language() != "en") {
        const QString qmName = QString("heta_%1.qm").arg(settings.language());
        if (translator.load(qmName, QCoreApplication::applicationDirPath() + "/translations")) {
            app.installTranslator(&translator);
        }
    }

    ThemeManager::applyToApplication(&app, settings.theme(), settings.uiScale());

    MainWindow window;
    if (settings.startMinimized()) {
        window.showMinimized();
    } else {
        window.show();
    }

    return app.exec();
}

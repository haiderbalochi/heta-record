#include "ui/pages/AboutPage.h"
#include "encoder/HardwareEncoderDetector.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QSvgRenderer>
#include <QSysInfo>
#include <QVBoxLayout>

AboutPage::AboutPage(ICaptureBackend* capture, IAudioBackend* audio, QWidget* parent)
    : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 24, 24, 24);
    root->setSpacing(16);

    auto* headerCard = new QFrame(this);
    headerCard->setObjectName(QStringLiteral("Card"));
    auto* headLay = new QHBoxLayout(headerCard);
    headLay->setContentsMargins(20, 20, 20, 20);
    headLay->setSpacing(16);

    auto* logoLbl = new QLabel(headerCard);
    logoLbl->setPixmap(QPixmap(QStringLiteral(":/icons/app-logo.svg")).scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    headLay->addWidget(logoLbl);

    auto* titleCol = new QVBoxLayout();
    auto* nameLbl = new QLabel(tr("Heta Record  v%1").arg(QStringLiteral(HETA_VERSION)), headerCard);
    nameLbl->setObjectName(QStringLiteral("PageTitle"));
    auto* tagLbl = new QLabel(tr("Lightweight, Native C++ / Qt 6 / FFmpeg Desktop Screen Recorder"), headerCard);
    tagLbl->setObjectName(QStringLiteral("MutedText"));
    titleCol->addWidget(nameLbl);
    titleCol->addWidget(tagLbl);
    headLay->addLayout(titleCol, 1);
    root->addWidget(headerCard);

    auto* sysCard = new QFrame(this);
    sysCard->setObjectName(QStringLiteral("Card"));
    auto* sysLay = new QVBoxLayout(sysCard);
    sysLay->setContentsMargins(18, 18, 18, 18);
    sysLay->setSpacing(8);

    auto* sysTitle = new QLabel(tr("System & Multimedia Architecture"), sysCard);
    sysTitle->setObjectName(QStringLiteral("SectionTitle"));
    sysLay->addWidget(sysTitle);

    const auto ff = HardwareEncoderDetector::probeAll();
    const QString summary = QString(
        "Operating System: %1 (%2)\n"
        "Capture Backend: %3\n"
        "Audio Backend: %4\n"
        "FFmpeg Libraries: %5 (avcodec %6, avformat %7, avfilter %8)")
        .arg(QSysInfo::prettyProductName(),
             QSysInfo::currentCpuArchitecture(),
             capture ? capture->backendName() : QStringLiteral("N/A"),
             audio ? audio->backendName() : QStringLiteral("N/A"),
             ff.versionString,
             ff.avcodecVersion,
             ff.avformatVersion,
             ff.avfilterVersion);

    auto* sumLbl = new QLabel(summary, sysCard);
    sumLbl->setWordWrap(true);
    sysLay->addWidget(sumLbl);
    root->addWidget(sysCard);

    auto* notesCard = new QFrame(this);
    notesCard->setObjectName(QStringLiteral("Card"));
    auto* notesLay = new QVBoxLayout(notesCard);
    notesLay->setContentsMargins(18, 18, 18, 18);
    notesLay->setSpacing(8);

    auto* notesTitle = new QLabel(tr("Design Philosophy & Transparency"), notesCard);
    notesTitle->setObjectName(QStringLiteral("SectionTitle"));
    notesLay->addWidget(notesTitle);

    auto* bodyLbl = new QLabel(
        tr("• Built natively in C++17 with Qt 6 Widgets and FFmpeg — no Electron, Chromium, or heavy web wrappers.\n"
           "• Engineered for computers with 4 GB RAM, older dual-core CPUs, and integrated graphics (such as Intel HD 3000).\n"
           "• Recording defaults to 480p @ 30 FPS with H.264 ultrafast encoding so games and applications remain responsive.\n"
           "• Post-recording enhancement uses Lanczos upscaling and optional mild filtering to improve HD display clarity without claiming AI detail reconstruction.\n"
           "• Per-window audio isolation automatically uses native OS capabilities (PipeWire on Linux, WASAPI Process Loopback on Windows 10 Build 20348+ / Windows 11) and reports limitations honestly when unavailable."),
        notesCard);
    bodyLbl->setWordWrap(true);
    notesLay->addWidget(bodyLbl);
    root->addWidget(notesCard);

    root->addStretch();
}

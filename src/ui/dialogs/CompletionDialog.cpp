#include "ui/dialogs/CompletionDialog.h"
#include "utilities/FormatUtils.h"

#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

CompletionDialog::CompletionDialog(const QString& recordedFilePath,
                                   bool allowKeepOriginalOption,
                                   QWidget* parent)
    : QDialog(parent),
      m_originalPath(recordedFilePath),
      m_resultFilePath(recordedFilePath),
      m_allowKeepOriginal(allowKeepOriginalOption),
      m_enhancer(std::make_unique<VideoEnhancer>(this)) {
    setWindowTitle(allowKeepOriginalOption ? tr("Recording Complete") : tr("Enhance Video"));
    setMinimumWidth(540);

    m_meta = VideoProbe::probeFile(recordedFilePath);
    const QImage thumb = VideoProbe::extractThumbnail(recordedFilePath, 320);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 20, 20, 20);
    root->setSpacing(14);

    // Summary card
    auto* summaryCard = new QFrame(this);
    summaryCard->setObjectName(QStringLiteral("Card"));
    auto* sumLayout = new QHBoxLayout(summaryCard);
    sumLayout->setContentsMargins(14, 14, 14, 14);
    sumLayout->setSpacing(14);

    auto* thumbLbl = new QLabel(summaryCard);
    thumbLbl->setFixedSize(176, 100);
    thumbLbl->setAlignment(Qt::AlignCenter);
    thumbLbl->setObjectName(QStringLiteral("SurfaceAlt"));
    if (!thumb.isNull()) {
        thumbLbl->setPixmap(QPixmap::fromImage(thumb.scaled(176, 100, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    } else {
        thumbLbl->setText(tr("Preview"));
    }
    sumLayout->addWidget(thumbLbl);

    auto* infoCol = new QVBoxLayout();
    infoCol->setSpacing(4);
    auto* fileLbl = new QLabel(QFileInfo(recordedFilePath).fileName(), summaryCard);
    fileLbl->setObjectName(QStringLiteral("SectionTitle"));
    fileLbl->setWordWrap(true);
    infoCol->addWidget(fileLbl);
    infoCol->addWidget(new QLabel(tr("Original Resolution: %1 x %2").arg(m_meta.width).arg(m_meta.height), summaryCard));
    infoCol->addWidget(new QLabel(tr("Duration: %1").arg(FormatUtils::formatDurationMs(m_meta.durationMs)), summaryCard));
    infoCol->addWidget(new QLabel(tr("File Size: %1").arg(FormatUtils::formatBytes(m_meta.fileSizeBytes)), summaryCard));
    infoCol->addStretch();
    sumLayout->addLayout(infoCol, 1);
    root->addWidget(summaryCard);

    // Question
    auto* qLabel = new QLabel(tr("Would you like to enhance your recording?"), this);
    qLabel->setObjectName(QStringLiteral("SectionTitle"));
    root->addWidget(qLabel);

    auto* optCard = new QFrame(this);
    optCard->setObjectName(QStringLiteral("Card"));
    auto* optLayout = new QVBoxLayout(optCard);
    optLayout->setContentsMargins(14, 14, 14, 14);
    optLayout->setSpacing(8);

    const int origH = m_meta.height > 0 ? m_meta.height : 480;
    m_keepOrigRadio = new QRadioButton(tr("Original %1p (%2x%3 — fastest, keeps exact capture)").arg(origH).arg(m_meta.width).arg(m_meta.height), optCard);
    const QSize s720 = FormatUtils::computeAspectFitSize(QSize(m_meta.width, m_meta.height), 720);
    const QSize s1080 = FormatUtils::computeAspectFitSize(QSize(m_meta.width, m_meta.height), 1080);
    const QString label720 = (origH < 720) ? tr("Upscaled 720p") : (origH == 720 ? tr("Re-encoded 720p") : tr("Downscaled 720p"));
    const QString label1080 = (origH < 1080) ? tr("Upscaled 1080p") : tr("Re-encoded 1080p");
    m_720pRadio = new QRadioButton(tr("%1 (%2x%3 — Lanczos scaling)").arg(label720).arg(s720.width()).arg(s720.height()), optCard);
    m_1080pRadio = new QRadioButton(tr("%1 (%2x%3 — Lanczos scaling)").arg(label1080).arg(s1080.width()).arg(s1080.height()), optCard);

    if (allowKeepOriginalOption) {
        m_keepOrigRadio->setChecked(true);
    } else {
        m_keepOrigRadio->setVisible(false);
        m_720pRadio->setChecked(true);
    }

    optLayout->addWidget(m_keepOrigRadio);
    optLayout->addWidget(m_720pRadio);
    optLayout->addWidget(m_1080pRadio);

    m_sharpenCheck = new QCheckBox(tr("Apply mild halo-free sharpening (CAS / gentle unsharp)"), optCard);
    m_sharpenCheck->setChecked(true);
    m_denoiseCheck = new QCheckBox(tr("Apply lightweight denoising (hqdn3d)"), optCard);
    m_denoiseCheck->setChecked(false);
    optLayout->addWidget(m_sharpenCheck);
    optLayout->addWidget(m_denoiseCheck);

    auto* honestNote = new QLabel(
        tr("Note: Upscaling smooths edges using weak pre-scale deblocking, Lanczos resampling, and optional mild filtering while preserving aspect ratio, audio sync, and your original file. Upscaling does not recover detail that was never captured in the original recording."),
        optCard);
    honestNote->setObjectName(QStringLiteral("MutedText"));
    honestNote->setWordWrap(true);
    optLayout->addWidget(honestNote);
    root->addWidget(optCard);

    // Progress
    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setVisible(false);
    root->addWidget(m_progressBar);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("MutedText"));
    m_statusLabel->setVisible(false);
    root->addWidget(m_statusLabel);

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    m_cancelBtn = new QPushButton(tr("Cancel"), this);
    m_proceedBtn = new QPushButton(tr("Continue"), this);
    m_proceedBtn->setObjectName(QStringLiteral("PrimaryButton"));
    btnRow->addWidget(m_cancelBtn);
    btnRow->addWidget(m_proceedBtn);
    root->addLayout(btnRow);

    auto updateFilterEnable = [this]() {
        const bool enhance = !m_keepOrigRadio->isChecked();
        m_sharpenCheck->setEnabled(enhance);
        m_denoiseCheck->setEnabled(enhance);
        m_proceedBtn->setText(enhance ? tr("Enhance & Continue") : tr("Continue to Export"));
    };
    connect(m_keepOrigRadio, &QRadioButton::toggled, this, updateFilterEnable);
    connect(m_720pRadio, &QRadioButton::toggled, this, updateFilterEnable);
    connect(m_1080pRadio, &QRadioButton::toggled, this, updateFilterEnable);
    updateFilterEnable();

    connect(m_proceedBtn, &QPushButton::clicked, this, &CompletionDialog::onProceedClicked);
    connect(m_cancelBtn, &QPushButton::clicked, this, &CompletionDialog::onCancelClicked);

    connect(m_enhancer.get(), &VideoEnhancer::progressChanged, this, [this](int pct, const QString& msg) {
        m_progressBar->setValue(pct);
        m_statusLabel->setText(msg);
    });

    connect(m_enhancer.get(), &VideoEnhancer::finished, this, [this](bool ok, const QString& outPath, const QString& err) {
        if (ok) {
            m_resultFilePath = outPath;
            m_enhanced = true;
            accept();
        } else {
            m_proceedBtn->setEnabled(true);
            m_keepOrigRadio->setEnabled(true);
            m_720pRadio->setEnabled(true);
            m_1080pRadio->setEnabled(true);
            m_statusLabel->setText(err);
            QMessageBox::warning(this, tr("Enhancement Notice"), err);
        }
    });
}

CompletionDialog::~CompletionDialog() {
    if (m_enhancer && m_enhancer->isRunning()) {
        m_enhancer->cancel();
    }
}

void CompletionDialog::onProceedClicked() {
    if (m_keepOrigRadio->isChecked()) {
        m_resultFilePath = m_originalPath;
        m_enhanced = false;
        accept();
        return;
    }

    QFileInfo fi(m_originalPath);
    const QString suffix = m_1080pRadio->isChecked() ? QStringLiteral("_1080p") : QStringLiteral("_720p");
    const QString ext = fi.suffix().isEmpty() ? QStringLiteral("mp4") : fi.suffix();
    QString outPath = fi.dir().filePath(fi.completeBaseName() + suffix + "." + ext);
    int counter = 1;
    while (QFileInfo::exists(outPath)) {
        outPath = fi.dir().filePath(QString("%1%2_%3.%4").arg(fi.completeBaseName(), suffix).arg(counter++).arg(ext));
    }

    EnhanceOptions opts;
    opts.inputPath = m_originalPath;
    opts.outputPath = outPath;
    opts.targetResolution = m_1080pRadio->isChecked() ? EnhanceTargetResolution::FullHD1080p
                                                      : EnhanceTargetResolution::HD720p;
    opts.mildSharpening = m_sharpenCheck->isChecked();
    opts.lightweightDenoise = m_denoiseCheck->isChecked();

    m_proceedBtn->setEnabled(false);
    m_keepOrigRadio->setEnabled(false);
    m_720pRadio->setEnabled(false);
    m_1080pRadio->setEnabled(false);
    m_sharpenCheck->setEnabled(false);
    m_denoiseCheck->setEnabled(false);
    m_progressBar->setVisible(true);
    m_statusLabel->setVisible(true);

    m_enhancer->start(opts);
}

void CompletionDialog::onCancelClicked() {
    if (m_enhancer && m_enhancer->isRunning()) {
        m_statusLabel->setText(tr("Cancelling enhancement safely..."));
        m_enhancer->cancel();
        return;
    }
    reject();
}

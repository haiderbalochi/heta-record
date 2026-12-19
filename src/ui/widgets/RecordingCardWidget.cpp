#include "ui/widgets/RecordingCardWidget.h"
#include "settings/AppSettings.h"
#include "ui/IconHelper.h"
#include "utilities/FormatUtils.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

RecordingCardWidget::RecordingCardWidget(const RecordingItem& item, QWidget* parent)
    : QFrame(parent), m_item(item) {
    setObjectName(QStringLiteral("Card"));

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(14);

    // Thumbnail
    auto* thumbLabel = new QLabel(this);
    thumbLabel->setFixedSize(160, 90);
    thumbLabel->setAlignment(Qt::AlignCenter);
    thumbLabel->setObjectName(QStringLiteral("SurfaceAlt"));
    if (!item.thumbnailPath.isEmpty()) {
        QPixmap pm(item.thumbnailPath);
        if (!pm.isNull()) {
            thumbLabel->setPixmap(pm.scaled(160, 90, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    } else {
        thumbLabel->setText(tr("Video"));
    }
    root->addWidget(thumbLabel);

    // Metadata
    auto* infoLayout = new QVBoxLayout();
    infoLayout->setSpacing(4);
    auto* nameLabel = new QLabel(item.meta.fileName, this);
    nameLabel->setObjectName(QStringLiteral("SectionTitle"));
    nameLabel->setWordWrap(true);

    const QString metaLine = QString("%1x%2  •  %3 FPS  •  %4  •  %5")
                                 .arg(item.meta.width)
                                 .arg(item.meta.height)
                                 .arg(qRound(item.meta.fps))
                                 .arg(FormatUtils::formatDurationMs(item.meta.durationMs))
                                 .arg(FormatUtils::formatBytes(item.meta.fileSizeBytes));
    auto* detailsLabel = new QLabel(metaLine, this);
    detailsLabel->setObjectName(QStringLiteral("MutedText"));

    auto* dateLabel = new QLabel(
        tr("Created: %1  •  %2")
            .arg(item.meta.createdAt.toString("yyyy-MM-dd HH:mm"),
                 item.meta.hasAudio ? tr("Video + Audio") : tr("Video only")),
        this);
    dateLabel->setObjectName(QStringLiteral("MutedText"));

    infoLayout->addWidget(nameLabel);
    infoLayout->addWidget(detailsLabel);
    infoLayout->addWidget(dateLabel);
    infoLayout->addStretch();
    root->addLayout(infoLayout, 1);

    // Actions
    auto* btnGrid = new QVBoxLayout();
    btnGrid->setSpacing(6);

    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(6);
    m_playBtn = new QPushButton(tr("Play"), this);
    m_playBtn->setObjectName(QStringLiteral("PrimaryButton"));
    m_folderBtn = new QPushButton(tr("Folder"), this);
    m_renameBtn = new QPushButton(tr("Rename"), this);
    topRow->addWidget(m_playBtn);
    topRow->addWidget(m_folderBtn);
    topRow->addWidget(m_renameBtn);

    auto* bottomRow = new QHBoxLayout();
    bottomRow->setSpacing(6);
    m_enhanceBtn = new QPushButton(tr("Enhance"), this);
    m_exportBtn = new QPushButton(tr("Export"), this);
    m_deleteBtn = new QPushButton(tr("Delete"), this);
    bottomRow->addWidget(m_enhanceBtn);
    bottomRow->addWidget(m_exportBtn);
    bottomRow->addWidget(m_deleteBtn);

    btnGrid->addLayout(topRow);
    btnGrid->addLayout(bottomRow);
    root->addLayout(btnGrid);

    updateIcons();

    connect(m_playBtn, &QPushButton::clicked, this, [this]() { emit playRequested(m_item.meta.filePath); });
    connect(m_folderBtn, &QPushButton::clicked, this, [this]() { emit openFolderRequested(m_item.meta.filePath); });
    connect(m_renameBtn, &QPushButton::clicked, this, [this]() { emit renameRequested(m_item.meta.filePath); });
    connect(m_enhanceBtn, &QPushButton::clicked, this, [this]() { emit enhanceAgainRequested(m_item.meta.filePath); });
    connect(m_exportBtn, &QPushButton::clicked, this, [this]() { emit exportAgainRequested(m_item.meta.filePath); });
    connect(m_deleteBtn, &QPushButton::clicked, this, [this]() { emit deleteRequested(m_item.meta.filePath); });
}

void RecordingCardWidget::updateIcons() {
    const AppTheme t = AppSettings::instance().theme();
    m_playBtn->setIcon(IconHelper::coloredIcon("play.svg", Qt::white, 15));
    m_folderBtn->setIcon(IconHelper::themedIcon("folder.svg", t, 15));
    m_renameBtn->setIcon(IconHelper::themedIcon("rename.svg", t, 15));
    m_enhanceBtn->setIcon(IconHelper::themedIcon("enhance.svg", t, 15));
    m_exportBtn->setIcon(IconHelper::themedIcon("export.svg", t, 15));
    m_deleteBtn->setIcon(IconHelper::themedIcon("trash.svg", t, 15));
}

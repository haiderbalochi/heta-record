#include "ui/dialogs/SourcePropertiesDialog.h"
#include "utilities/FormatUtils.h"

#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

SourcePropertiesDialog::SourcePropertiesDialog(const CaptureSourceInfo& source,
                                               int targetResolutionHeight,
                                               const QString& audioCapabilitySummary,
                                               QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(tr("Source Properties"));
    setMinimumWidth(440);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(12);

    auto* form = new QFormLayout();
    form->setSpacing(8);

    const QSize outSize = FormatUtils::computeAspectFitSize(source.geometry.size(), targetResolutionHeight);

    form->addRow(tr("Source Name:"), new QLabel(source.name, this));
    form->addRow(tr("Capture Type:"), new QLabel(source.type == CaptureSourceType::Window ? tr("Application Window") : tr("Display Monitor"), this));
    form->addRow(tr("Source ID:"), new QLabel(source.id, this));
    if (source.processId > 0) {
        form->addRow(tr("Process ID:"), new QLabel(QString::number(source.processId), this));
    }
    form->addRow(tr("Native Size:"), new QLabel(QString("%1 x %2").arg(source.geometry.width()).arg(source.geometry.height()), this));
    form->addRow(tr("Target Output (%1p):").arg(targetResolutionHeight),
                 new QLabel(QString("%1 x %2 (Aspect Ratio Preserved)").arg(outSize.width()).arg(outSize.height()), this));

    auto* audioLbl = new QLabel(audioCapabilitySummary, this);
    audioLbl->setWordWrap(true);
    form->addRow(tr("Audio Support:"), audioLbl);

    layout->addLayout(form);

    auto* closeBtn = new QPushButton(tr("Close"), this);
    closeBtn->setObjectName(QStringLiteral("PrimaryButton"));
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    layout->addWidget(closeBtn, 0, Qt::AlignRight);
}

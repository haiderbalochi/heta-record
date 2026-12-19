#include "ui/dialogs/ExportDialog.h"
#include "settings/AppSettings.h"
#include "storage/StorageManager.h"
#include "utilities/DiskUtils.h"
#include "utilities/FormatUtils.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

ExportDialog::ExportDialog(const QString& sourceFilePath, QWidget* parent)
    : QDialog(parent), m_sourcePath(sourceFilePath) {
    setWindowTitle(tr("Export Recording"));
    setMinimumWidth(520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 20, 20, 20);
    root->setSpacing(14);

    auto* titleLbl = new QLabel(tr("Where would you like to save your video?"), this);
    titleLbl->setObjectName(QStringLiteral("SectionTitle"));
    root->addWidget(titleLbl);

    auto* form = new QFormLayout();
    form->setSpacing(10);

    auto* folderRow = new QHBoxLayout();
    m_folderEdit = new QLineEdit(AppSettings::instance().preferredExportFolder(), this);
    auto* browseBtn = new QPushButton(tr("Browse Folder"), this);
    folderRow->addWidget(m_folderEdit, 1);
    folderRow->addWidget(browseBtn);
    form->addRow(tr("Folder:"), folderRow);

    QFileInfo srcInfo(sourceFilePath);
    m_nameEdit = new QLineEdit(srcInfo.completeBaseName(), this);
    form->addRow(tr("File Name:"), m_nameEdit);

    m_fullPathLabel = new QLabel(this);
    m_fullPathLabel->setObjectName(QStringLiteral("MutedText"));
    m_fullPathLabel->setWordWrap(true);
    form->addRow(tr("Destination:"), m_fullPathLabel);

    m_diskSpaceLabel = new QLabel(this);
    m_diskSpaceLabel->setObjectName(QStringLiteral("MutedText"));
    form->addRow(tr("Available Space:"), m_diskSpaceLabel);

    root->addLayout(form);

    auto* btnRow = new QHBoxLayout();
    auto* saveAsBtn = new QPushButton(tr("Save As..."), this);
    btnRow->addWidget(saveAsBtn);
    btnRow->addStretch();
    auto* cancelBtn = new QPushButton(tr("Cancel"), this);
    auto* exportBtn = new QPushButton(tr("Export"), this);
    exportBtn->setObjectName(QStringLiteral("PrimaryButton"));
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(exportBtn);
    root->addLayout(btnRow);

    connect(browseBtn, &QPushButton::clicked, this, &ExportDialog::browseFolder);
    connect(saveAsBtn, &QPushButton::clicked, this, &ExportDialog::saveAsDialog);
    connect(m_folderEdit, &QLineEdit::textChanged, this, &ExportDialog::updateTargetInfo);
    connect(m_nameEdit, &QLineEdit::textChanged, this, &ExportDialog::updateTargetInfo);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(exportBtn, &QPushButton::clicked, this, &ExportDialog::performExport);

    updateTargetInfo();
}

void ExportDialog::browseFolder() {
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Select Export Folder"), m_folderEdit->text());
    if (!dir.isEmpty()) {
        m_folderEdit->setText(dir);
    }
}

void ExportDialog::saveAsDialog() {
    const QString ext = QFileInfo(m_sourcePath).suffix().isEmpty() ? QStringLiteral("mp4") : QFileInfo(m_sourcePath).suffix();
    const QString initial = QDir(m_folderEdit->text()).filePath(DiskUtils::sanitizeFilename(m_nameEdit->text()) + "." + ext);
    const QString chosen = QFileDialog::getSaveFileName(this, tr("Save Video As"), initial,
                                                        tr("Video Files (*.%1);;All Files (*)").arg(ext));
    if (!chosen.isEmpty()) {
        QFileInfo fi(chosen);
        m_folderEdit->setText(fi.absolutePath());
        m_nameEdit->setText(fi.completeBaseName());
    }
}

void ExportDialog::updateTargetInfo() {
    const QString ext = QFileInfo(m_sourcePath).suffix().isEmpty() ? QStringLiteral("mp4") : QFileInfo(m_sourcePath).suffix();
    const QString clean = DiskUtils::sanitizeFilename(m_nameEdit->text());
    const QString full = QDir(m_folderEdit->text().trimmed()).filePath(clean + "." + ext);
    m_fullPathLabel->setText(full);

    const qint64 avail = DiskUtils::availableSpaceBytes(m_folderEdit->text().trimmed());
    if (avail >= 0) {
        m_diskSpaceLabel->setText(FormatUtils::formatBytes(avail));
    } else {
        m_diskSpaceLabel->setText(tr("Unknown"));
    }
}

void ExportDialog::performExport() {
    const QString folder = m_folderEdit->text().trimmed();
    const QString fileName = m_nameEdit->text().trimmed();
    if (folder.isEmpty() || fileName.isEmpty()) {
        QMessageBox::warning(this, tr("Invalid Path"), tr("Please specify both an export folder and file name."));
        return;
    }

    const QString ext = QFileInfo(m_sourcePath).suffix().isEmpty() ? QStringLiteral("mp4") : QFileInfo(m_sourcePath).suffix();
    const QString targetPath = QDir(folder).filePath(DiskUtils::sanitizeFilename(fileName) + "." + ext);

    bool allowOverwrite = false;
    if (QFileInfo::exists(targetPath) &&
        QFileInfo(targetPath).canonicalFilePath() != QFileInfo(m_sourcePath).canonicalFilePath()) {
        const auto ans = QMessageBox::question(this, tr("Overwrite Existing File?"),
                                               tr("'%1' already exists. Replace it?").arg(targetPath),
                                               QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) return;
        allowOverwrite = true;
    }

    QString outPath;
    QString err;
    if (!StorageManager::exportVideoFile(m_sourcePath, folder, fileName, allowOverwrite, &outPath, &err)) {
        QMessageBox::critical(this, tr("Export Failed"), err);
        return;
    }

    AppSettings::instance().setPreferredExportFolder(folder);
    m_exportedPath = outPath;
    accept();
}

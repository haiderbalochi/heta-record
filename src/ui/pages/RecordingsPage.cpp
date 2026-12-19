#include "ui/pages/RecordingsPage.h"
#include "settings/AppSettings.h"
#include "ui/IconHelper.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>

RecordingsPage::RecordingsPage(RecordingLibrary* library, QWidget* parent)
    : QWidget(parent), m_library(library) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 24, 24, 24);
    root->setSpacing(14);

    auto* headRow = new QHBoxLayout();
    auto* titleLbl = new QLabel(tr("Recordings Library"), this);
    titleLbl->setObjectName(QStringLiteral("PageTitle"));
    headRow->addWidget(titleLbl, 1);

    m_openDirBtn = new QPushButton(tr("Open Save Folder"), this);
    m_refreshBtn = new QPushButton(tr("Refresh"), this);
    headRow->addWidget(m_openDirBtn);
    headRow->addWidget(m_refreshBtn);
    root->addLayout(headRow);

    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(tr("Search recordings by filename..."));
    root->addWidget(m_searchEdit);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    m_listContainer = new QWidget(scroll);
    m_listLayout = new QVBoxLayout(m_listContainer);
    m_listLayout->setContentsMargins(0, 0, 6, 0);
    m_listLayout->setSpacing(10);
    scroll->setWidget(m_listContainer);
    root->addWidget(scroll, 1);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &RecordingsPage::rebuildList);
    connect(m_refreshBtn, &QPushButton::clicked, this, [this]() {
        if (m_library) m_library->refresh();
    });
    connect(m_openDirBtn, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(AppSettings::instance().defaultSaveFolder()));
    });

    if (m_library) {
        connect(m_library, &RecordingLibrary::libraryUpdated, this, &RecordingsPage::rebuildList);
    }

    updateIcons();
    rebuildList();
}

void RecordingsPage::updateIcons() {
    const AppTheme t = AppSettings::instance().theme();
    m_openDirBtn->setIcon(IconHelper::themedIcon("folder.svg", t, 15));
    for (auto* card : m_cards) {
        card->updateIcons();
    }
}

void RecordingsPage::rebuildList() {
    m_cards.clear();
    while (QLayoutItem* item = m_listLayout->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    if (!m_library) return;
    const QString filter = m_searchEdit->text().trimmed();
    const auto items = m_library->items();

    int shown = 0;
    for (const auto& rec : items) {
        if (!filter.isEmpty() && !rec.meta.fileName.contains(filter, Qt::CaseInsensitive)) {
            continue;
        }
        auto* card = new RecordingCardWidget(rec, m_listContainer);
        connect(card, &RecordingCardWidget::playRequested, this, &RecordingsPage::playRequested);
        connect(card, &RecordingCardWidget::openFolderRequested, this, &RecordingsPage::openFolderRequested);
        connect(card, &RecordingCardWidget::renameRequested, this, &RecordingsPage::onRenameRequested);
        connect(card, &RecordingCardWidget::deleteRequested, this, &RecordingsPage::onDeleteRequested);
        connect(card, &RecordingCardWidget::exportAgainRequested, this, &RecordingsPage::exportAgainRequested);
        connect(card, &RecordingCardWidget::enhanceAgainRequested, this, &RecordingsPage::enhanceAgainRequested);
        m_listLayout->addWidget(card);
        m_cards.append(card);
        ++shown;
    }

    if (shown == 0) {
        auto* emptyLbl = new QLabel(
            items.isEmpty()
                ? tr("No recordings found yet. Start a recording in the Recorder tab!")
                : tr("No recordings match '%1'.").arg(filter),
            m_listContainer);
        emptyLbl->setObjectName(QStringLiteral("MutedText"));
        emptyLbl->setAlignment(Qt::AlignCenter);
        emptyLbl->setMinimumHeight(140);
        m_listLayout->addWidget(emptyLbl);
    }

    m_listLayout->addStretch();
}

void RecordingsPage::onRenameRequested(const QString& filePath) {
    QFileInfo fi(filePath);
    bool ok = false;
    const QString newName = QInputDialog::getText(
        this, tr("Rename Recording"), tr("New file name:"), QLineEdit::Normal, fi.completeBaseName(), &ok);
    if (!ok || newName.trimmed().isEmpty()) return;

    QString outPath, err;
    if (!m_library->renameRecording(filePath, newName, &outPath, &err)) {
        QMessageBox::warning(this, tr("Rename Failed"), err);
    }
}

void RecordingsPage::onDeleteRequested(const QString& filePath) {
    const QFileInfo fi(filePath);
    const auto ans = QMessageBox::question(
        this,
        tr("Delete Recording?"),
        tr("Permanently delete '%1' from disk?\nThis action cannot be undone.").arg(fi.fileName()),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (ans != QMessageBox::Yes) return;

    QString err;
    if (!m_library->deleteRecording(filePath, &err)) {
        QMessageBox::warning(this, tr("Delete Failed"), err);
    }
}

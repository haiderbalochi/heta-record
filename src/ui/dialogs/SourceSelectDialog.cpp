#include "ui/dialogs/SourceSelectDialog.h"
#include "settings/AppSettings.h"
#include "ui/IconHelper.h"

#ifdef HETA_PLATFORM_LINUX
#include "capture/linux/WaylandPortalBackend.h"
#endif

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

SourceSelectDialog::SourceSelectDialog(ICaptureBackend* backend,
                                       CaptureSourceType mode,
                                       QWidget* parent)
    : QDialog(parent), m_backend(backend), m_mode(mode) {
    setWindowTitle(mode == CaptureSourceType::Window ? tr("Select Window to Capture")
                                                     : tr("Select Display to Capture"));
    resize(640, 480);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto* headerLabel = new QLabel(
        mode == CaptureSourceType::Window
            ? tr("Choose an application window. Heta Record will capture only the selected window.")
            : tr("Choose a display monitor to record."),
        this);
    headerLabel->setWordWrap(true);
    layout->addWidget(headerLabel);

    auto* topRow = new QHBoxLayout();
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(tr("Filter by name..."));
    auto* refreshBtn = new QPushButton(tr("Refresh"), this);
    topRow->addWidget(m_searchEdit, 1);
    topRow->addWidget(refreshBtn);
    layout->addLayout(topRow);

    m_infoLabel = new QLabel(this);
    m_infoLabel->setObjectName(QStringLiteral("MutedText"));
    m_infoLabel->setWordWrap(true);
    layout->addWidget(m_infoLabel);

    if (m_backend && !m_backend->supportsInteractiveWindowSelection()) {
        auto* portalBtn = new QPushButton(tr("Open Wayland System ScreenCast Picker..."), this);
        portalBtn->setObjectName(QStringLiteral("PrimaryButton"));
        layout->addWidget(portalBtn);
        connect(portalBtn, &QPushButton::clicked, this, &SourceSelectDialog::launchWaylandPortal);
    }

    m_listWidget = new QListWidget(this);
    m_listWidget->setIconSize(QSize(120, 72));
    m_listWidget->setSpacing(4);
    layout->addWidget(m_listWidget, 1);

    auto* bottomRow = new QHBoxLayout();
    bottomRow->addStretch();
    auto* cancelBtn = new QPushButton(tr("Cancel"), this);
    m_selectBtn = new QPushButton(tr("Add Source"), this);
    m_selectBtn->setObjectName(QStringLiteral("PrimaryButton"));
    m_selectBtn->setEnabled(false);
    bottomRow->addWidget(cancelBtn);
    bottomRow->addWidget(m_selectBtn);
    layout->addLayout(bottomRow);

    connect(refreshBtn, &QPushButton::clicked, this, &SourceSelectDialog::refreshList);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &SourceSelectDialog::filterList);
    connect(m_listWidget, &QListWidget::itemSelectionChanged, this, [this]() {
        m_selectBtn->setEnabled(m_listWidget->currentItem() != nullptr);
    });
    connect(m_listWidget, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) {
        acceptSelection();
    });
    connect(m_selectBtn, &QPushButton::clicked, this, &SourceSelectDialog::acceptSelection);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    refreshList();
}

void SourceSelectDialog::refreshList() {
    m_allSources.clear();
    if (!m_backend) return;

    if (m_mode == CaptureSourceType::Window) {
        const bool thumbs = !AppSettings::instance().lowResourceMode();
        m_allSources = m_backend->enumerateWindows(thumbs);
        if (!m_backend->supportsInteractiveWindowSelection()) {
            m_infoLabel->setText(tr("Wayland restricts direct window enumeration. Click 'Open Wayland System ScreenCast Picker' above to authorize a window or screen."));
        } else if (m_allSources.isEmpty()) {
            m_infoLabel->setText(tr("No capturable application windows detected. Try opening a window and clicking Refresh."));
        } else {
            m_infoLabel->setText(tr("Found %1 window(s).").arg(m_allSources.size()));
        }
    } else {
        m_allSources = m_backend->enumerateDisplays();
        m_infoLabel->setText(tr("Found %1 display(s).").arg(m_allSources.size()));
    }

    filterList(m_searchEdit->text());
}

void SourceSelectDialog::filterList(const QString& text) {
    m_listWidget->clear();
    const QString q = text.trimmed();
    const AppTheme theme = AppSettings::instance().theme();

    for (int i = 0; i < m_allSources.size(); ++i) {
        const auto& src = m_allSources.at(i);
        if (!q.isEmpty() && !src.name.contains(q, Qt::CaseInsensitive) && !src.detail.contains(q, Qt::CaseInsensitive)) {
            continue;
        }
        auto* item = new QListWidgetItem(m_listWidget);
        item->setText(QString("%1\n%2").arg(src.name, src.detail));
        item->setData(Qt::UserRole, i);

        if (!src.thumbnail.isNull()) {
            QPixmap badge = src.thumbnail.scaled(120, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            item->setIcon(QIcon(badge));
        } else if (!src.icon.isNull()) {
            item->setIcon(src.icon);
        } else {
            item->setIcon(IconHelper::themedIcon(
                m_mode == CaptureSourceType::Window ? QStringLiteral("window.svg") : QStringLiteral("display.svg"),
                theme, 32));
        }
        m_listWidget->addItem(item);
    }

    if (m_listWidget->count() > 0) {
        m_listWidget->setCurrentRow(0);
    }
    m_selectBtn->setEnabled(m_listWidget->currentItem() != nullptr);
}

void SourceSelectDialog::acceptSelection() {
    auto* item = m_listWidget->currentItem();
    if (!item) return;
    const int idx = item->data(Qt::UserRole).toInt();
    if (idx >= 0 && idx < m_allSources.size()) {
        m_selected = m_allSources.at(idx);
        accept();
    }
}

void SourceSelectDialog::launchWaylandPortal() {
#ifdef HETA_PLATFORM_LINUX
    auto* wayland = dynamic_cast<WaylandPortalBackend*>(m_backend);
    if (!wayland) return;
    QString err;
    const quint32 mask = (m_mode == CaptureSourceType::Window) ? 2u : 1u;
    CaptureSourceInfo chosen = wayland->promptPortalSource(mask, &err);
    if (!chosen.isValid()) {
        QMessageBox::warning(this, tr("Wayland ScreenCast"), err.isEmpty() ? tr("Selection cancelled.") : err);
        return;
    }
    m_selected = chosen;
    accept();
#endif
}

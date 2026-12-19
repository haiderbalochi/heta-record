#pragma once

#include "capture/ICaptureBackend.h"
#include <QDialog>

class QLineEdit;
class QListWidget;
class QPushButton;
class QLabel;

class SourceSelectDialog : public QDialog {
    Q_OBJECT
public:
    explicit SourceSelectDialog(ICaptureBackend* backend,
                                CaptureSourceType mode,
                                QWidget* parent = nullptr);

    CaptureSourceInfo selectedSource() const { return m_selected; }

private slots:
    void refreshList();
    void filterList(const QString& text);
    void acceptSelection();
    void launchWaylandPortal();

private:
    ICaptureBackend* m_backend = nullptr;
    CaptureSourceType m_mode;
    CaptureSourceInfo m_selected;
    QList<CaptureSourceInfo> m_allSources;

    QLineEdit* m_searchEdit = nullptr;
    QListWidget* m_listWidget = nullptr;
    QPushButton* m_selectBtn = nullptr;
    QLabel* m_infoLabel = nullptr;
};

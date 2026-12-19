#pragma once

#include "storage/RecordingLibrary.h"
#include "ui/widgets/RecordingCardWidget.h"
#include <QList>
#include <QWidget>

class QLineEdit;
class QPushButton;
class QVBoxLayout;

class RecordingsPage : public QWidget {
    Q_OBJECT
public:
    explicit RecordingsPage(RecordingLibrary* library, QWidget* parent = nullptr);

    void rebuildList();
    void updateIcons();

signals:
    void playRequested(const QString& filePath);
    void openFolderRequested(const QString& filePath);
    void exportAgainRequested(const QString& filePath);
    void enhanceAgainRequested(const QString& filePath);

private slots:
    void onRenameRequested(const QString& filePath);
    void onDeleteRequested(const QString& filePath);

private:
    RecordingLibrary* m_library = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QPushButton* m_openDirBtn = nullptr;
    QWidget* m_listContainer = nullptr;
    QVBoxLayout* m_listLayout = nullptr;
    QList<RecordingCardWidget*> m_cards;
};

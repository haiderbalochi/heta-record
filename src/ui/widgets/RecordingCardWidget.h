#pragma once

#include "storage/RecordingLibrary.h"
#include <QFrame>

class QLabel;
class QPushButton;

class RecordingCardWidget : public QFrame {
    Q_OBJECT
public:
    explicit RecordingCardWidget(const RecordingItem& item, QWidget* parent = nullptr);

    void updateIcons();

signals:
    void playRequested(const QString& filePath);
    void openFolderRequested(const QString& filePath);
    void renameRequested(const QString& filePath);
    void deleteRequested(const QString& filePath);
    void exportAgainRequested(const QString& filePath);
    void enhanceAgainRequested(const QString& filePath);

private:
    RecordingItem m_item;
    QPushButton* m_playBtn = nullptr;
    QPushButton* m_folderBtn = nullptr;
    QPushButton* m_renameBtn = nullptr;
    QPushButton* m_exportBtn = nullptr;
    QPushButton* m_enhanceBtn = nullptr;
    QPushButton* m_deleteBtn = nullptr;
};

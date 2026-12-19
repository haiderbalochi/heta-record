#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;

class ExportDialog : public QDialog {
    Q_OBJECT
public:
    explicit ExportDialog(const QString& sourceFilePath, QWidget* parent = nullptr);

    QString exportedFilePath() const { return m_exportedPath; }

private slots:
    void browseFolder();
    void saveAsDialog();
    void updateTargetInfo();
    void performExport();

private:
    QString m_sourcePath;
    QString m_exportedPath;
    QLineEdit* m_folderEdit = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QLabel* m_fullPathLabel = nullptr;
    QLabel* m_diskSpaceLabel = nullptr;
};

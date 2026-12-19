#pragma once

#include "enhancement/VideoEnhancer.h"
#include "storage/VideoProbe.h"
#include <QDialog>
#include <memory>

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QRadioButton;

class CompletionDialog : public QDialog {
    Q_OBJECT
public:
    explicit CompletionDialog(const QString& recordedFilePath,
                              bool allowKeepOriginalOption = true,
                              QWidget* parent = nullptr);
    ~CompletionDialog() override;

    QString resultingFilePath() const { return m_resultFilePath; }
    bool wasEnhanced() const { return m_enhanced; }

private slots:
    void onProceedClicked();
    void onCancelClicked();

private:
    QString m_originalPath;
    QString m_resultFilePath;
    bool m_enhanced = false;
    bool m_allowKeepOriginal = true;
    VideoMetadata m_meta;
    std::unique_ptr<VideoEnhancer> m_enhancer;

    QRadioButton* m_keepOrigRadio = nullptr;
    QRadioButton* m_720pRadio = nullptr;
    QRadioButton* m_1080pRadio = nullptr;
    QCheckBox* m_sharpenCheck = nullptr;
    QCheckBox* m_denoiseCheck = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_proceedBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};

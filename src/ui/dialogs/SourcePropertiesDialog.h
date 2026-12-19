#pragma once

#include "capture/CaptureTypes.h"
#include <QDialog>

class SourcePropertiesDialog : public QDialog {
    Q_OBJECT
public:
    explicit SourcePropertiesDialog(const CaptureSourceInfo& source,
                                    int targetResolutionHeight,
                                    const QString& audioCapabilitySummary,
                                    QWidget* parent = nullptr);
};

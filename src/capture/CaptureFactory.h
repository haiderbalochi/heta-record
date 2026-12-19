#pragma once

#include "capture/ICaptureBackend.h"
#include <memory>

class CaptureFactory {
public:
    static std::unique_ptr<ICaptureBackend> createBackend(QObject* parent = nullptr);
    static bool isWaylandSession();
    static QString platformDisplayServerName();
};

#include "recorder/RecordingSession.h"
#include "encoder/HardwareEncoderDetector.h"
#include "settings/AppSettings.h"
#include "storage/StorageManager.h"
#include "utilities/DiskUtils.h"
#include "utilities/FormatUtils.h"
#include "utilities/Logger.h"

#include <QDateTime>
#include <QFile>
#include <QMetaObject>

RecordingSession::RecordingSession(ICaptureBackend* capture, IAudioBackend* audio, QObject* parent)
    : QObject(parent),
      m_capture(capture),
      m_audio(audio),
      m_encoder(std::make_unique<FFmpegEncoder>(this)),
      m_diagnostics(std::make_unique<CaptureDiagnostics>(this)) {
    connect(m_encoder.get(), &FFmpegEncoder::statsUpdated, this, [this](const EncodingStats& stats) {
        m_diagnostics->updatePerformance(
            stats.captureFps,
            stats.currentFps,
            stats.encodedFrames,
            stats.droppedFrames,
            stats.encodingSpeed,
            stats.cpuUsagePercent,
            stats.activeEncoder);
        emit statsUpdated(stats);
    });

    connect(m_encoder.get(), &FFmpegEncoder::encoderError, this, [this](const QString& err) {
        m_diagnostics->addWarningOrError(err);
        emit sessionError(err);
        stop(err);
    });

    if (m_capture) {
        // DirectConnection bypasses the UI event loop so frame delivery and timestamps stay jitter-free!
        connect(m_capture, &ICaptureBackend::frameCaptured, this, [this](const VideoFrame& frame) {
            if (m_state.load() == RecordingState::Recording && !frame.image.isNull()) {
                m_diagnostics->recordCapturedFrame(frame.image);
                m_encoder->pushVideoFrame(frame);
            }
            if (AppSettings::instance().previewEnabled() && !frame.image.isNull()) {
                const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
                const qint64 minInterval = AppSettings::instance().lowResourceMode() ? 140 : 66;
                qint64 prev = m_lastPreviewEmitMs.load();
                if (nowMs - prev >= minInterval &&
                    m_lastPreviewEmitMs.compare_exchange_strong(prev, nowMs)) {
                    // Scale down on capture thread before handing off to UI thread
                    QImage previewImg = frame.image.scaled(480, 270, Qt::KeepAspectRatio, Qt::FastTransformation);
                    QMetaObject::invokeMethod(this, [this, previewImg = std::move(previewImg)]() {
                        emit previewFrameReady(previewImg);
                    }, Qt::QueuedConnection);
                }
            }
        }, Qt::DirectConnection);

        connect(m_capture, &ICaptureBackend::captureFpsUpdated, this, [this](double fps) {
            m_encoder->setCaptureFps(fps);
        }, Qt::DirectConnection);

        connect(m_capture, &ICaptureBackend::captureMethodChanged, this, [this](const QString& method) {
            m_diagnostics->setCaptureMethod(method);
            emit captureMethodChanged(method);
        });

        connect(m_capture, &ICaptureBackend::sourceStateChanged, this, [this](const QString& msg, bool /*minimized*/, bool closed) {
            m_diagnostics->addWarningOrError(msg);
            if (closed && m_state.load() != RecordingState::Idle) {
                HETA_LOG_WARN("Session", QString("Capture source closed during recording: %1").arg(msg));
                stop(tr("Recorded window closed. Saving captured video..."));
            }
        });

        connect(m_capture, &ICaptureBackend::captureError, this, [this](const QString& err) {
            m_diagnostics->addWarningOrError(err);
            if (m_state.load() != RecordingState::Idle) {
                emit sessionError(err);
                stop(err);
            }
        });
    }

    if (m_audio) {
        // DirectConnection ensures audio chunks never queue behind Qt UI paint events
        connect(m_audio, &IAudioBackend::mixedAudioReady, this, [this](const AudioChunk& chunk) {
            if (m_state.load() == RecordingState::Recording) {
                m_encoder->pushAudioChunk(chunk);
            }
        }, Qt::DirectConnection);

        connect(m_audio, &IAudioBackend::audioError, this, [this](const QString& err) {
            m_diagnostics->addWarningOrError(err);
        });
    }
}

RecordingSession::~RecordingSession() {
    if (m_state.load() != RecordingState::Idle) {
        stop();
    }
}

bool RecordingSession::start(const RecordingSessionConfig& config, QString* warningOut, QString* errorOut) {
    if (m_state.load() != RecordingState::Idle) {
        if (errorOut) *errorOut = tr("A recording is already active.");
        return false;
    }
    if (!m_capture || !config.source.isValid()) {
        if (errorOut) *errorOut = tr("Please select a Window or Display source first.");
        return false;
    }

    const QString saveFolder = AppSettings::instance().defaultSaveFolder();
    const auto diskCheck = DiskUtils::validateOutputDirectory(saveFolder, 50LL * 1024 * 1024);
    if (!diskCheck.ok) {
        if (errorOut) *errorOut = diskCheck.errorMessage;
        return false;
    }

    m_outputPath = StorageManager::createRawRecordingTempPath(saveFolder, config.format);
    m_outputSize = FormatUtils::computeAspectFitSize(config.source.geometry.size(), config.resolutionHeight);

    const bool allowHw = config.allowHardwareEncoding ||
                         (config.encoderPreference != "auto" && config.encoderPreference != "software");
    const QString chosenEncoder = HardwareEncoderDetector::chooseBestEncoder(
        config.encoderPreference, allowHw);

    const QString audioSummary = QString("Desktop=%1, Window=%2")
                                     .arg(config.desktopAudioEnabled ? "ON" : "OFF",
                                          config.windowAudioEnabled ? "ON" : "OFF");

    m_diagnostics->beginSession(
        config.source.id,
        config.source.name,
        config.source.type == CaptureSourceType::Window ? QStringLiteral("Window") : QStringLiteral("Display"),
        m_capture->backendName(),
        config.source.geometry.size(),
        config.fps,
        QString("%1 (preset=%2, crf=%3)").arg(chosenEncoder, config.encoderPreset).arg(config.crf),
        audioSummary,
        m_outputPath,
        AppSettings::instance().diagnosticMode());

    EncoderConfig encCfg;
    encCfg.outputPath = m_outputPath;
    encCfg.width = m_outputSize.width();
    encCfg.height = m_outputSize.height();
    encCfg.fps = config.fps;
    encCfg.crf = config.crf;
    encCfg.bitrateKbps = config.bitrateKbps;
    encCfg.preset = config.encoderPreset;
    encCfg.encoderName = chosenEncoder;
    encCfg.format = config.format;
    encCfg.includeAudio = (m_audio != nullptr);
    encCfg.maxFrameQueue = config.frameBufferDepth;

    if (!m_encoder->start(encCfg, errorOut)) {
        if (errorOut) m_diagnostics->addWarningOrError(*errorOut);
        m_lastDiagPath = m_diagnostics->finalizeAndSave();
        QFile::remove(m_outputPath);
        m_outputPath.clear();
        return false;
    }

    if (!m_capture->startCapture(config.source, config.fps, errorOut)) {
        if (errorOut) m_diagnostics->addWarningOrError(*errorOut);
        m_encoder->stop();
        m_lastDiagPath = m_diagnostics->finalizeAndSave();
        QFile::remove(m_outputPath);
        m_outputPath.clear();
        return false;
    }

    if (m_audio) {
        m_audio->setDesktopEnabled(config.desktopAudioEnabled);
        m_audio->setWindowEnabled(config.windowAudioEnabled);
        m_audio->setDesktopGain(static_cast<float>(config.desktopVolume) / 100.0f);
        m_audio->setWindowGain(static_cast<float>(config.windowVolume) / 100.0f);

        const QString appClass = config.source.detail.section(QStringLiteral(" • "), 0, 0).trimmed();
        const QString targetAppHint = (appClass.isEmpty() || appClass == config.source.name)
                                          ? config.source.name
                                          : QStringLiteral("%1 %2").arg(appClass, config.source.name);

        QString audioWarn;
        m_audio->start(config.desktopAudioEnabled,
                       config.windowAudioEnabled,
                       config.desktopAudioDeviceId,
                       config.source.processId,
                       targetAppHint,
                       &audioWarn);
        if (!audioWarn.isEmpty()) {
            m_diagnostics->addWarningOrError(audioWarn);
            if (warningOut) *warningOut = audioWarn;
        }
    }

    m_state.store(RecordingState::Recording);
    emit stateChanged(RecordingState::Recording);
    return true;
}

void RecordingSession::pause() {
    if (m_state.load() != RecordingState::Recording) return;
    m_encoder->setPaused(true);
    m_state.store(RecordingState::Paused);
    emit stateChanged(RecordingState::Paused);
    HETA_LOG_INFO("Session", QStringLiteral("Recording paused."));
}

void RecordingSession::resume() {
    if (m_state.load() != RecordingState::Paused) return;
    m_encoder->setPaused(false);
    m_state.store(RecordingState::Recording);
    emit stateChanged(RecordingState::Recording);
    HETA_LOG_INFO("Session", QStringLiteral("Recording resumed."));
}

void RecordingSession::stop(const QString& reason) {
    RecordingState prev = m_state.exchange(RecordingState::Idle);
    if (prev == RecordingState::Idle) return;

    const bool unexpected = !reason.isEmpty();
    m_capture->stopCapture();
    if (m_audio) {
        m_audio->stop();
    }
    m_encoder->stop();

    const EncodingStats finalStats = m_encoder->currentStats();
    m_diagnostics->updatePerformance(
        finalStats.captureFps,
        finalStats.currentFps,
        finalStats.encodedFrames,
        finalStats.droppedFrames,
        finalStats.encodingSpeed,
        finalStats.cpuUsagePercent,
        finalStats.activeEncoder);
    m_lastDiagPath = m_diagnostics->finalizeAndSave();

    emit stateChanged(RecordingState::Idle);
    emit sessionStopped(m_outputPath, unexpected, reason);
}

void RecordingSession::setDesktopAudioEnabled(bool enabled) {
    if (m_audio) m_audio->setDesktopEnabled(enabled);
}

void RecordingSession::setWindowAudioEnabled(bool enabled) {
    if (m_audio) m_audio->setWindowEnabled(enabled);
}

void RecordingSession::setDesktopVolume(int percent) {
    if (m_audio) m_audio->setDesktopGain(static_cast<float>(percent) / 100.0f);
}

void RecordingSession::setWindowVolume(int percent) {
    if (m_audio) m_audio->setWindowGain(static_cast<float>(percent) / 100.0f);
}

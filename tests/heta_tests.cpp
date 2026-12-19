#include <QtTest>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <cmath>

#include "audio/AudioFactory.h"
#include "audio/AudioMixer.h"
#include "capture/CaptureFactory.h"
#include "encoder/FFmpegEncoder.h"
#include "encoder/HardwareEncoderDetector.h"
#include "enhancement/VideoEnhancer.h"
#include "recorder/RecordingSession.h"
#include "settings/AppSettings.h"
#include "storage/StorageManager.h"
#include "storage/VideoProbe.h"
#include "utilities/DiskUtils.h"
#include "utilities/FormatUtils.h"

class HetaRecordTests : public QObject {
    Q_OBJECT

private slots:
    void testAspectRatioPreservation();
    void testHighResolutionSettingsAndLoadEstimates();
    void testAudioMixerIndependence();
    void testFFmpegEncodeProbeAndEnhance();
    void testFFmpegEncodeHighRes720pAnd1080p();
    void testStorageExport();
    void testLiveCaptureAndAudioSession();
    void testX11WindowSelectionResizeCloseAndCleanup();
};

void HetaRecordTests::testAspectRatioPreservation() {
    const QSize s16_9 = FormatUtils::computeAspectFitSize(QSize(1920, 1080), 480);
    QCOMPARE(s16_9.height(), 480);
    QCOMPARE(s16_9.width() % 2, 0);
    QCOMPARE(s16_9.width(), 854);

    const QSize s4_3 = FormatUtils::computeAspectFitSize(QSize(1024, 768), 480);
    QCOMPARE(s4_3.height(), 480);
    QCOMPARE(s4_3.width(), 640);

    const QSize s360 = FormatUtils::computeAspectFitSize(QSize(1366, 768), 360);
    QCOMPARE(s360.height(), 360);
    QCOMPARE(s360.width() % 2, 0);
    QVERIFY(std::abs((double(s360.width()) / s360.height()) - (1366.0 / 768.0)) < 0.02);

    const QSize s720 = FormatUtils::computeAspectFitSize(QSize(1920, 1080), 720);
    QCOMPARE(s720, QSize(1280, 720));

    const QSize s1080 = FormatUtils::computeAspectFitSize(QSize(1920, 1080), 1080);
    QCOMPARE(s1080, QSize(1920, 1080));

    const QSize s720_win = FormatUtils::computeAspectFitSize(QSize(1366, 735), 720);
    QCOMPARE(s720_win.height(), 720);
    QCOMPARE(s720_win.width() % 2, 0);
    QVERIFY(std::abs((double(s720_win.width()) / s720_win.height()) - (1366.0 / 735.0)) < 0.02);
}

void HetaRecordTests::testHighResolutionSettingsAndLoadEstimates() {
    auto& s = AppSettings::instance();
    const int origH = s.defaultResolutionHeight();
    const int origFps = s.defaultFps();
    const int origBitrate = s.targetBitrateKbps();

    for (int h : {360, 480, 720, 1080}) {
        s.setDefaultResolutionHeight(h);
        QCOMPARE(s.defaultResolutionHeight(), h);
    }
    s.setDefaultResolutionHeight(999);
    QCOMPARE(s.defaultResolutionHeight(), 480);

    s.setTargetBitrateKbps(6000);
    QCOMPARE(s.targetBitrateKbps(), 6000);

    s.setDefaultResolutionHeight(origH);
    s.setDefaultFps(origFps);
    s.setTargetBitrateKbps(origBitrate);

    FormatUtils::SystemSpecs lowSpecs;
    lowSpecs.logicalCores = 4;
    lowSpecs.totalRamMb = 4096;
    const auto lightEst = FormatUtils::estimateRecordingLoad(480, 30, false, QStringLiteral("ultrafast"), lowSpecs);
    QVERIFY(!lightEst.showWarning);

    const auto heavyEst = FormatUtils::estimateRecordingLoad(1080, 60, false, QStringLiteral("ultrafast"), lowSpecs);
    QVERIFY(heavyEst.showWarning);
    QVERIFY(FormatUtils::recommendedBitrateBps(1080, 60) > FormatUtils::recommendedBitrateBps(720, 30));
    QVERIFY(FormatUtils::recommendedBitrateBps(720, 30) > FormatUtils::recommendedBitrateBps(480, 30));
}

void HetaRecordTests::testAudioMixerIndependence() {
    AudioMixer mixer;
    std::vector<float> desk(960 * 2, 0.25f);
    std::vector<float> win(960 * 2, 0.50f);

    float dRms = 0, dPeak = 0, wRms = 0, wPeak = 0;

    // 1. Desktop ON, Window OFF
    mixer.reset();
    mixer.setDesktopEnabled(true);
    mixer.setWindowEnabled(false);
    mixer.pushDesktopSamples(desk.data(), 960);
    mixer.pushWindowSamples(win.data(), 960);
    auto chunk1 = mixer.mixFrames(960, 0, dRms, dPeak, wRms, wPeak);
    QVERIFY(std::abs(chunk1.samples[0] - 0.25f) < 0.01f);
    QVERIFY(dRms > 0.1f);
    QCOMPARE(wRms, 0.0f);

    // 2. Desktop OFF, Window ON
    mixer.reset();
    mixer.setDesktopEnabled(false);
    mixer.setWindowEnabled(true);
    mixer.pushDesktopSamples(desk.data(), 960);
    mixer.pushWindowSamples(win.data(), 960);
    auto chunk2 = mixer.mixFrames(960, 0, dRms, dPeak, wRms, wPeak);
    QVERIFY(std::abs(chunk2.samples[0] - 0.50f) < 0.01f);
    QCOMPARE(dRms, 0.0f);
    QVERIFY(wRms > 0.1f);

    // 3. Both ON
    mixer.reset();
    mixer.setDesktopEnabled(true);
    mixer.setWindowEnabled(true);
    mixer.pushDesktopSamples(desk.data(), 960);
    mixer.pushWindowSamples(win.data(), 960);
    auto chunk3 = mixer.mixFrames(960, 0, dRms, dPeak, wRms, wPeak);
    QVERIFY(std::abs(chunk3.samples[0] - 0.75f) < 0.01f);

    // 4. Both OFF
    mixer.reset();
    mixer.setDesktopEnabled(false);
    mixer.setWindowEnabled(false);
    mixer.pushDesktopSamples(desk.data(), 960);
    mixer.pushWindowSamples(win.data(), 960);
    auto chunk4 = mixer.mixFrames(960, 0, dRms, dPeak, wRms, wPeak);
    QCOMPARE(chunk4.samples[0], 0.0f);
}

void HetaRecordTests::testFFmpegEncodeProbeAndEnhance() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const QString rawPath = tmpDir.filePath("test_raw.mp4");
    EncoderConfig cfg;
    cfg.outputPath = rawPath;
    cfg.width = 640;
    cfg.height = 480;
    cfg.fps = 30;
    cfg.crf = 23;
    cfg.preset = "ultrafast";
    cfg.encoderName = HardwareEncoderDetector::chooseBestEncoder("software", false);
    cfg.format = "mp4";
    cfg.includeAudio = true;

    FFmpegEncoder encoder;
    QString err;
    QVERIFY2(encoder.start(cfg, &err), qPrintable(err));

    // Feed 60 frames (2 seconds @ 30 FPS) + synchronized 440 Hz stereo audio
    const qint64 frameNs = 1000000000LL / 30;
    for (int f = 0; f < 60; ++f) {
        QImage img(640, 480, QImage::Format_RGB32);
        img.fill(QColor(20, 30, 45));
        {
            QPainter p(&img);
            p.setBrush(QColor(76, 123, 244));
            p.setPen(Qt::NoPen);
            p.drawRect((f * 8) % 520, 180, 100, 100);
        }
        VideoFrame vf;
        vf.image = img;
        vf.timestampNs = 1000000000LL + static_cast<qint64>(f) * frameNs;
        encoder.pushVideoFrame(vf);

        AudioChunk ac;
        ac.sampleRate = 48000;
        ac.channels = 2;
        ac.timestampNs = vf.timestampNs;
        const int audioSamples = 1600; // 1/30th sec @ 48kHz
        ac.samples.resize(audioSamples * 2);
        for (int s = 0; s < audioSamples; ++s) {
            const float val = 0.2f * std::sin(2.0f * 3.14159265f * 440.0f * (f * audioSamples + s) / 48000.0f);
            ac.samples[s * 2] = val;
            ac.samples[s * 2 + 1] = val;
        }
        encoder.pushAudioChunk(ac);
        QThread::msleep(15);
    }

    QTest::qWait(400);
    encoder.stop();

    QVERIFY(QFile::exists(rawPath));
    const VideoMetadata meta = VideoProbe::probeFile(rawPath);
    QVERIFY(meta.valid);
    QCOMPARE(meta.width, 640);
    QCOMPARE(meta.height, 480);
    QVERIFY(meta.hasAudio);
    QVERIFY(meta.durationMs >= 1500 && meta.durationMs <= 2500);

    const QImage thumb = VideoProbe::extractThumbnail(rawPath, 320);
    QVERIFY(!thumb.isNull());

    // Now test post-recording Lanczos 720p enhancement
    const QString enhPath = tmpDir.filePath("test_enhanced_720p.mp4");
    VideoEnhancer enhancer;
    QSignalSpy spy(&enhancer, &VideoEnhancer::finished);
    EnhanceOptions opts;
    opts.inputPath = rawPath;
    opts.outputPath = enhPath;
    opts.targetResolution = EnhanceTargetResolution::HD720p;
    opts.mildSharpening = true;
    opts.lightweightDenoise = false;

    QVERIFY(enhancer.start(opts));
    QVERIFY(spy.wait(20000));
    QCOMPARE(spy.count(), 1);
    const QList<QVariant> args = spy.takeFirst();
    QVERIFY2(args.at(0).toBool(), qPrintable(args.at(2).toString()));

    const VideoMetadata enhMeta = VideoProbe::probeFile(enhPath);
    QVERIFY(enhMeta.valid);
    QCOMPARE(enhMeta.height, 720);
    QCOMPARE(enhMeta.width, 960); // 4:3 aspect ratio preserved!
    QVERIFY(enhMeta.hasAudio);
    // Original preserved untouched
    QVERIFY(QFile::exists(rawPath));
}

void HetaRecordTests::testFFmpegEncodeHighRes720pAnd1080p() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    for (const int h : {720, 1080}) {
        const QSize outSz = FormatUtils::computeAspectFitSize(QSize(16, 9), h);
        const QString outPath = tmpDir.filePath(QString("test_%1p.mp4").arg(h));
        EncoderConfig cfg;
        cfg.outputPath = outPath;
        cfg.width = outSz.width();
        cfg.height = outSz.height();
        cfg.fps = 30;
        cfg.crf = 23;
        cfg.preset = QStringLiteral("ultrafast");
        cfg.encoderName = HardwareEncoderDetector::chooseBestEncoder(QStringLiteral("software"), false);
        cfg.format = QStringLiteral("mp4");
        cfg.includeAudio = true;

        FFmpegEncoder encoder;
        QString err;
        QVERIFY2(encoder.start(cfg, &err), qPrintable(err));

        const qint64 frameNs = 1000000000LL / 30;
        for (int f = 0; f < 30; ++f) {
            QImage img(outSz, QImage::Format_RGB32);
            img.fill(QColor(24, 34, 52));
            {
                QPainter p(&img);
                p.setBrush(QColor(63, 185, 132));
                p.setPen(Qt::NoPen);
                p.drawRect((f * 20) % std::max(100, outSz.width() - 120), outSz.height() / 3, 120, 120);
            }
            VideoFrame vf;
            vf.image = img;
            vf.timestampNs = 1000000000LL + static_cast<qint64>(f) * frameNs;
            encoder.pushVideoFrame(vf);

            AudioChunk ac;
            ac.sampleRate = 48000;
            ac.channels = 2;
            ac.timestampNs = vf.timestampNs;
            ac.samples.assign(1600 * 2, 0.05f);
            encoder.pushAudioChunk(ac);
            QThread::msleep(10);
        }

        QTest::qWait(250);
        encoder.stop();

        QVERIFY(QFile::exists(outPath));
        const VideoMetadata meta = VideoProbe::probeFile(outPath);
        QVERIFY(meta.valid);
        QCOMPARE(meta.width, outSz.width());
        QCOMPARE(meta.height, outSz.height());
        QVERIFY(meta.hasAudio);
    }
}

void HetaRecordTests::testStorageExport() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString src = tmpDir.filePath("src.mp4");
    QFile f(src);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("dummy-video-bytes");
    f.close();

    const QString destDir = tmpDir.filePath("exports");
    QString outPath, err;
    QVERIFY2(StorageManager::exportVideoFile(src, destDir, "My_Test_Clip", false, &outPath, &err), qPrintable(err));
    QVERIFY(QFile::exists(outPath));
    QVERIFY(QFile::exists(src)); // Original never deleted
}

void HetaRecordTests::testLiveCaptureAndAudioSession() {
#ifdef HETA_PLATFORM_LINUX
    if (qEnvironmentVariableIsEmpty("DISPLAY")) {
        QSKIP("No X11 DISPLAY set; skipping live X11 capture test.");
    }
#endif
    auto capture = CaptureFactory::createBackend();
    auto audio = AudioFactory::createBackend();
    QVERIFY(capture != nullptr);
    QVERIFY(audio != nullptr);

    const auto displays = capture->enumerateDisplays();
    QVERIFY(!displays.isEmpty());

    RecordingSession session(capture.get(), audio.get());
    QSignalSpy stoppedSpy(&session, &RecordingSession::sessionStopped);

    RecordingSessionConfig cfg;
    cfg.source = displays.first();
    cfg.resolutionHeight = 480;
    cfg.fps = 30;
    cfg.format = QStringLiteral("mp4");
    cfg.desktopAudioEnabled = true;
    cfg.windowAudioEnabled = false;
    cfg.encoderPreference = QStringLiteral("software");
    cfg.encoderPreset = QStringLiteral("ultrafast");

    QString warn, err;
    QVERIFY2(session.start(cfg, &warn, &err), qPrintable(err));

    QTest::qWait(1200);
    session.pause();
    QCOMPARE(session.state(), RecordingState::Paused);
    QTest::qWait(600);
    session.resume();
    QCOMPARE(session.state(), RecordingState::Recording);
    QTest::qWait(1200);

    session.stop();
    QCOMPARE(stoppedSpy.count(), 1);

    const QString recordedPath = stoppedSpy.first().at(0).toString();
    QVERIFY(QFile::exists(recordedPath));

    const VideoMetadata meta = VideoProbe::probeFile(recordedPath);
    QVERIFY(meta.valid);
    QCOMPARE(meta.height, 480);
    QVERIFY(meta.hasAudio);
    QVERIFY2(meta.durationMs >= 1600 && meta.durationMs <= 3400,
             qPrintable(QString("Unexpected durationMs: %1").arg(meta.durationMs)));

    QFile::remove(recordedPath);
}

void HetaRecordTests::testX11WindowSelectionResizeCloseAndCleanup() {
#ifdef HETA_PLATFORM_LINUX
    if (qEnvironmentVariableIsEmpty("DISPLAY")) {
        QSKIP("No X11 DISPLAY set; skipping live X11 window regression test.");
    }

    // Spawn an independent-PID X11 window that maps, resizes, withdraws/minimizes, and closes cleanly.
    const QString pyScript = QStringLiteral(R"PY(
import ctypes, sys, time
x11 = ctypes.CDLL("libX11.so.6")
x11.XOpenDisplay.restype = ctypes.c_void_p
dpy = x11.XOpenDisplay(None)
if not dpy:
    sys.exit(1)
scr = x11.XDefaultScreen(dpy)
root = x11.XRootWindow(dpy, scr)
win = x11.XCreateSimpleWindow(dpy, root, 100, 100, 480, 360, 1, 0, 0x224488)
x11.XStoreName(dpy, win, b"HetaRegressionWindow")
# Also set _NET_WM_PID so window enumeration links PID
atom_pid = x11.XInternAtom(dpy, b"_NET_WM_PID", False)
atom_card = x11.XInternAtom(dpy, b"CARDINAL", False)
import os
pid = ctypes.c_ulong(os.getpid())
x11.XChangeProperty(dpy, win, atom_pid, atom_card, 32, 0, ctypes.byref(pid), 1)
x11.XMapWindow(dpy, win)
x11.XFlush(dpy)
print("MAPPED", flush=True)

for line in sys.stdin:
    cmd = line.strip()
    if cmd == "RESIZE":
        x11.XResizeWindow(dpy, win, 640, 420)
        x11.XFlush(dpy)
        print("RESIZED", flush=True)
    elif cmd == "MINIMIZE":
        x11.XIconifyWindow(dpy, win, scr)
        x11.XFlush(dpy)
        print("MINIMIZED", flush=True)
    elif cmd == "CLOSE":
        x11.XDestroyWindow(dpy, win)
        x11.XFlush(dpy)
        x11.XCloseDisplay(dpy)
        print("CLOSED", flush=True)
        break
)PY");

    QProcess childWin;
    childWin.start(QStringLiteral("python3"), {QStringLiteral("-u"), QStringLiteral("-c"), pyScript});
    QVERIFY2(childWin.waitForStarted(5000), "Failed to start helper X11 window process");
    QVERIFY2(childWin.waitForReadyRead(5000), "Helper X11 window did not map");
    QVERIFY(childWin.readAllStandardOutput().contains("MAPPED"));
    QTest::qWait(400);

    auto capture = CaptureFactory::createBackend();
    auto audio = AudioFactory::createBackend();
    QVERIFY(capture != nullptr);

    // 1. Enumerate windows with thumbnails=true (must not deadlock on X11ErrorGuard!)
    CaptureSourceInfo targetWin;
    for (int attempt = 0; attempt < 10 && !targetWin.isValid(); ++attempt) {
        const auto wins = capture->enumerateWindows(true);
        for (const auto& w : wins) {
            if (w.name == QStringLiteral("HetaRegressionWindow")) {
                targetWin = w;
                break;
            }
        }
        if (!targetWin.isValid()) QTest::qWait(150);
    }
    QVERIFY2(targetWin.isValid(), "Target X11 window was not enumerated by _NET_CLIENT_LIST");

    // 2. Capture preview snapshot (regression test for ~X11ErrorGuard use-after-free SIGSEGV)
    const QPixmap snap = capture->capturePreviewSnapshot(targetWin);
    QVERIFY(!snap.isNull());

    // 3. Start RecordingSession on the isolated window
    RecordingSession session(capture.get(), audio.get());
    QSignalSpy stoppedSpy(&session, &RecordingSession::sessionStopped);
    QSignalSpy stateSpy(capture.get(), &ICaptureBackend::sourceStateChanged);

    RecordingSessionConfig cfg;
    cfg.source = targetWin;
    cfg.resolutionHeight = 480;
    cfg.fps = 24;
    cfg.format = QStringLiteral("mp4");
    cfg.desktopAudioEnabled = false;
    cfg.windowAudioEnabled = false;
    cfg.encoderPreference = QStringLiteral("software");
    cfg.encoderPreset = QStringLiteral("ultrafast");

    QString warn, err;
    QVERIFY2(session.start(cfg, &warn, &err), qPrintable(err));
    QTest::qWait(400);

    // 4. Resize target window mid-recording
    childWin.write("RESIZE\n");
    childWin.waitForBytesWritten(1000);
    QTest::qWait(400);

    // 5. Minimize target window mid-recording
    childWin.write("MINIMIZE\n");
    childWin.waitForBytesWritten(1000);
    QTest::qWait(500);

    // 6. Close target window and verify graceful auto-stop + valid MP4 output
    childWin.write("CLOSE\n");
    childWin.waitForBytesWritten(1000);
    childWin.waitForFinished(3000);

    QTRY_COMPARE_WITH_TIMEOUT(stoppedSpy.count(), 1, 5000);
    const QString outPath = stoppedSpy.first().at(0).toString();
    const bool unexpected = stoppedSpy.first().at(1).toBool();
    QVERIFY(unexpected);
    QVERIFY(QFile::exists(outPath));

    const VideoMetadata meta = VideoProbe::probeFile(outPath);
    QVERIFY(meta.valid);
    QFile::remove(outPath);

    // 7. Verify post-close snapshot & startCapture fail safely without crashing
    const QPixmap deadSnap = capture->capturePreviewSnapshot(targetWin);
    QVERIFY(deadSnap.isNull());
    QString startErr;
    QVERIFY(!capture->startCapture(targetWin, 30, &startErr));
    QVERIFY(!startErr.isEmpty());
    Q_UNUSED(stateSpy);
#else
    QSKIP("X11 regression test only applies on Linux.");
#endif
}

QTEST_MAIN(HetaRecordTests)
#include "heta_tests.moc"

cmake_minimum_required(VERSION 3.21)

project(HetaRecord VERSION 1.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

option(HETA_BUILD_TESTS "Build automated unit and integration tests" ON)

if(WIN32)
    add_compile_definitions(
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE
        _WIN32_WINNT=0x0A00
        NTDDI_VERSION=0x0A00000B
    )
endif()

# Qt 6
if(UNIX AND NOT APPLE)
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg DBus)
else()
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg)
endif()

# FFmpeg detection
if(UNIX AND NOT APPLE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
        libavcodec
        libavformat
        libavutil
        libswscale
        libswresample
        libavfilter
    )
    pkg_check_modules(X11_CAPTURE REQUIRED IMPORTED_TARGET
        x11
        xext
        xfixes
        xrandr
        xcomposite
        xdamage
    )
    pkg_check_modules(LINUX_AUDIO REQUIRED IMPORTED_TARGET
        libpulse
        libpipewire-0.3
    )
elseif(WIN32)
    # Support FFMPEG_ROOT environment or CMake variable (e.g. BtbN FFmpeg shared/dev zip or vcpkg)
    if(NOT FFMPEG_ROOT AND DEFINED ENV{FFMPEG_ROOT})
        set(FFMPEG_ROOT "$ENV{FFMPEG_ROOT}")
    endif()

    find_path(FFMPEG_INCLUDE_DIR libavcodec/avcodec.h
        HINTS "${FFMPEG_ROOT}/include"
    )
    find_library(AVCODEC_LIB NAMES avcodec HINTS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/bin")
    find_library(AVFORMAT_LIB NAMES avformat HINTS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/bin")
    find_library(AVUTIL_LIB NAMES avutil HINTS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/bin")
    find_library(SWSCALE_LIB NAMES swscale HINTS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/bin")
    find_library(SWRESAMPLE_LIB NAMES swresample HINTS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/bin")
    find_library(AVFILTER_LIB NAMES avfilter HINTS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/bin")

    if(NOT FFMPEG_INCLUDE_DIR OR NOT AVCODEC_LIB OR NOT AVFORMAT_LIB OR NOT AVUTIL_LIB OR NOT SWSCALE_LIB OR NOT SWRESAMPLE_LIB OR NOT AVFILTER_LIB)
        message(FATAL_ERROR "FFmpeg libraries not found on Windows. Set -DFFMPEG_ROOT=<path-to-ffmpeg-dev> or use vcpkg.")
    endif()
endif()

set(HETA_CORE_SOURCES
    src/utilities/Logger.h
    src/utilities/Logger.cpp
    src/utilities/FormatUtils.h
    src/utilities/FormatUtils.cpp
    src/utilities/DiskUtils.h
    src/utilities/DiskUtils.cpp
    src/utilities/CaptureDiagnostics.h
    src/utilities/CaptureDiagnostics.cpp
    src/settings/AppSettings.h
    src/settings/AppSettings.cpp
    src/capture/CaptureTypes.h
    src/capture/ICaptureBackend.h
    src/capture/CaptureFactory.h
    src/capture/CaptureFactory.cpp
    src/audio/AudioTypes.h
    src/audio/IAudioBackend.h
    src/audio/AudioMixer.h
    src/audio/AudioMixer.cpp
    src/audio/AudioFactory.h
    src/audio/AudioFactory.cpp
    src/encoder/HardwareEncoderDetector.h
    src/encoder/HardwareEncoderDetector.cpp
    src/encoder/FFmpegEncoder.h
    src/encoder/FFmpegEncoder.cpp
    src/enhancement/VideoEnhancer.h
    src/enhancement/VideoEnhancer.cpp
    src/storage/VideoProbe.h
    src/storage/VideoProbe.cpp
    src/storage/StorageManager.h
    src/storage/StorageManager.cpp
    src/storage/RecordingLibrary.h
    src/storage/RecordingLibrary.cpp
    src/recorder/RecordingSession.h
    src/recorder/RecordingSession.cpp
)

if(UNIX AND NOT APPLE)
    list(APPEND HETA_CORE_SOURCES
        src/capture/linux/X11CaptureBackend.h
        src/capture/linux/X11CaptureBackend.cpp
        src/capture/linux/WaylandPortalBackend.h
        src/capture/linux/WaylandPortalBackend.cpp
        src/audio/linux/PulsePipeWireAudioBackend.h
        src/audio/linux/PulsePipeWireAudioBackend.cpp
    )
elseif(WIN32)
    list(APPEND HETA_CORE_SOURCES
        src/capture/windows/Win32CaptureBackend.h
        src/capture/windows/Win32CaptureBackend.cpp
        src/audio/windows/WasapiAudioBackend.h
        src/audio/windows/WasapiAudioBackend.cpp
    )
endif()

set(HETA_UI_SOURCES
    src/ui/ThemeManager.h
    src/ui/ThemeManager.cpp
    src/ui/IconHelper.h
    src/ui/IconHelper.cpp
    src/ui/widgets/LevelMeterWidget.h
    src/ui/widgets/LevelMeterWidget.cpp
    src/ui/widgets/PreviewWidget.h
    src/ui/widgets/PreviewWidget.cpp
    src/ui/widgets/RecordingCardWidget.h
    src/ui/widgets/RecordingCardWidget.cpp
    src/ui/dialogs/SourceSelectDialog.h
    src/ui/dialogs/SourceSelectDialog.cpp
    src/ui/dialogs/SourcePropertiesDialog.h
    src/ui/dialogs/SourcePropertiesDialog.cpp
    src/ui/dialogs/CompletionDialog.h
    src/ui/dialogs/CompletionDialog.cpp
    src/ui/dialogs/ExportDialog.h
    src/ui/dialogs/ExportDialog.cpp
    src/ui/dialogs/PlayerDialog.h
    src/ui/dialogs/PlayerDialog.cpp
    src/ui/pages/HomePage.h
    src/ui/pages/HomePage.cpp
    src/ui/pages/RecorderPage.h
    src/ui/pages/RecorderPage.cpp
    src/ui/pages/RecordingsPage.h
    src/ui/pages/RecordingsPage.cpp
    src/ui/pages/SettingsPage.h
    src/ui/pages/SettingsPage.cpp
    src/ui/pages/AboutPage.h
    src/ui/pages/AboutPage.cpp
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
)

add_library(heta_core STATIC ${HETA_CORE_SOURCES})

target_include_directories(heta_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(heta_core PUBLIC
    HETA_VERSION="${PROJECT_VERSION}"
)

target_link_libraries(heta_core PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
)

if(UNIX AND NOT APPLE)
    target_link_libraries(heta_core PUBLIC
        Qt6::DBus
        PkgConfig::FFMPEG
        PkgConfig::X11_CAPTURE
        PkgConfig::LINUX_AUDIO
    )
    target_compile_definitions(heta_core PUBLIC HETA_PLATFORM_LINUX=1)
elseif(WIN32)
    target_include_directories(heta_core PUBLIC "${FFMPEG_INCLUDE_DIR}")
    target_link_libraries(heta_core PUBLIC
        "${AVCODEC_LIB}"
        "${AVFORMAT_LIB}"
        "${AVUTIL_LIB}"
        "${SWSCALE_LIB}"
        "${SWRESAMPLE_LIB}"
        "${AVFILTER_LIB}"
        dwmapi
        gdi32
        user32
        ole32
        uuid
        avrt
        mmdevapi
        ksuser
        winmm
        dxgi
        d3d11
        shlwapi
        psapi
    )
    target_compile_definitions(heta_core PUBLIC HETA_PLATFORM_WINDOWS=1)
endif()

set(HETA_APP_SOURCES
    src/app/main.cpp
    ${HETA_UI_SOURCES}
    resources/heta_record.qrc
)

if(WIN32)
    list(APPEND HETA_APP_SOURCES packaging/windows/heta-record.rc)
    add_executable(heta-record WIN32 ${HETA_APP_SOURCES})
else()
    add_executable(heta-record ${HETA_APP_SOURCES})
endif()

target_link_libraries(heta-record PRIVATE heta_core)

if(UNIX AND NOT APPLE)
    install(TARGETS heta-record RUNTIME DESTINATION bin)
    install(FILES packaging/linux/heta-record.desktop DESTINATION share/applications)
    install(FILES resources/icons/app-logo.svg DESTINATION share/icons/hicolor/scalable/apps RENAME heta-record.svg)
elseif(WIN32)
    install(TARGETS heta-record RUNTIME DESTINATION .)
endif()

if(HETA_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(heta_tests tests/heta_tests.cpp)
    target_link_libraries(heta_tests PRIVATE heta_core Qt6::Test)
    add_test(NAME heta_tests COMMAND heta_tests)
endif()

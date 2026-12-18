QT += core gui qml quick network websockets svg
QT -= widgets

CONFIG += c++17
CONFIG(debug, debug|release) {
    CONFIG += qml_debug
}

TEMPLATE = app
TARGET = home_gui

isEmpty(BUILDROOT_OUTPUT) {
    BUILDROOT_OUTPUT = $$(BUILDROOT_OUTPUT)
}
isEmpty(BUILDROOT_OUTPUT) {
    RK3506_DEFAULT_BUILDROOT_OUTPUT = $$(HOME)/work/rockchip/luckfox/Lyra-sdk/buildroot/output/rockchip_rk3506_luckfox
    exists($$RK3506_DEFAULT_BUILDROOT_OUTPUT) {
        BUILDROOT_OUTPUT = $$RK3506_DEFAULT_BUILDROOT_OUTPUT
    }
}

RK3506_TOOLCHAIN_TRIPLE = arm-buildroot-linux-gnueabihf
RK3506_HOST_ROOT = $$BUILDROOT_OUTPUT/host
RK3506_SYSROOT = $$RK3506_HOST_ROOT/$$RK3506_TOOLCHAIN_TRIPLE/sysroot

SOURCES += \
    src/main.cpp \
    src/core/appconfig.cpp \
    src/core/configmanager.cpp \
    src/core/globalstate.cpp \
    src/core/imodule.cpp \
    src/core/modulemanager.cpp \
    src/core/networkutils.cpp \
    src/core/platformhelper.cpp \
    src/core/tstranslator.cpp \
    src/modules/homeassistant/homeassistantmodule.cpp \
    src/modules/video/backends/abstractvideobackend.cpp \
    src/modules/video/backends/gstreamervideobackend.cpp \
    src/modules/video/backends/libavvideobackend.cpp \
    src/modules/video/onvifclient.cpp \
    src/modules/video/cameratalkbackclient.cpp \
    src/modules/video/videobackendfactory.cpp \
    src/modules/video/videomodule.cpp \
    src/modules/video/videoplayer.cpp \
    src/modules/wifi/wifimodule.cpp \
    src/modules/xiaozhi/xiaozhimodule.cpp \
    src/ui/appcontroller.cpp \
    src/ui/bootsplash.cpp \
    src/ui/brightnesscontroller.cpp \
    src/liquidglass/glassruntime.cpp \
    src/ui/screenpowermanager.cpp \
    src/ui/holidayservice.cpp \
    src/ui/weatherservice.cpp \
    src/ui/videoitem.cpp

HEADERS += \
    src/core/appconfig.h \
    src/core/configmanager.h \
    src/core/globalstate.h \
    src/core/imodule.h \
    src/core/modulemanager.h \
    src/core/networkutils.h \
    src/core/platformhelper.h \
    src/core/tstranslator.h \
    src/modules/homeassistant/homeassistantmodule.h \
    src/modules/video/backends/abstractvideobackend.h \
    src/modules/video/backends/gstreamervideobackend.h \
    src/modules/video/backends/libavvideobackend.h \
    src/modules/video/onvifclient.h \
    src/modules/video/cameratalkbackclient.h \
    src/modules/video/videobackendfactory.h \
    src/modules/video/videomodule.h \
    src/modules/video/videoplayer.h \
    src/modules/wifi/wifimodule.h \
    src/modules/xiaozhi/xiaozhimodule.h \
    src/ui/appcontroller.h \
    src/ui/bootsplash.h \
    src/ui/brightnesscontroller.h \
    src/liquidglass/glassruntime.h \
    src/ui/screenpowermanager.h \
    src/ui/holidayservice.h \
    src/ui/weatherservice.h \
    src/ui/videoitem.h

RESOURCES += \
    resources/qml.qrc \
    resources/liquidglass.qrc

TRANSLATIONS += \
    i18n/home_gui_zh_CN.ts

DISTFILES += \
    config.yaml.example \
    config.yaml \
    README.md \
    docs/ARCHITECTURE.md \
    docs/CONFIG_REFERENCE.md \
    docs/XIAOZHI_PORT.md \
    src/ui/qml/HaSidebar.qml \
    src/ui/qml/RoomSensorsPanel.qml \
    src/ui/qml/VideoBottomDockCard.qml \
    src/ui/qml/VideoBottomStatusCard.qml \
    src/liquidglass/qml/LiquidGlassSurface.qml \
    src/liquidglass/qml/LiquidGlassButton.qml \
    src/liquidglass/qml/LiquidGlassSlider.qml \
    src/liquidglass/qml/GlassTheme.qml \
    src/liquidglass/qml/FrostedGlassOverlay.qml \
    src/liquidglass/qml/LiquidGlassTabBar.qml \
    src/liquidglass/qml/LiquidGlassChip.qml \
    src/liquidglass/qml/ScrollEdgeBlurView.qml \
    src/liquidglass/qml/LiquidGlassToast.qml \
    src/liquidglass/qml/LiquidGlassFab.qml \
    src/liquidglass/qml/LiquidGlassTabLayout.qml \
    src/liquidglass/qml/LiquidGlassChipGroup.qml \
    src/liquidglass/qml/LiquidGlassListItem.qml \
    src/liquidglass/qml/LiquidGlassListGroup.qml \
    src/liquidglass/qml/LiquidGlassDialog.qml \
    src/ui/qml/VideoPanel.qml \
    src/ui/qml/VideoSurface.qml \
    src/ui/qml/WeatherPopup.qml \
    src/ui/qml/WifiPopups.qml

INCLUDEPATH += \
    $$PWD/src \
    $$PWD/src/3rdparty

contains(CONFIG, rk3506) {
    message("Building home_gui for RK3506 with Buildroot output: $$BUILDROOT_OUTPUT")

    QMAKE_CROSS_COMPILE = $$RK3506_HOST_ROOT/bin/$$RK3506_TOOLCHAIN_TRIPLE-
    QMAKE_CC = $$QMAKE_CROSS_COMPILE"gcc"
    QMAKE_CXX = $$QMAKE_CROSS_COMPILE"g++"
    QMAKE_LINK = $$QMAKE_CXX
    QMAKE_AR = $$QMAKE_CROSS_COMPILE"ar cqs"
    QMAKE_STRIP = $$QMAKE_CROSS_COMPILE"strip"
    QMAKE_OBJCOPY = $$QMAKE_CROSS_COMPILE"objcopy"

    QMAKE_INCDIR += $$RK3506_SYSROOT/usr/include
    QMAKE_LIBDIR += $$RK3506_SYSROOT/usr/lib

    QMAKE_CFLAGS += --sysroot=$$RK3506_SYSROOT
    QMAKE_CXXFLAGS += --sysroot=$$RK3506_SYSROOT
    QMAKE_LFLAGS += --sysroot=$$RK3506_SYSROOT

    PKG_CONFIG_SYSROOT_DIR = $$RK3506_SYSROOT
    PKG_CONFIG_LIBDIR = $$RK3506_SYSROOT/usr/lib/pkgconfig:$$RK3506_SYSROOT/usr/share/pkgconfig
    QMAKE_RPATHDIR =

}

PKG_CONFIG_CMD = pkg-config
contains(CONFIG, rk3506) {
    PKG_CONFIG_CMD = PKG_CONFIG_SYSROOT_DIR=$$PKG_CONFIG_SYSROOT_DIR PKG_CONFIG_LIBDIR=$$PKG_CONFIG_LIBDIR pkg-config
}

android {
    ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android

    QMAKE_CFLAGS += -ffunction-sections -fdata-sections
    QMAKE_CXXFLAGS += -ffunction-sections -fdata-sections
    QMAKE_LFLAGS += -Wl,--gc-sections

    isEmpty(ANDROID_OPENSSL_ROOT) {
        ANDROID_OPENSSL_ROOT = $$(ANDROID_OPENSSL_ROOT)
    }
    isEmpty(ANDROID_OPENSSL_ROOT) {
        exists($$(HOME)/Android/android_openssl) {
            ANDROID_OPENSSL_ROOT = $$(HOME)/Android/android_openssl
        }
    }
    !isEmpty(ANDROID_OPENSSL_ROOT):exists($$ANDROID_OPENSSL_ROOT/openssl.pri) {
        include($$ANDROID_OPENSSL_ROOT/openssl.pri)
        message("Android OpenSSL included from $$ANDROID_OPENSSL_ROOT")
    }

    exists($$PWD/android/ffmpeg/lib/libavformat.a) {
        INCLUDEPATH += $$PWD/android/ffmpeg/include
        LIBS += -L$$PWD/android/ffmpeg/lib -lavformat -lavcodec -lswscale -lavutil -lz
        DEFINES += HOME_GUI_HAS_FFMPEG
        message("Android FFmpeg static libraries enabled")
    }
}

!android {
    FFMPEG_PACKAGES = libavformat libavcodec libswscale libavutil
    ffmpeg_probe = $$system($$PKG_CONFIG_CMD --exists $$FFMPEG_PACKAGES && echo yes)
    equals(ffmpeg_probe, yes) {
        FFMPEG_CFLAGS = $$system($$PKG_CONFIG_CMD --cflags $$FFMPEG_PACKAGES)
        FFMPEG_LIBS = $$system($$PKG_CONFIG_CMD --libs $$FFMPEG_PACKAGES)
        QMAKE_CFLAGS += $$FFMPEG_CFLAGS
        QMAKE_CXXFLAGS += $$FFMPEG_CFLAGS
        LIBS += $$FFMPEG_LIBS
        DEFINES += HOME_GUI_HAS_FFMPEG
        message("Enabling FFmpeg backend via pkg-config: $$FFMPEG_PACKAGES")
    } else {
        warning("FFmpeg development files not found. qmake project can be opened, but building requires: $$FFMPEG_PACKAGES")
    }
}

unix:!android:!ios {
    GSTREAMER_PACKAGES = gstreamer-1.0 gstreamer-app-1.0 gstreamer-video-1.0
    gst_probe = $$system($$PKG_CONFIG_CMD --exists $$GSTREAMER_PACKAGES && echo yes)
    equals(gst_probe, yes) {
        GSTREAMER_CFLAGS = $$system($$PKG_CONFIG_CMD --cflags $$GSTREAMER_PACKAGES)
        GSTREAMER_LIBS = $$system($$PKG_CONFIG_CMD --libs $$GSTREAMER_PACKAGES)
        QMAKE_CFLAGS += $$GSTREAMER_CFLAGS
        QMAKE_CXXFLAGS += $$GSTREAMER_CFLAGS
        LIBS += $$GSTREAMER_LIBS
        DEFINES += HOME_GUI_HAS_GSTREAMER
        message("Enabling GStreamer backend via pkg-config: $$GSTREAMER_PACKAGES")
    } else {
        message("GStreamer development files not found, building without GStreamer backend")
    }
}

ios {
    QMAKE_INFO_PLIST = ios/Info.plist.in
    QMAKE_ASSET_CATALOGS += ios/Assets.xcassets
    HEADERS += src/modules/video/talkbackaudio_ios.h
    OBJECTIVE_SOURCES += src/modules/video/talkbackaudio_ios.mm
    LIBS += -framework UIKit -framework Foundation -framework CoreGraphics -framework QuartzCore -framework Network -framework Security -framework SystemConfiguration -framework AVFoundation -framework AudioToolbox
}

equals(OUT_PWD, $$PWD) {
    contains(CONFIG, rk3506) {
        BUILD_OUTPUT_DIR = $$PWD/build-rk3506
    } else: android {
        BUILD_OUTPUT_DIR = $$PWD/build-android
    } else: ios {
        BUILD_OUTPUT_DIR = $$PWD/build-ios
    } else {
        BUILD_OUTPUT_DIR = $$PWD/build
    }
} else {
    BUILD_OUTPUT_DIR = $$OUT_PWD
}

DESTDIR = $$BUILD_OUTPUT_DIR
OBJECTS_DIR = $$BUILD_OUTPUT_DIR/.obj
MOC_DIR = $$BUILD_OUTPUT_DIR/.moc
RCC_DIR = $$BUILD_OUTPUT_DIR/.rcc
UI_DIR = $$BUILD_OUTPUT_DIR/.uic

# qmake does not have CMake's qt_add_qml_module resource pipeline. Compile
# the LiquidGlass shaders into the build directory and add them to a generated
# resource file so the QML qrc:/qt/qml/HomeGui/LiquidGlass paths work as well.
LIQUIDGLASS_SHADER_SOURCES = \
    $$PWD/src/liquidglass/shaders/liquid_glass_surface.vert \
    $$PWD/src/liquidglass/shaders/liquid_glass_surface.frag \
    $$PWD/src/liquidglass/shaders/frosted_glass.vert \
    $$PWD/src/liquidglass/shaders/frosted_glass.frag \
    $$PWD/src/liquidglass/shaders/liquid_glass_slider.frag \
    $$PWD/src/liquidglass/shaders/liquid_glass_tab_lens.frag

QSB_EXECUTABLE = $$[QT_HOST_BINS]/qsb
isEmpty(QSB_EXECUTABLE): QSB_EXECUTABLE = qsb

LIQUIDGLASS_SHADER_DIR = $$BUILD_OUTPUT_DIR/liquidglass-shaders
LIQUIDGLASS_SHADER_OUTPUTS = \
    $$LIQUIDGLASS_SHADER_DIR/liquid_glass_surface.vert.qsb \
    $$LIQUIDGLASS_SHADER_DIR/liquid_glass_surface.frag.qsb \
    $$LIQUIDGLASS_SHADER_DIR/frosted_glass.vert.qsb \
    $$LIQUIDGLASS_SHADER_DIR/frosted_glass.frag.qsb \
    $$LIQUIDGLASS_SHADER_DIR/liquid_glass_slider.frag.qsb \
    $$LIQUIDGLASS_SHADER_DIR/liquid_glass_tab_lens.frag.qsb

liquidglass_qsb.input = LIQUIDGLASS_SHADER_SOURCES
liquidglass_qsb.output = $$LIQUIDGLASS_SHADER_DIR/${QMAKE_FILE_BASE}${QMAKE_FILE_EXT}.qsb
liquidglass_qsb.commands = $$QMAKE_MKDIR $$LIQUIDGLASS_SHADER_DIR && $$QSB_EXECUTABLE --qt6 -b -o ${QMAKE_FILE_OUT} ${QMAKE_FILE_IN}
liquidglass_qsb.CONFIG += no_link target_predeps
QMAKE_EXTRA_COMPILERS += liquidglass_qsb

LIQUIDGLASS_SHADER_QRC = $$BUILD_OUTPUT_DIR/liquidglass-shaders.qrc
LIQUIDGLASS_SHADER_QRC_LINES = $$quote(<RCC>)
LIQUIDGLASS_SHADER_QRC_LINES += $$quote(<qresource prefix=\"/qt/qml/HomeGui/LiquidGlass\">)
LIQUIDGLASS_SHADER_QRC_LINES += $$quote(<file alias=\"shaders/liquid_glass_surface.vert.qsb\">$$LIQUIDGLASS_SHADER_DIR/liquid_glass_surface.vert.qsb</file>)
LIQUIDGLASS_SHADER_QRC_LINES += $$quote(<file alias=\"shaders/liquid_glass_surface.frag.qsb\">$$LIQUIDGLASS_SHADER_DIR/liquid_glass_surface.frag.qsb</file>)
LIQUIDGLASS_SHADER_QRC_LINES += $$quote(<file alias=\"shaders/frosted_glass.vert.qsb\">$$LIQUIDGLASS_SHADER_DIR/frosted_glass.vert.qsb</file>)
LIQUIDGLASS_SHADER_QRC_LINES += $$quote(<file alias=\"shaders/frosted_glass.frag.qsb\">$$LIQUIDGLASS_SHADER_DIR/frosted_glass.frag.qsb</file>)
LIQUIDGLASS_SHADER_QRC_LINES += $$quote(<file alias=\"shaders/liquid_glass_slider.frag.qsb\">$$LIQUIDGLASS_SHADER_DIR/liquid_glass_slider.frag.qsb</file>)
LIQUIDGLASS_SHADER_QRC_LINES += $$quote(<file alias=\"shaders/liquid_glass_tab_lens.frag.qsb\">$$LIQUIDGLASS_SHADER_DIR/liquid_glass_tab_lens.frag.qsb</file>)
LIQUIDGLASS_SHADER_QRC_LINES += $$quote(</qresource>) $$quote(</RCC>)
write_file($$LIQUIDGLASS_SHADER_QRC, LIQUIDGLASS_SHADER_QRC_LINES)
RESOURCES += $$LIQUIDGLASS_SHADER_QRC

target.path = $$DESTDIR
INSTALLS += target


defineTest(printBuildSummary) {
    message("home_gui target output: $$DESTDIR")
    return(true)
}

printBuildSummary()

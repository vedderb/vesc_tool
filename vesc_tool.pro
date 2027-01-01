#-------------------------------------------------
#
# Project created by QtCreator 2016-08-12T21:55:19
#
#-------------------------------------------------

# Version
VT_VERSION = 8.00
VT_INTRO_VERSION = 1
VT_CONFIG_VERSION = 4

# Set to 0 for stable versions and to test version number for development versions.
VT_IS_TEST_VERSION = 1

# GIT commit
VT_GIT_COMMIT = $$system(git rev-parse --short=8 HEAD)

VT_ANDROID_VERSION_ARMV7 = 221
VT_ANDROID_VERSION_ARM64 = 222

VT_ANDROID_VERSION = $$VT_ANDROID_VERSION_ARM64

# Ubuntu 18.04 (should work on raspbian buster too)
# sudo apt install qml-module-qt-labs-folderlistmodel qml-module-qtquick-extras qml-module-qtquick-controls2 qt5-default libqt5quickcontrols2-5 qtquickcontrols2-5-dev qtcreator qtcreator-doc libqt5serialport5-dev build-essential qml-module-qt3d qt3d5-dev qtdeclarative5-dev qtconnectivity5-dev qtmultimedia5-dev qtpositioning5-dev qtpositioning5-dev libqt5gamepad5-dev qml-module-qt-labs-settings qml-module-qt-labs-platform libqt5svg5-dev

DEFINES += VT_VERSION=$$VT_VERSION
DEFINES += VT_INTRO_VERSION=$$VT_INTRO_VERSION
DEFINES += VT_CONFIG_VERSION=$$VT_CONFIG_VERSION
DEFINES += VT_IS_TEST_VERSION=$$VT_IS_TEST_VERSION
DEFINES += VT_GIT_COMMIT=$$VT_GIT_COMMIT
QT_LOGGING_RULES="qt.qml.connections=false"
#CONFIG += qtquickcompiler

CONFIG += resources_big

ios: {
    QMAKE_CXXFLAGS_DEBUG += -Wall
}

android: {
    CONFIG += gnu++11
    ANDROID_MIN_SDK_VERSION = 28
    ANDROID_TARGET_SDK_VERSION = 36
    QMAKE_LFLAGS += -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384
    CONFIG       += build_mobile
}

!android: {
    CONFIG += c++11
}

!win32-msvc*: { !android: {
    QMAKE_CXXFLAGS += -Wno-deprecated-copy
}}

QMAKE_CXXFLAGS += -Wno-deprecated

# Build mobile GUI
#CONFIG += build_mobile

ios: {
    CONFIG    += build_mobile
    DEFINES   += QT_NO_PRINTER
}

# Debug build (e.g. F5 to reload QML files)
#DEFINES += DEBUG_BUILD

# CAN bus available
# Adding serialbus to Qt seems to break the serial port on static builds. TODO: Figure out why.
#DEFINES += HAS_CANBUS

# Positioning
#!win32: {
    DEFINES += HAS_POS
    DEFINES += HAS_BLUETOOTH
#}

!ios: {
    QT      += printsupport
!android: {
    # Serial port available
    DEFINES += HAS_SERIALPORT
}
}

win32: {
    DEFINES += _USE_MATH_DEFINES
    SOURCES += wintouchpad.cpp
    HEADERS += wintouchpad.h
    LIBS += -lole32 -luser32
}

# https://stackoverflow.com/questions/61444320/what-are-the-configure-options-for-qt-that-enable-dead-keys-usage
unix: {
!ios: {
    QTPLUGIN += composeplatforminputcontextplugin
}
}

# Options
#CONFIG += build_original
#CONFIG += build_platinum
#CONFIG += build_gold
#CONFIG += build_silver
#CONFIG += build_bronze
#CONFIG += build_free

QT       += core gui
QT       += widgets
QT       += network
QT       += quick
QT       += quickcontrols2
QT       += quickwidgets
QT       += svg
QT       += gui-private
QT       += openglwidgets
QT       += core5compat

contains(DEFINES, HAS_SERIALPORT) {
    QT       += serialport
}

contains(DEFINES, HAS_CANBUS) {
    QT       += serialbus
}

contains(DEFINES, HAS_BLUETOOTH) {
    QT       += bluetooth
}

contains(DEFINES, HAS_POS) {
    QT       += positioning
}

# Links the map plugin for the log viewer, static builds do not get it from the QML import
ios: QT += location

android: QT += core-private

ios | macx: {
    TARGET = "VESC Tool"
    CONFIG += sdk_no_version_check
}else: {
    android:{
        TARGET = "vesc_tool"
    }else:{

        TARGET = vesc_tool_$$VT_VERSION
    }
}

contains(ANDROID_TARGET_ARCH, arm64-v8a) {
    VT_ANDROID_VERSION = $$VT_ANDROID_VERSION_ARM64
}

contains(ANDROID_TARGET_ARCH, armeabi-v7a) {
    VT_ANDROID_VERSION = $$VT_ANDROID_VERSION_ARMV7
}

android: {
    manifest.input = $$PWD/android/AndroidManifest.xml.in
    manifest.output = $$PWD/android/AndroidManifest.xml
    QMAKE_SUBSTITUTES += manifest

    SOURCES += android/ridebridge.cpp

    # Qt does not come with the OpenSSL libraries that HTTPS needs on Android
    exists($$PWD/android_openssl/version) {
        for(abi, $$list(arm64-v8a armeabi-v7a)) {
            ANDROID_EXTRA_LIBS += $$PWD/android_openssl/$$abi/libcrypto_3.so $$PWD/android_openssl/$$abi/libssl_3.so
        }
    } else {
        warning("Run update_android_openssl.sh first, as HTTPS does not work in this build without it")
    }
}

TEMPLATE = app

# Executable icon and version info (Properties -> Details) for Windows.
# qmake generates the resource script from these.
win32 {
    RC_ICONS = res/vesc.ico
    VERSION = $$VT_VERSION
    QMAKE_TARGET_PRODUCT = "VESC Tool"
    QMAKE_TARGET_DESCRIPTION = "VESC Tool"
    QMAKE_TARGET_COPYRIGHT = "Copyright (C) 2016 - 2026 Benjamin Vedder"
}

release_macos {
    # brew install qt
    DESTDIR = build/macos
    OBJECTS_DIR = build/macos/obj
    MOC_DIR = build/macos/obj
    RCC_DIR = build/macos/obj
    UI_DIR = build/macos/obj
}

build_mobile {
    DEFINES += USE_MOBILE
}

SOURCES += main.cpp\
    bleuartdummy.cpp \
    codeloader.cpp \
    lispbytecode.cpp \
    ctolisp.cpp \
    datatypes.cpp \
    dbcfile.cpp \
    mainwindow.cpp \
    boardsetupwindow.cpp \
    packet.cpp \
    pollmanager.cpp \
    preferences.cpp \
    tcphub.cpp \
    udpserversimple.cpp \
    vbytearray.cpp \
    commands.cpp \
    configparams.cpp \
    configparam.cpp \
    vescinterface.cpp \
    parametereditor.cpp \
    digitalfiltering.cpp \
    setupwizardmotor.cpp \
    startupwizard.cpp \
    devicefiles.cpp \
    docarchive.cpp \
    fwarchive.cpp \
    utility.cpp \
    tcpserversimple.cpp \
    hexfile.cpp \
    virtualvesc.cpp \
    virtualvesclisp.cpp \
    virtualvescdash.cpp \
    virtualdisplay.cpp \
    virtualplant.cpp \
    phoneimu.cpp

HEADERS  += mainwindow.h \
    bleuartdummy.h \
    codeloader.h \
    lispbytecode.h \
    ctolisp.h \
    boardsetupwindow.h \
    packet.h \
    pollmanager.h \
    preferences.h \
    tcphub.h \
    udpserversimple.h \
    vbytearray.h \
    commands.h \
    datatypes.h \
    dbcfile.h \
    configparams.h \
    configparam.h \
    vescinterface.h \
    parametereditor.h \
    digitalfiltering.h \
    setupwizardmotor.h \
    startupwizard.h \
    devicefiles.h \
    docarchive.h \
    fwarchive.h \
    urls.h \
    utility.h \
    tcpserversimple.h \
    hexfile.h \
    virtualvesc.h \
    virtualdisplay.h \
    virtualplant.h \
    phoneimu.h

unix: {
!ios: {
    HEADERS += systemcommandexecutor.h
}
}

FORMS    += mainwindow.ui \
    boardsetupwindow.ui \
    parametereditor.ui \
    preferences.ui

contains(DEFINES, HAS_BLUETOOTH) {
    SOURCES += bleuart.cpp
    HEADERS += bleuart.h
}

include(pages/pages.pri)
include(widgets/widgets.pri)
include(mobile/mobile.pri)
include(map/map.pri)
include(lzokay/lzokay.pri)
include(heatshrink/heatshrink.pri)
include(zstd/zstd.pri)
# LispBM runs the Lisp code on the devices of the Virtual VESC. CONFIG += no_lispbm
# leaves it out, which is the default on iOS; CONFIG += lispbm keeps it there.
ios: !lispbm: CONFIG += no_lispbm
!no_lispbm {
    DEFINES += HAS_LISPBM
    include(lispBM/lispbm.pri)
    include(dashsim/dashsim.pri)
}
include(lispBM/lbmc.pri)
include(lisptools/lisptools.pri)
# The language model that answers questions about the help, writes LispBM code and checks spelling. CONFIG += no_llm leaves
# it out with all that is only there for it, which is always so in the mobile builds, as their interface does not use it.
build_mobile: CONFIG += no_llm
include(llm/llm.pri)
include(QCodeEditor/qcodeeditor.pri)
include(esp32/esp32.pri)
include(display_tool/display_tool.pri)
include(qmarkdowntextedit/qmarkdowntextedit.pri)
include(maddy/maddy.pri)
include(minimp3/minimp3.pri)

RESOURCES += res.qrc \
    res_custom_module.qrc \
    res_licenses.qrc \
    res_qml.qrc
# The documentation, examples, glossary and FAQ. update_documentation.sh gets them. Without them the program works too, and
# downloads them with Help > Update Documentation.
exists($$PWD/res_documentation.qrc) {
    RESOURCES += res_documentation.qrc
    RESOURCES += res/knowledge_base/knowledge_base.qrc
} else {
    message("Building without documentation and examples. Run ./update_documentation.sh first to include them.")
}
# update_packages.sh gets them. Without them the program works too, and downloads them with Update Archive.
exists($$PWD/vesc_pkg_all.rcc) {
    RESOURCES += res_packages.qrc
} else {
    message("Building without VESC Packages. Run ./update_packages.sh first to include them.")
}
RESOURCES += res/config/res_config.qrc
RESOURCES += res/qml_compat/res_qml_compat.qrc
# The interface of the mobile builds does not check spelling, and has fewer libraries
!build_mobile {
    RESOURCES += res/spelling/spelling.qrc
    RESOURCES += res_licenses_desktop.qrc
}

RESOURCES += res_fw_bms.qrc

build_original {
    RESOURCES += res_original.qrc
    DEFINES += VER_ORIGINAL
} else:build_platinum {
    RESOURCES += res_platinum.qrc
    DEFINES += VER_PLATINUM
} else:build_gold {
    RESOURCES += res_gold.qrc
    DEFINES += VER_GOLD
} else:build_silver {
    RESOURCES += res_silver.qrc
    DEFINES += VER_SILVER
} else:build_bronze {
    RESOURCES += res_bronze.qrc
    DEFINES += VER_BRONZE
} else:build_free {
    RESOURCES += res_free.qrc
    DEFINES += VER_FREE
} else {
    RESOURCES += res_neutral.qrc
    DEFINES += VER_NEUTRAL
}

DISTFILES += \
    android/AndroidManifest.xml \
    android/src/com/vedder/vesc/VForegroundService.java \
    android/src/com/vedder/vesc/RideService.java \
    android/src/com/vedder/vesc/Utils.java \
    android/src/com/vedder/vesc/PhoneImu.java

ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android

macx-clang:contains(QMAKE_HOST.arch, arm.*): {
    QMAKE_APPLE_DEVICE_ARCHS=arm64
}

macx {
    ICON        =  macos/appIcon.icns
    QMAKE_INFO_PLIST = macos/Info.plist
    DISTFILES += macos/Info.plist
    QMAKE_CFLAGS_RELEASE = $$QMAKE_CFLAGS_RELEASE_WITH_DEBUGINFO
    QMAKE_CXXFLAGS_RELEASE = $$QMAKE_CXXFLAGS_RELEASE_WITH_DEBUGINFO
    QMAKE_OBJECTIVE_CFLAGS_RELEASE = $$QMAKE_OBJECTIVE_CFLAGS_RELEASE_WITH_DEBUGINFO
    QMAKE_LFLAGS_RELEASE = $$QMAKE_LFLAGS_RELEASE_WITH_DEBUGINFO
    QMAKE_APPLE_DEVICE_ARCHS = x86_64 arm64
}

ios {
    include(ios/live_activity.pri)
    QMAKE_INFO_PLIST = ios/Info.plist
    HEADERS += ios/src/setIosParameters.h
    SOURCES += ios/src/setIosParameters.mm \
               ios/src/phoneImu.mm
    LIBS += -framework CoreMotion
    DISTFILES += ios/Info.plist \
                 ios/*.storyboard
    QMAKE_ASSET_CATALOGS = $$PWD/ios/Images.xcassets
    QMAKE_ASSET_CATALOGS_APP_ICON = "AppIcon"

    ios_artwork.files = $$files($$PWD/ios/iTunesArtwork*.png)
    QMAKE_BUNDLE_DATA += ios_artwork
    app_launch_images.files = $$files($$PWD/ios/LaunchImage*.png)
    QMAKE_BUNDLE_DATA += app_launch_images
    app_launch_screen.files = $$files($$PWD/ios/MyLaunchScreen.storyboard)
    QMAKE_BUNDLE_DATA += app_launch_screen

    #QMAKE_IOS_DEPLOYMENT_TARGET = 11.0

    disable_warning.name = GCC_WARN_64_TO_32_BIT_CONVERSION
    disable_warning.value = NO

    QMAKE_MAC_XCODE_SETTINGS += disable_warning

    # Note for devices: 1=iPhone, 2=iPad, 1,2=Universal.
    CONFIG -= warn_on
    QMAKE_APPLE_TARGETED_DEVICE_FAMILY = 1,2
}

unix {
    isEmpty(PREFIX) {
        PREFIX = /usr/local
    }
    BINDIR  = $$PREFIX/bin
    DATADIR = $$PREFIX/share
    CONFDIR = /etc
    isEmpty(VARDIR) {
        VARDIR  = /var/lib/$${TARGET}
    }

    INSTALLS += target config desktop icon32 vardir

    target.path = $$BINDIR

    config.path = $$CONFDIR
    config.files += $${TARGET}.conf

    desktop.path = $$DATADIR/applications
    desktop.files += $${TARGET}.desktop

    icon32.path = $$DATADIR/icons/hicolor/32x32/apps
    icon32.files += ./data/32x32/$${TARGET}.png

    vardir.path = $$VARDIR
    vardir.commands = true
}

CONFIG -= warn_on

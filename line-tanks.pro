QT += core gui widgets network multimedia
CONFIG += c++20 console
CONFIG -= app_bundle
TEMPLATE = app
TARGET = line-tanks

INCLUDEPATH += $$PWD/src

SOURCES += \
    src/app/main.cpp \
    src/app/GameWindow.cpp \
    src/app/LobbyWindow.cpp \
    src/core/World.cpp \
    src/core/Bot.cpp \
    src/core/Map.cpp \
    src/net/Net.cpp \
    src/tests/UnitTests.cpp \
    src/ui/Assets.cpp \
    src/ui/Audio.cpp \
    src/ui/GameView.cpp

HEADERS += \
    src/app/GameWindow.h \
    src/app/LobbyWindow.h \
    src/core/Types.h \
    src/core/Map.h \
    src/core/World.h \
    src/core/Bot.h \
    src/net/Net.h \
    src/ui/Assets.h \
    src/ui/Audio.h \
    src/ui/GameView.h

# 说明：本工程不使用 Q_OBJECT，因此无需 moc；保留此 .pro 仅为方便 Qt Creator 打开。

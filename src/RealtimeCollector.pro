QT += widgets sql network
CONFIG += c++17
TEMPLATE = app
TARGET = RealtimeCollector
win32:DEFINES += _WIN32_WINNT=0x0601

SOURCES += main.cpp mainwindow.cpp collector.cpp sampledao.cpp recordtools.cpp temperaturechart.cpp
HEADERS += mainwindow.h collector.h sampledao.h temperaturechart.h
RESOURCES += schema.qrc

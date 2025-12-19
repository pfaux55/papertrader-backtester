QT += core
QT -= gui widgets
CONFIG += console c++20
TEMPLATE = app
TARGET = papertrader_tests

INCLUDEPATH += \
    $$PWD/.. \
    $$PWD/../core \
    $$PWD/../core/models \
    $$PWD/../third_party/googletest/googlemock/include \
    $$PWD/../third_party/googletest/googletest/include \
    $$PWD/../third_party/googletest/googlemock \
    $$PWD/../third_party/googletest/googletest

SOURCES += \
    test_portfoliomanager.cpp \
    test_ordermanager_mock.cpp \
    test_portfoliomanager_more.cpp \
    test_ordermanager_more.cpp \
    test_executionsimulator.cpp \
    test_storagemanager.cpp \
    test_ohlccsvloader.cpp \
    ../core/portfoliomanager.cpp \
    ../core/ordermanager.cpp \
    ../core/executionsimulator.cpp \
    ../core/storagemanager.cpp \
    ../core/ohlccsvloader.cpp \
    ../third_party/googletest/googletest/src/gtest-all.cc \
    ../third_party/googletest/googlemock/src/gmock-all.cc \
    ../third_party/googletest/googlemock/src/gmock_main.cc

HEADERS += \
    ../core/portfoliomanager.h \
    ../core/ordermanager.h \
    ../core/orderfactory.h \
    ../core/executionsimulator.h \
    ../core/storagemanager.h \
    ../core/ohlccsvloader.h \
    ../core/models/order.h \
    ../core/models/position.h \
    ../core/models/portfoliosnapshot.h \
    ../core/models/quote.h \
    ../core/models/candle.h

# Linux builds of gtest/gmock may require pthread explicitly.
unix: LIBS += -pthread


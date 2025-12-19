QT += core gui widgets network websockets
CONFIG += c++20
TEMPLATE = app
TARGET = PaperTrader
# --- Local-only key for testing (REMOVE before commit) ---
DEFINES += FINNHUB_KEY=\\\"YOUR_FINNHUB_KEY_HERE\\\"



# -------------------------------------------------------
# --- Source files ---
SOURCES += \
    core/executionsimulator.cpp \
    main.cpp \
    core/papertraderapp.cpp \
    core/marketdataprovider.cpp \
    core/chartmanager.cpp \
    core/ordermanager.cpp \
    core/portfoliomanager.cpp \
    core/storagemanager.cpp \
    core/ohlccsvloader.cpp \
    core/backtestreportexporter.cpp \
    core/backtestmanager.cpp \
    ui/mainwindow.cpp \
    ui/chartwidget.cpp \
    ui/controllers/tradingcontroller.cpp \
    ui/controllers/chartcontroller.cpp \
    ui/controllers/backtestcontroller.cpp \
    ui/uitheme.cpp

# --- Header files ---
HEADERS += \
    core/executionsimulator.h \
    core/papertraderapp.h \
    core/marketdataprovider.h \
    core/chartmanager.h \
    core/ordermanager.h \
    core/orderfactory.h \
    core/portfoliomanager.h \
    core/storagemanager.h \
    core/ohlccsvloader.h \
    core/backtestreportexporter.h \
    core/backtestmanager.h \
    core/models/candle.h \
    core/models/quote.h \
    core/models/order.h \
    core/models/executionreport.h \
    core/models/position.h \
    core/models/portfoliosnapshot.h \
    ui/mainwindow.h \
    ui/chartwidget.h \
    ui/controllers/tradingcontroller.h \
    ui/controllers/chartcontroller.h \
    ui/controllers/backtestcontroller.h \
    ui/uitheme.h

# --- UI / Resources (enable once created) ---
# FORMS += ui/mainwindow.ui
# RESOURCES += resources/icons.qrc

# --- Include paths ---
INCLUDEPATH += \
    core \
    core/models \
    ui \
    ui/controllers

# --- Build output directories ---
DESTDIR     = $$PWD/bin
OBJECTS_DIR = $$PWD/build/obj
MOC_DIR     = $$PWD/build/moc
RCC_DIR     = $$PWD/build/rcc
UI_DIR      = $$PWD/build/ui

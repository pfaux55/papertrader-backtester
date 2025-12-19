#include "mainwindow.h"
#include "core/papertraderapp.h"
#include "core/backtestreportexporter.h"
#include "uitheme.h"

#include <QApplication>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QStatusBar>
#include <QSplitter>
#include <QToolButton>
#include <QListWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QGridLayout>
#include <QLabel>
#include <QDoubleValidator>
#include <QDate>
#include <QLocale>
#include <QJsonObject>
#include <QItemSelectionModel>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QSequentialAnimationGroup>
#include <QVariantAnimation>
#include <QEasingCurve>
#include <QAbstractAnimation>
#include <QSignalBlocker>
#include <QStyle>
#include <QStandardItemModel>
#include <QStackedWidget>
#include <QDateEdit>
#include <QSpinBox>
#include <QTimer>
#include <QMessageBox>
#include <QFileDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtGlobal>

#include <algorithm>
#include <functional>
#include <limits>

namespace {

struct IntervalOption {
    const char *label;
    const char *code;
    bool supportsSynthetic;
    bool supportsBinance;
    bool supportsStocks;
};

const IntervalOption kIntervalOptions[] = {
    {"1s",  "1s",  true,  true,  false },
    {"1m",  "1m",  true,  true,  true  },
    {"3m",  "3m",  true,  true,  false },
    {"5m",  "5m",  true,  true,  true  },
    {"15m", "15m", true,  true,  true  },
    {"30m", "30m", true,  true,  true  },
    {"1h",  "1h",  true,  true,  true  },
    {"2h",  "2h",  true,  true,  false },
    {"4h",  "4h",  true,  true,  false },
    {"1d",  "1d",  true,  true,  true  },
    {"1w",  "1w",  true,  true,  true  }
};

struct HistoryOption {
    const char *label;
    int bars;
};

const HistoryOption kHistoryOptions[] = {
    {"50 bars", 50},
    {"100 bars", 100},
    {"250 bars", 250},
    {"500 bars", 500},
    {"1000 bars", 1000}
};

QString sanitizeUserFilePath(QString path)
{
    path = path.trimmed();
    while (path.startsWith(QLatin1Char('"')) || path.startsWith(QLatin1Char('\'')))
        path.remove(0, 1);
    while (path.endsWith(QLatin1Char('"')) || path.endsWith(QLatin1Char('\'')))
        path.chop(1);
    path = path.trimmed();
    return QDir::fromNativeSeparators(path);
}

bool looksLikeCsvHeaderLine(const QString &line)
{
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty())
        return false;
    const QString first = trimmed.section(QLatin1Char(','), 0, 0).trimmed().toLower();
    return first.contains(QStringLiteral("time")) || first.contains(QStringLiteral("date"));
}

bool parseTimestampDate(const QString &text, QDate &outDate)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;

    bool numericOk = false;
    const qint64 numeric = trimmed.toLongLong(&numericOk);
    QDateTime dt;
    if (numericOk) {
        // Heuristic: treat 13-digit values as milliseconds, 10-digit as seconds.
        if (numeric >= 1000000000000LL) {
            dt = QDateTime::fromMSecsSinceEpoch(numeric, Qt::UTC);
        } else {
            dt = QDateTime::fromSecsSinceEpoch(numeric, Qt::UTC);
        }
    } else {
        dt = QDateTime::fromString(trimmed, Qt::ISODateWithMs);
        if (!dt.isValid())
            dt = QDateTime::fromString(trimmed, Qt::ISODate);
        if (dt.isValid())
            dt = dt.toUTC();

        if (!dt.isValid()) {
            dt = QDateTime::fromString(trimmed, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        }
    }

    if (!dt.isValid())
        return false;

    outDate = dt.date();
    return outDate.isValid();
}

bool parseCsvLineDate(const QString &line, QDate &outDate)
{
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')))
        return false;
    if (looksLikeCsvHeaderLine(trimmed))
        return false;

    const QString ts = trimmed.section(QLatin1Char(','), 0, 0);
    return parseTimestampDate(ts, outDate);
}

bool tryExtractOhlcCsvDateRange(const QString &filePath, QDate &outStart, QDate &outEnd)
{
    outStart = QDate();
    outEnd = QDate();

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    // First data row (non-empty, non-comment, non-header).
    while (!file.atEnd() && !outStart.isValid()) {
        const QString line = QString::fromUtf8(file.readLine());
        parseCsvLineDate(line, outStart);
    }
    if (!outStart.isValid())
        return false;

    // Last data row: scan a tail window so we don't read huge files twice.
    const qint64 size = file.size();
    const qint64 maxScanBytes = std::min<qint64>(size, 256 * 1024);
    qint64 scanBytes = std::min<qint64>(maxScanBytes, 16 * 1024);
    while (scanBytes <= maxScanBytes && !outEnd.isValid()) {
        const qint64 startPos = std::max<qint64>(0, size - scanBytes);
        file.seek(startPos);
        const QByteArray tail = file.read(size - startPos);
        const QList<QByteArray> lines = tail.split('\n');
        for (int i = lines.size() - 1; i >= 0; --i) {
            const QString line = QString::fromUtf8(lines.at(i));
            if (parseCsvLineDate(line, outEnd))
                break;
        }
        if (startPos == 0)
            break;
        scanBytes = std::min<qint64>(maxScanBytes, scanBytes * 2);
    }

    if (!outEnd.isValid())
        outEnd = outStart;
    if (outEnd < outStart)
        std::swap(outStart, outEnd);
    return true;
}

MarketDataProvider::FeedMode feedModeFromIndex(int index)
{
    switch (index) {
    case 1:
        return MarketDataProvider::FeedMode::Binance;
    case 2:
        return MarketDataProvider::FeedMode::Stocks;
    default:
        return MarketDataProvider::FeedMode::Synthetic;
    }
}

void animateSplitterSizes(QSplitter *splitter,
                          const QList<int> &startSizes,
                          const QList<int> &targetSizes,
                          const std::function<void()> &finished = {})
{
    if (!splitter) {
        if (finished)
            finished();
        return;
    }

    if (startSizes.size() != targetSizes.size()) {
        splitter->setSizes(targetSizes);
        if (finished)
            finished();
        return;
    }

    if (startSizes == targetSizes) {
        splitter->setSizes(targetSizes);
        if (finished)
            finished();
        return;
    }

    auto *animation = new QVariantAnimation(splitter);
    animation->setDuration(200);
    animation->setEasingCurve(QEasingCurve::InOutCubic);
    animation->setStartValue(0.0);
    animation->setEndValue(1.0);
    QObject::connect(animation, &QVariantAnimation::valueChanged,
                     splitter, [splitter, startSizes, targetSizes](const QVariant &value) {
                         const double progress = value.toDouble();
                         QList<int> newSizes;
                         newSizes.reserve(targetSizes.size());
                         for (int i = 0; i < targetSizes.size(); ++i) {
                             const int start = startSizes.at(i);
                             const int end = targetSizes.at(i);
                             const double interpolated = start + (end - start) * progress;
                             newSizes.append(static_cast<int>(interpolated));
                         }
                         splitter->setSizes(newSizes);
                     });
    QObject::connect(animation, &QVariantAnimation::finished,
                     splitter, [finished]() {
                         if (finished)
                             finished();
                     });
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

void fadeWidgetSwap(QWidget *widget, const std::function<void()> &swapAction)
{
    if (!widget) {
        if (swapAction)
            swapAction();
        return;
    }

    auto *effect = qobject_cast<QGraphicsOpacityEffect *>(widget->graphicsEffect());
    if (!effect) {
        effect = new QGraphicsOpacityEffect(widget);
        effect->setOpacity(1.0);
        widget->setGraphicsEffect(effect);
    }

    if (auto *existing = widget->findChild<QAbstractAnimation *>(QStringLiteral("__fadeSwap"))) {
        existing->stop();
        existing->deleteLater();
        effect->setOpacity(1.0);
    }

    auto *fadeOut = new QPropertyAnimation(effect, "opacity");
    fadeOut->setDuration(120);
    fadeOut->setEasingCurve(QEasingCurve::InOutCubic);
    fadeOut->setStartValue(effect->opacity());
    fadeOut->setEndValue(0.0);

    auto *fadeIn = new QPropertyAnimation(effect, "opacity");
    fadeIn->setDuration(160);
    fadeIn->setEasingCurve(QEasingCurve::InOutCubic);
    fadeIn->setStartValue(0.0);
    fadeIn->setEndValue(1.0);

    if (swapAction) {
        QObject::connect(fadeOut, &QPropertyAnimation::finished, widget, [swapAction]() {
            swapAction();
        });
    }

    auto *group = new QSequentialAnimationGroup(widget);
    group->setObjectName(QStringLiteral("__fadeSwap"));
    group->addAnimation(fadeOut);
    group->addAnimation(fadeIn);
    QObject::connect(group, &QSequentialAnimationGroup::finished, widget, [effect]() {
        if (effect)
            effect->setOpacity(1.0);
    });
    group->start(QAbstractAnimation::DeleteWhenStopped);
}

void animateOpacity(QWidget *widget, double endOpacity, int durationMs)
{
    if (!widget)
        return;

    if (auto *existing = widget->findChild<QAbstractAnimation *>(QStringLiteral("__fadeOpacity"))) {
        existing->stop();
    }

    auto *effect = qobject_cast<QGraphicsOpacityEffect *>(widget->graphicsEffect());
    if (!effect) {
        effect = new QGraphicsOpacityEffect(widget);
        effect->setOpacity(1.0);
        widget->setGraphicsEffect(effect);
    }

    auto *animation = new QPropertyAnimation(effect, "opacity", widget);
    animation->setObjectName(QStringLiteral("__fadeOpacity"));
    animation->setDuration(durationMs);
    animation->setEasingCurve(QEasingCurve::InOutCubic);
    animation->setStartValue(effect->opacity());
    animation->setEndValue(endOpacity);
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}
}

MainWindow::MainWindow(ChartController *chartController,
                       TradingController *tradingController,
                       BacktestController *backtestController,
                       QWidget *parent)
    : QMainWindow(parent),
    m_chart(new ChartWidget(this)),
    m_chartController(chartController),
    m_tradingController(tradingController),
    m_backtestController(backtestController)
{
    setupUi();
    setupConnections();
    loadStateFromStorage();

    setStatus(StatusTone::Neutral, tr("Disconnected"));
}

MainWindow::~MainWindow()
{
    persistSettings();
    persistWatchlist();
}

void MainWindow::setupUi()
{
    QWidget *central = new QWidget(this);
    QVBoxLayout *mainLayout = new QVBoxLayout(central);
    mainLayout->setContentsMargins(12, 12, 12, 12);
    mainLayout->setSpacing(10);

    QFrame *toolbar = new QFrame(this);
    toolbar->setObjectName("toolbar");
    toolbar->setFrameShape(QFrame::NoFrame);
    QHBoxLayout *toolbarLayout = new QHBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(16, 10, 16, 10);
    toolbarLayout->setSpacing(10);

    m_feedSelector = new QComboBox(this);
    m_feedSelector->addItems({"Synthetic", "Binance", "Stocks (Yahoo)"});

    m_intervalSelector = new QComboBox(this);
    populateIntervalSelector();

    m_historySelector = new QComboBox(this);
    populateHistorySelector();

    m_symbolEdit = new QLineEdit(this);
    updateSymbolPlaceholder(MarketDataProvider::FeedMode::Synthetic);

    m_startButton = new QPushButton("Start Feed", this);
    m_stopButton  = new QPushButton("Stop Feed", this);
    m_statusLabel = new QLabel("", this);
    m_statusLabel->setObjectName("statusLabel");
    m_statusLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    m_statusLabel->setMinimumWidth(120);

    toolbarLayout->addWidget(new QLabel("Feed:", this));
    toolbarLayout->addWidget(m_feedSelector);
    toolbarLayout->addWidget(new QLabel("Interval:", this));
    toolbarLayout->addWidget(m_intervalSelector);
    toolbarLayout->addWidget(new QLabel("History:", this));
    toolbarLayout->addWidget(m_historySelector);
    toolbarLayout->addWidget(new QLabel("Symbol:", this));
    toolbarLayout->addWidget(m_symbolEdit, 1);
    toolbarLayout->addWidget(m_startButton);
    toolbarLayout->addWidget(m_stopButton);
    toolbarLayout->addWidget(m_statusLabel);
    toolbarLayout->addStretch(1);

    QLabel *modeLabel = new QLabel(tr("Mode:"), this);
    toolbarLayout->addWidget(modeLabel);
    QWidget *modeSwitch = new QWidget(this);
    QHBoxLayout *modeLayout = new QHBoxLayout(modeSwitch);
    modeLayout->setContentsMargins(0, 0, 0, 0);
    modeLayout->setSpacing(4);
    m_tradeModeButton = new QPushButton(tr("Trade"), this);
    m_backtestModeButton = new QPushButton(tr("Backtest"), this);
    m_tradeModeButton->setCheckable(true);
    m_backtestModeButton->setCheckable(true);
    m_tradeModeButton->setChecked(true);
    m_tradeModeButton->setObjectName("modeSegment");
    m_backtestModeButton->setObjectName("modeSegment");
    m_tradeModeButton->setProperty("segment", "left");
    m_backtestModeButton->setProperty("segment", "right");
    modeLayout->addWidget(m_tradeModeButton);
    modeLayout->addWidget(m_backtestModeButton);
    toolbarLayout->addWidget(modeSwitch);

    m_themeToggle = new QToolButton(this);
    m_themeToggle->setObjectName("themeToggle");
    m_themeToggle->setCheckable(true);
    m_themeToggle->setChecked(false);
    m_themeToggle->setText(QStringLiteral("🌙"));
    m_themeToggle->setToolTip(tr("Switch to Light Mode"));
    m_themeToggle->setAutoRaise(false);
    toolbarLayout->addWidget(m_themeToggle);

    m_watchlistToggle = new QToolButton(this);
    m_watchlistToggle->setObjectName("panelToggle");
    m_watchlistToggle->setCheckable(true);
    m_watchlistToggle->setChecked(true);
    m_watchlistToggle->setIcon(style()->standardIcon(QStyle::SP_FileDialogListView));
    m_watchlistToggle->setToolTip(tr("Hide watchlist"));
    m_watchlistToggle->setAutoRaise(false);
    m_watchlistToggle->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_watchlistToggle->setProperty("panelRole", "watchlist");
    m_watchlistToggle->setToolButtonStyle(Qt::ToolButtonIconOnly);

    m_orderToggleButton = new QToolButton(this);
    m_orderToggleButton->setObjectName("panelToggle");
    m_orderToggleButton->setCheckable(true);
    m_orderToggleButton->setChecked(true);
    m_orderToggleButton->setText(tr("Trade"));
    m_orderToggleButton->setToolTip(tr("Hide trade ticket"));
    m_orderToggleButton->setAutoRaise(false);
    m_orderToggleButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_orderToggleButton->setProperty("panelRole", "trade");
    m_orderToggleButton->setToolButtonStyle(Qt::ToolButtonTextOnly);

    m_portfolioToggleButton = new QToolButton(this);
    m_portfolioToggleButton->setObjectName("panelToggle");
    m_portfolioToggleButton->setCheckable(true);
    m_portfolioToggleButton->setChecked(true);
    m_portfolioToggleButton->setText(tr("Portfolio"));
    m_portfolioToggleButton->setToolTip(tr("Hide portfolio"));
    m_portfolioToggleButton->setAutoRaise(false);
    m_portfolioToggleButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_portfolioToggleButton->setProperty("panelRole", "portfolio");
    m_portfolioToggleButton->setToolButtonStyle(Qt::ToolButtonTextOnly);

    // Build a TradingView-inspired layout: central chart, right-side drawers, bottom portfolio dock.
    QSplitter *verticalSplit = new QSplitter(Qt::Vertical, this);
    verticalSplit->setChildrenCollapsible(false);
    verticalSplit->setHandleWidth(2);

    QWidget *topArea = new QWidget(verticalSplit);
    QVBoxLayout *topLayout = new QVBoxLayout(topArea);
    topLayout->setContentsMargins(0, 0, 0, 0);
    topLayout->setSpacing(8);

    QSplitter *horizontalSplit = new QSplitter(Qt::Horizontal, topArea);
    horizontalSplit->setChildrenCollapsible(false);
    horizontalSplit->setHandleWidth(2);
    horizontalSplit->setCollapsible(1, true);
    horizontalSplit->setCollapsible(2, true);

    QFrame *chartPanel = new QFrame(horizontalSplit);
    chartPanel->setObjectName("chartPanel");
    QVBoxLayout *chartLayout = new QVBoxLayout(chartPanel);
    chartLayout->setContentsMargins(0, 0, 0, 0);
    chartLayout->addWidget(m_chart);

    QFrame *orderPanel = new QFrame(horizontalSplit);
    orderPanel->setObjectName("orderPanel");
    buildOrderPanel(orderPanel);

    QFrame *watchlistPanel = new QFrame(horizontalSplit);
    watchlistPanel->setObjectName("watchlistPanel");
    buildWatchlistPanel(watchlistPanel);

    horizontalSplit->addWidget(chartPanel);
    horizontalSplit->addWidget(orderPanel);
    horizontalSplit->addWidget(watchlistPanel);
    horizontalSplit->setStretchFactor(0, 1);
    horizontalSplit->setStretchFactor(1, 0);
    horizontalSplit->setStretchFactor(2, 0);

    topLayout->addWidget(horizontalSplit);

    QFrame *portfolioPanel = new QFrame(verticalSplit);
    portfolioPanel->setObjectName("portfolioPanel");
    buildPortfolioPanel(portfolioPanel);

    verticalSplit->addWidget(topArea);
    verticalSplit->addWidget(portfolioPanel);
    verticalSplit->setStretchFactor(0, 1);
    verticalSplit->setStretchFactor(1, 0);
    verticalSplit->setCollapsible(1, true);

    m_horizontalSplit = horizontalSplit;
    m_verticalSplit = verticalSplit;
    m_chartPanelWidget = chartPanel;
    m_orderPanelWidget = orderPanel;
    m_watchlistPanelWidget = watchlistPanel;
    m_topAreaWidget = topArea;
    m_portfolioPanelWidget = portfolioPanel;

    m_savedWatchlistWidth = watchlistPanel->sizeHint().width();
    m_savedOrderWidth = orderPanel->sizeHint().width();
    m_savedPortfolioHeight = portfolioPanel->sizeHint().height();

    QWidget *edgeDock = new QWidget(this);
    edgeDock->setObjectName("edgeDock");
    edgeDock->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    QVBoxLayout *edgeLayout = new QVBoxLayout(edgeDock);
    edgeLayout->setContentsMargins(0, 0, 0, 0);
    edgeLayout->setSpacing(12);
    edgeLayout->addWidget(m_watchlistToggle, 0, Qt::AlignRight | Qt::AlignTop);
    edgeLayout->addWidget(m_orderToggleButton, 0, Qt::AlignRight | Qt::AlignTop);
    edgeLayout->addStretch(1);
    edgeLayout->addWidget(m_portfolioToggleButton, 0, Qt::AlignRight | Qt::AlignBottom);

    QHBoxLayout *contentRow = new QHBoxLayout();
    contentRow->setContentsMargins(0, 0, 0, 0);
    contentRow->setSpacing(10);
    contentRow->addWidget(verticalSplit, 1);
    contentRow->addWidget(edgeDock, 0);

    mainLayout->addWidget(toolbar);
    mainLayout->addLayout(contentRow, 1);

    toggleOrderPanel(true, false);
    toggleWatchlistPanel(true, false);
    togglePortfolioPanel(true, false);

    setCentralWidget(central);
    setWindowTitle("PaperTrader - Market Feed Viewer");
    resize(1280, 720);
    statusBar()->setVisible(false);

    updateIntervalOptionsForMode(feedModeFromIndex(m_feedSelector->currentIndex()));
    applyTheme(m_theme);
    updateToolbarState();
}

void MainWindow::buildWatchlistPanel(QFrame *panel)
{
    QVBoxLayout *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);

    QHBoxLayout *header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    QLabel *title = new QLabel("Watchlist", panel);
    title->setObjectName("sectionTitle");
    header->addWidget(title);
    header->addStretch(1);
    layout->addLayout(header);

    m_watchlistContainer = new QWidget(panel);
    QVBoxLayout *containerLayout = new QVBoxLayout(m_watchlistContainer);
    containerLayout->setContentsMargins(0, 0, 0, 0);
    containerLayout->setSpacing(8);

    QHBoxLayout *inputLayout = new QHBoxLayout();
    inputLayout->setContentsMargins(0, 0, 0, 0);
    inputLayout->setSpacing(6);
    m_watchlistInput = new QLineEdit(panel);
    m_watchlistInput->setPlaceholderText("Add symbol");
    m_watchlistAddButton = new QPushButton("Add", panel);
    m_watchlistRemoveButton = new QPushButton("Remove", panel);
    m_watchlistAddButton->setProperty("accent", "neutral");
    m_watchlistRemoveButton->setProperty("accent", "neutral");
    inputLayout->addWidget(m_watchlistInput, 1);
    inputLayout->addWidget(m_watchlistAddButton);
    inputLayout->addWidget(m_watchlistRemoveButton);

    m_watchlistView = new QListWidget(panel);
    m_watchlistView->setAlternatingRowColors(true);
    m_watchlistView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_watchlistView->setFrameShape(QFrame::NoFrame);
    m_watchlistView->setUniformItemSizes(true);
    m_watchlistView->setSpacing(2);
    m_watchlistView->setMinimumWidth(180);

    containerLayout->addLayout(inputLayout);
    containerLayout->addWidget(m_watchlistView, 1);

    layout->addWidget(m_watchlistContainer);
}

void MainWindow::buildOrderPanel(QFrame *panel)
{
    QVBoxLayout *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);

    QHBoxLayout *header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    QLabel *title = new QLabel("Order Entry", panel);
    title->setObjectName("sectionTitle");
    header->addWidget(title);
    header->addStretch(1);
    layout->addLayout(header);

    m_orderContainer = new QWidget(panel);
    QVBoxLayout *containerLayout = new QVBoxLayout(m_orderContainer);
    containerLayout->setContentsMargins(0, 0, 0, 0);
    containerLayout->setSpacing(10);

    m_orderModeStack = new QStackedWidget(m_orderContainer);
    m_tradeTicketPage = new QWidget(m_orderModeStack);
    QVBoxLayout *tradeLayout = new QVBoxLayout(m_tradeTicketPage);
    tradeLayout->setContentsMargins(0, 0, 0, 0);
    tradeLayout->setSpacing(10);

    QGridLayout *form = new QGridLayout();
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(6);

    m_orderTypeCombo = new QComboBox(panel);
    m_orderTypeCombo->addItems({"Market", "Limit", "Stop"});

    m_orderSideCombo = new QComboBox(panel);
    m_orderSideCombo->addItems({"Buy", "Sell"});

    m_orderQtyEdit = new QLineEdit(panel);
    m_orderQtyEdit->setPlaceholderText("Quantity");
    m_qtyValidator = new QDoubleValidator(0.000001, 1e9, m_quantityPrecision, this);
    m_qtyValidator->setNotation(QDoubleValidator::StandardNotation);
    m_orderQtyEdit->setValidator(m_qtyValidator);

    m_orderPriceEdit = new QLineEdit(panel);
    m_orderPriceEdit->setPlaceholderText("Price");
    m_priceValidator = new QDoubleValidator(0.0, 1e9, 8, this);
    m_priceValidator->setNotation(QDoubleValidator::StandardNotation);
    m_orderPriceEdit->setValidator(m_priceValidator);

    form->addWidget(new QLabel("Type", panel), 0, 0);
    form->addWidget(m_orderTypeCombo, 0, 1);
    form->addWidget(new QLabel("Side", panel), 0, 2);
    form->addWidget(m_orderSideCombo, 0, 3);
    form->addWidget(new QLabel("Qty", panel), 1, 0);
    form->addWidget(m_orderQtyEdit, 1, 1);
    form->addWidget(new QLabel("Price", panel), 1, 2);
    form->addWidget(m_orderPriceEdit, 1, 3);

    tradeLayout->addLayout(form);

    QHBoxLayout *buttonRow = new QHBoxLayout();
    buttonRow->setSpacing(8);
    m_placeOrderButton = new QPushButton("Place Order", panel);
    m_cancelOrderButton = new QPushButton("Cancel Selected", panel);
    m_cancelOrderButton->setEnabled(false);
    m_placeOrderButton->setObjectName("tradeActionButton");
    m_placeOrderButton->setProperty("accent", "buy");
    m_cancelOrderButton->setProperty("accent", "neutral");
    buttonRow->addWidget(m_placeOrderButton, 1);
    buttonRow->addWidget(m_cancelOrderButton, 1);
    tradeLayout->addLayout(buttonRow);

    QLabel *ordersHeader = new QLabel("Orders", panel);
    ordersHeader->setObjectName("sectionTitle");
    tradeLayout->addWidget(ordersHeader);

    m_ordersTable = new QTableWidget(panel);
    m_ordersTable->setColumnCount(10);
    m_ordersTable->setHorizontalHeaderLabels({"ID", "Symbol", "Side", "Type", "Requested", "Working", "Filled", "Price", "Fee", "Status"});
    m_ordersTable->horizontalHeader()->setStretchLastSection(true);
    m_ordersTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_ordersTable->horizontalHeader()->setHighlightSections(false);
    m_ordersTable->verticalHeader()->setVisible(false);
    m_ordersTable->verticalHeader()->setDefaultSectionSize(28);
    m_ordersTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_ordersTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_ordersTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_ordersTable->setShowGrid(false);
    m_ordersTable->setAlternatingRowColors(true);
    m_ordersTable->setFrameShape(QFrame::NoFrame);
    m_ordersTable->setWordWrap(false);
    tradeLayout->addWidget(m_ordersTable, 1);

    m_orderModeStack->addWidget(m_tradeTicketPage);

    m_backtestPage = new QWidget(m_orderModeStack);
    buildBacktestPanel(m_backtestPage);
    m_orderModeStack->addWidget(m_backtestPage);

    containerLayout->addWidget(m_orderModeStack);
    layout->addWidget(m_orderContainer);

    updateOrderPriceVisibility();
    updateOrderButtonAccent();
}

void MainWindow::buildBacktestPanel(QWidget *panel)
{
    QVBoxLayout *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    QGridLayout *form = new QGridLayout();
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(6);

    m_btDataSourceCombo = new QComboBox(panel);
    m_btDataSourceCombo->addItems({tr("Synthetic"), tr("Binance"), tr("Stocks"), tr("CSV (OHLC)")});
    m_btStartDateEdit = new QDateEdit(QDate::currentDate().addDays(-30), panel);
    m_btStartDateEdit->setCalendarPopup(true);
    m_btEndDateEdit = new QDateEdit(QDate::currentDate(), panel);
    m_btEndDateEdit->setCalendarPopup(true);

    m_btInitialCapitalEdit = new QLineEdit(panel);
    m_btInitialCapitalEdit->setPlaceholderText(tr("Initial capital"));
    m_btInitialCapitalEdit->setText(QStringLiteral("100000"));
    m_btRiskEdit = new QLineEdit(panel);
    m_btRiskEdit->setPlaceholderText(tr("Risk % per trade"));
    m_btRiskEdit->setText(QStringLiteral("2.0"));

    m_btStrategyCombo = new QComboBox(panel);
    m_btStrategyCombo->addItems({tr("Passive Hold"), tr("Moving Average")});
    m_btFastSpin = new QSpinBox(panel);
    m_btFastSpin->setRange(2, 100);
    m_btFastSpin->setValue(5);
    m_btSlowSpin = new QSpinBox(panel);
    m_btSlowSpin->setRange(3, 500);
    m_btSlowSpin->setValue(20);
    m_btFastSpin->setEnabled(false);
    m_btSlowSpin->setEnabled(false);

    m_btCsvPathEdit = new QLineEdit(panel);
    m_btCsvPathEdit->setPlaceholderText(tr("timestamp,open,high,low,close,volume"));
    m_btBrowseCsvButton = new QPushButton(tr("Browse"), panel);

    form->addWidget(new QLabel(tr("Data Source"), panel), 0, 0);
    form->addWidget(m_btDataSourceCombo, 0, 1);
    form->addWidget(new QLabel(tr("From"), panel), 0, 2);
    form->addWidget(m_btStartDateEdit, 0, 3);
    form->addWidget(new QLabel(tr("To"), panel), 0, 4);
    form->addWidget(m_btEndDateEdit, 0, 5);

    form->addWidget(new QLabel(tr("Initial Capital"), panel), 1, 0);
    form->addWidget(m_btInitialCapitalEdit, 1, 1);
    form->addWidget(new QLabel(tr("Risk %"), panel), 1, 2);
    form->addWidget(m_btRiskEdit, 1, 3);

    form->addWidget(new QLabel(tr("Strategy"), panel), 2, 0);
    form->addWidget(m_btStrategyCombo, 2, 1);
    form->addWidget(new QLabel(tr("Fast Period"), panel), 2, 2);
    form->addWidget(m_btFastSpin, 2, 3);
    form->addWidget(new QLabel(tr("Slow Period"), panel), 2, 4);
    form->addWidget(m_btSlowSpin, 2, 5);

    form->addWidget(new QLabel(tr("OHLC CSV"), panel), 3, 0);
    form->addWidget(m_btCsvPathEdit, 3, 1, 1, 4);
    form->addWidget(m_btBrowseCsvButton, 3, 5);

    layout->addLayout(form);

    QHBoxLayout *actionRow = new QHBoxLayout();
    actionRow->setSpacing(8);
    m_btRunButton = new QPushButton(tr("Run Backtest"), panel);
    m_btRunButton->setProperty("accent", "buy");
    m_btResetButton = new QPushButton(tr("Reset"), panel);
    m_btResetButton->setProperty("accent", "neutral");
    m_btExportButton = new QPushButton(tr("Export"), panel);
    m_btExportButton->setProperty("accent", "neutral");
    m_btExportButton->setEnabled(false);
    actionRow->addWidget(m_btRunButton);
    actionRow->addWidget(m_btResetButton);
    actionRow->addWidget(m_btExportButton);
    layout->addLayout(actionRow);

    QLabel *tradesHeader = new QLabel(tr("Completed Trades"), panel);
    tradesHeader->setObjectName("sectionTitle");
    layout->addWidget(tradesHeader);

    m_tradesTable = new QTableWidget(panel);
    m_tradesTable->setColumnCount(7);
    m_tradesTable->setHorizontalHeaderLabels(
        {tr("Symbol"), tr("Entry"), tr("Exit"), tr("Qty"), tr("Entry Px"), tr("Exit Px"), tr("P&L")});
    m_tradesTable->horizontalHeader()->setStretchLastSection(true);
    m_tradesTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_tradesTable->horizontalHeader()->setHighlightSections(false);
    m_tradesTable->verticalHeader()->setVisible(false);
    m_tradesTable->verticalHeader()->setDefaultSectionSize(28);
    m_tradesTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_tradesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tradesTable->setShowGrid(false);
    m_tradesTable->setAlternatingRowColors(true);
    m_tradesTable->setFrameShape(QFrame::NoFrame);
    m_tradesTable->setWordWrap(false);
    layout->addWidget(m_tradesTable, 1);
}

void MainWindow::buildPortfolioPanel(QFrame *panel)
{
    QVBoxLayout *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);

    QHBoxLayout *header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    QLabel *title = new QLabel("Portfolio", panel);
    title->setObjectName("sectionTitle");
    header->addWidget(title);
    header->addStretch(1);
    m_resetAccountButton = new QPushButton(tr("Reset Account"), panel);
    m_resetAccountButton->setProperty("accent", "neutral");
    m_resetAccountButton->setToolTip(tr("Clear all orders and reset the portfolio to the default starting cash."));
    header->addWidget(m_resetAccountButton);
    layout->addLayout(header);

    m_portfolioContent = new QWidget(panel);
    QVBoxLayout *contentLayout = new QVBoxLayout(m_portfolioContent);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(12);

    QGridLayout *metrics = new QGridLayout();
    metrics->setHorizontalSpacing(18);
    metrics->setVerticalSpacing(6);

    auto addMetric = [&](int row, int column, const QString &labelText, QLabel *&valueLabel) {
        QLabel *label = new QLabel(labelText, panel);
        valueLabel = new QLabel("$0.00", panel);
        valueLabel->setObjectName("metricValue");
        metrics->addWidget(label, row, column * 2);
        metrics->addWidget(valueLabel, row, column * 2 + 1);
    };

    addMetric(0, 0, tr("Account Balance"), m_balanceLabel);
    addMetric(0, 1, tr("Equity"), m_equityLabel);
    addMetric(0, 2, tr("Realized P&L"), m_realizedLabel);
    addMetric(1, 0, tr("Unrealized P&L"), m_unrealizedLabel);
    addMetric(1, 1, tr("Account Margin"), m_accountMarginLabel);
    addMetric(1, 2, tr("Order Margin"), m_orderMarginLabel);
    addMetric(2, 0, tr("Available Funds"), m_availableFundsLabel);

    contentLayout->addLayout(metrics);

    m_positionsTable = new QTableWidget(panel);
    m_positionsTable->setColumnCount(5);
    m_positionsTable->setHorizontalHeaderLabels({"Symbol", "Qty", "Avg Price", "Last", "Unrealized"});
    m_positionsTable->horizontalHeader()->setStretchLastSection(true);
    m_positionsTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_positionsTable->horizontalHeader()->setHighlightSections(false);
    m_positionsTable->verticalHeader()->setVisible(false);
    m_positionsTable->verticalHeader()->setDefaultSectionSize(28);
    m_positionsTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_positionsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_positionsTable->setShowGrid(false);
    m_positionsTable->setAlternatingRowColors(true);
    m_positionsTable->setFrameShape(QFrame::NoFrame);
    m_positionsTable->setWordWrap(false);
    contentLayout->addWidget(m_positionsTable, 1);

    m_backtestSummaryWidget = new QWidget(panel);
    QVBoxLayout *summaryLayout = new QVBoxLayout(m_backtestSummaryWidget);
    summaryLayout->setContentsMargins(0, 0, 0, 0);
    summaryLayout->setSpacing(8);

    auto buildMetricRow = [&](const QString &labelText, QLabel *&valueLabel) {
        QHBoxLayout *row = new QHBoxLayout();
        QLabel *label = new QLabel(labelText, panel);
        valueLabel = new QLabel(QStringLiteral("-"), panel);
        valueLabel->setObjectName("metricValue");
        row->addWidget(label);
        row->addStretch(1);
        row->addWidget(valueLabel);
        summaryLayout->addLayout(row);
    };

    buildMetricRow(tr("Initial Capital"), m_btInitialValueLabel);
    buildMetricRow(tr("Final Equity"), m_btFinalEquityLabel);
    buildMetricRow(tr("Net P&L"), m_btNetPnlLabel);
    buildMetricRow(tr("Max Drawdown"), m_btDrawdownLabel);
    buildMetricRow(tr("Win Rate"), m_btWinRateLabel);
    buildMetricRow(tr("Trade Count"), m_btTradeCountLabel);
    summaryLayout->addStretch(1);

    m_portfolioStack = new QStackedWidget(panel);
    m_portfolioStack->addWidget(m_portfolioContent);
    m_portfolioStack->addWidget(m_backtestSummaryWidget);

    layout->addWidget(m_portfolioStack, 1);
}

void MainWindow::populateIntervalSelector()
{
    if (!m_intervalSelector)
        return;

    m_intervalSelector->clear();
    m_intervalSelector->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    int index = 0;
    for (const IntervalOption &opt : kIntervalOptions) {
        const QString label = QString::fromLatin1(opt.label);
        const QString code = QString::fromLatin1(opt.code);
        m_intervalSelector->addItem(label);
        m_intervalSelector->setItemData(index, code, Qt::UserRole);
        m_intervalSelector->setItemData(index, opt.supportsSynthetic, Qt::UserRole + 1);
        m_intervalSelector->setItemData(index, opt.supportsBinance, Qt::UserRole + 2);
        m_intervalSelector->setItemData(index, opt.supportsStocks, Qt::UserRole + 3);
        ++index;
    }
    if (m_intervalSelector->count() > 0)
        m_intervalSelector->setCurrentIndex(0);
}

void MainWindow::updateIntervalOptionsForMode(MarketDataProvider::FeedMode mode)
{
    if (!m_intervalSelector)
        return;

    auto *model = qobject_cast<QStandardItemModel *>(m_intervalSelector->model());
    if (model) {
        for (int i = 0; i < model->rowCount(); ++i) {
            const bool enabled = intervalSupportedAtIndex(i, mode);
            if (QStandardItem *item = model->item(i))
                item->setEnabled(enabled);
        }
    }

    const QString current = selectedIntervalCode();
    if (!intervalSupportedForMode(current, mode)) {
        for (int i = 0; i < m_intervalSelector->count(); ++i) {
            if (intervalSupportedAtIndex(i, mode)) {
                const QSignalBlocker blocker(m_intervalSelector);
                m_intervalSelector->setCurrentIndex(i);
                break;
            }
        }
        applySelectedInterval(false);
    }
}

void MainWindow::populateHistorySelector()
{
    if (!m_historySelector)
        return;

    m_historySelector->clear();
    int index = 0;
    for (const HistoryOption &opt : kHistoryOptions) {
        m_historySelector->addItem(QString::fromLatin1(opt.label));
        m_historySelector->setItemData(index, opt.bars, Qt::UserRole);
        ++index;
    }
    if (m_historySelector->count() > 0)
        m_historySelector->setCurrentIndex(2); // Default to ~250 bars
}

bool MainWindow::intervalSupportedAtIndex(int index, MarketDataProvider::FeedMode mode) const
{
    if (!m_intervalSelector)
        return false;
    int role = Qt::UserRole + 1;
    switch (mode) {
    case MarketDataProvider::FeedMode::Binance:
        role = Qt::UserRole + 2;
        break;
    case MarketDataProvider::FeedMode::Stocks:
        role = Qt::UserRole + 3;
        break;
    case MarketDataProvider::FeedMode::Synthetic:
    default:
        role = Qt::UserRole + 1;
        break;
    }
    return m_intervalSelector->itemData(index, role).toBool();
}

bool MainWindow::intervalSupportedForMode(const QString &code,
                                          MarketDataProvider::FeedMode mode) const
{
    if (!m_intervalSelector)
        return false;
    const QString target = code.trimmed().toLower();
    for (int i = 0; i < m_intervalSelector->count(); ++i) {
        const QString value = m_intervalSelector->itemData(i, Qt::UserRole).toString().toLower();
        if (value == target)
            return intervalSupportedAtIndex(i, mode);
    }
    return false;
}

QString MainWindow::selectedIntervalCode() const
{
    if (!m_intervalSelector)
        return QString();
    QString code = m_intervalSelector->currentData(Qt::UserRole).toString();
    return code.isEmpty() ? QStringLiteral("1s") : code;
}

void MainWindow::setIntervalSelection(const QString &code)
{
    if (!m_intervalSelector)
        return;
    const QString target = code.trimmed().toLower();
    for (int i = 0; i < m_intervalSelector->count(); ++i) {
        const QString value = m_intervalSelector->itemData(i, Qt::UserRole).toString().toLower();
        if (value == target) {
            m_intervalSelector->setCurrentIndex(i);
            return;
        }
    }
    if (m_intervalSelector->count() > 0)
        m_intervalSelector->setCurrentIndex(0);
}

int MainWindow::selectedHistoryDepth() const
{
    if (!m_historySelector)
        return 250;
    const int value = m_historySelector->currentData(Qt::UserRole).toInt();
    return value > 0 ? value : 250;
}

void MainWindow::setHistorySelection(int depth)
{
    if (!m_historySelector)
        return;
    for (int i = 0; i < m_historySelector->count(); ++i) {
        if (m_historySelector->itemData(i, Qt::UserRole).toInt() == depth) {
            m_historySelector->setCurrentIndex(i);
            return;
        }
    }
}

void MainWindow::applyHistoryDepth(bool restartFeed)
{
    const int depth = selectedHistoryDepth();
    if (m_chartController)
        m_chartController->setHistoryDepth(depth);
    if (restartFeed)
        restartActiveFeed();
}

void MainWindow::restartActiveFeed()
{
    if (!m_feedRunning || !m_chartController)
        return;
    QString symbol = m_chartController->lastSymbol();
    if (symbol.isEmpty() && m_symbolEdit)
        symbol = m_symbolEdit->text().trimmed();
    if (symbol.isEmpty())
        return;
    m_chartController->startFeed(symbol);
}

void MainWindow::applySelectedInterval(bool restartFeed)
{
    const QString interval = selectedIntervalCode();
    if (interval.isEmpty())
        return;
    if (m_chartController)
        m_chartController->setCandleInterval(interval);

    if (restartFeed)
        restartActiveFeed();
}

void MainWindow::setupConnections()
{
    connect(m_tradeModeButton, &QPushButton::clicked, this, [this]() { onModeChanged(false); });
    connect(m_backtestModeButton, &QPushButton::clicked, this, [this]() { onModeChanged(true); });

    connect(m_feedSelector, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onFeedModeChanged);
    connect(m_intervalSelector, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onIntervalChanged);
    connect(m_historySelector, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onHistoryDepthChanged);

    connect(m_startButton, &QPushButton::clicked, this, &MainWindow::onStartFeed);
    connect(m_stopButton, &QPushButton::clicked, this, &MainWindow::onStopFeed);

    connect(m_watchlistToggle, &QToolButton::toggled,
            this, &MainWindow::onWatchlistToggled);
    connect(m_orderToggleButton, &QToolButton::toggled,
            this, &MainWindow::onOrderPanelToggled);
    connect(m_portfolioToggleButton, &QToolButton::toggled,
            this, &MainWindow::onPortfolioToggled);
    connect(m_watchlistAddButton, &QPushButton::clicked,
            this, &MainWindow::onAddWatchlistSymbol);
    connect(m_watchlistRemoveButton, &QPushButton::clicked,
            this, &MainWindow::onRemoveWatchlistSymbol);

    connect(m_watchlistView, &QListWidget::itemDoubleClicked,
            this, &MainWindow::onWatchlistSymbolActivated);
    connect(m_watchlistView, &QListWidget::itemActivated,
            this, &MainWindow::onWatchlistSymbolActivated);
    connect(m_watchlistView, &QListWidget::itemSelectionChanged, this, [this]() {
        m_watchlistRemoveButton->setEnabled(m_watchlistView->currentItem());
    });

    connect(m_orderTypeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onOrderTypeChanged);
    connect(m_orderSideCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onOrderSideChanged);
    connect(m_placeOrderButton, &QPushButton::clicked,
            this, &MainWindow::onPlaceOrder);
    connect(m_cancelOrderButton, &QPushButton::clicked,
            this, &MainWindow::onCancelSelectedOrder);
    connect(m_ordersTable, &QTableWidget::itemSelectionChanged,
            this, &MainWindow::onOrderSelectionChanged);
    if (m_resetAccountButton)
        connect(m_resetAccountButton, &QPushButton::clicked,
                this, &MainWindow::onResetAccount);

    connect(m_themeToggle, &QToolButton::toggled,
            this, &MainWindow::onThemeToggled);
    if (m_btRunButton)
        connect(m_btRunButton, &QPushButton::clicked, this, &MainWindow::onRunBacktest);
    if (m_btResetButton)
        connect(m_btResetButton, &QPushButton::clicked, this, &MainWindow::onResetBacktest);
    if (m_btExportButton)
        connect(m_btExportButton, &QPushButton::clicked, this, &MainWindow::onExportBacktestReport);

    auto syncBacktestCsvInputs = [this]() {
        if (!m_btCsvPathEdit)
            return;

        const QString sanitized = sanitizeUserFilePath(m_btCsvPathEdit->text());
        if (sanitized != m_btCsvPathEdit->text())
            m_btCsvPathEdit->setText(sanitized);

        if (sanitized.isEmpty())
            return;

        if (m_btDataSourceCombo && m_btDataSourceCombo->currentIndex() != 3)
            m_btDataSourceCombo->setCurrentIndex(3); // CSV (OHLC)

        const QFileInfo info(sanitized);
        if (!info.exists() || !info.isFile())
            return;

        if (!m_btStartDateEdit || !m_btEndDateEdit)
            return;

        QDate startDate;
        QDate endDate;
        if (!tryExtractOhlcCsvDateRange(sanitized, startDate, endDate))
            return;

        m_btStartDateEdit->setDate(startDate);
        m_btEndDateEdit->setDate(endDate);
    };
    if (m_btBrowseCsvButton) {
        connect(m_btBrowseCsvButton, &QPushButton::clicked, this, [this, syncBacktestCsvInputs]() {
            const QString path = QFileDialog::getOpenFileName(
                this,
                tr("Select OHLC CSV"),
                QString(),
                tr("CSV Files (*.csv);;All Files (*)"));
            if (!path.isEmpty() && m_btCsvPathEdit) {
                m_btCsvPathEdit->setText(path);
                syncBacktestCsvInputs();
            }
        });
    }
    if (m_btCsvPathEdit) {
        connect(m_btCsvPathEdit, &QLineEdit::editingFinished,
                this, [syncBacktestCsvInputs]() { syncBacktestCsvInputs(); });
    }
    if (m_btStrategyCombo) {
        connect(m_btStrategyCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [this](int index) {
                    const bool moving = index == 1;
                    if (m_btFastSpin) m_btFastSpin->setEnabled(moving);
                    if (m_btSlowSpin) m_btSlowSpin->setEnabled(moving);
                });
    }

    if (m_chartController) {
        connect(m_chartController, &ChartController::candleReceived,
                m_chart, &ChartWidget::appendCandle);
        connect(m_chartController, &ChartController::lastPriceChanged,
                this, [this](const QString &symbol, double price) {
                    m_lastSymbol = symbol;
                    m_lastPrice = price;
                });
        connect(m_chartController, &ChartController::quoteUpdated,
                this, [this](const Quote &quote) {
                    m_lastQuote = quote;
                    if (!quote.symbol.isEmpty())
                        m_lastSymbol = quote.symbol;
                    const double reference = quote.last > 0.0 ? quote.last : quote.mid();
                    m_lastPrice = reference;
                });
        connect(m_chartController, &ChartController::connectionStateChanged,
                this, [this](bool connected) {
                    setStatus(connected ? StatusTone::Success : StatusTone::Neutral,
                              connected ? tr("Connected") : tr("Disconnected"));
                });
        connect(m_chartController, &ChartController::feedStarted,
                this, [this](const QString &symbol, MarketDataProvider::FeedMode) {
                    m_chart->clearCandles();
                    m_lastSymbol = symbol;
                    if (m_chart)
                        m_chart->setSymbol(symbol.toUpper());
                    m_lastPrice = 0.0;
                    m_lastQuote = {};
                    m_feedRunning = true;
                    m_lastQuote.symbol = symbol;
                    setWindowTitle(QString("PaperTrader - %1 (%2)")
                                       .arg(symbol)
                                       .arg(m_feedSelector->currentText()));
                    setStatus(StatusTone::Info, tr("Connecting…"));
                });
        connect(m_chartController, &ChartController::feedStopped,
                this, [this]() {
                    m_chart->clearCandles();
                    m_lastSymbol.clear();
                    if (m_chart)
                        m_chart->setSymbol(QString());
                    m_lastPrice = 0.0;
                    m_lastQuote = {};
                    m_feedRunning = false;
                    setStatus(StatusTone::Neutral, tr("Disconnected"));
                    setWindowTitle("PaperTrader - Market Feed Viewer");
                });
    }

    if (m_horizontalSplit) {
        connect(m_horizontalSplit, &QSplitter::splitterMoved, this, [this](int, int) {
            if (m_orderPanelWidget && m_orderPanelWidget->isVisible()) {
                const int w = m_orderPanelWidget->width();
                if (w > 0)
                    m_savedOrderWidth = w;
            }
            if (m_watchlistPanelWidget && m_watchlistPanelWidget->isVisible()) {
                const int w = m_watchlistPanelWidget->width();
                if (w > 0)
                    m_savedWatchlistWidth = w;
            }
        });
    }
    if (m_verticalSplit) {
        connect(m_verticalSplit, &QSplitter::splitterMoved, this, [this](int, int) {
            if (m_portfolioPanelWidget && m_portfolioPanelWidget->isVisible()) {
                const int h = m_portfolioPanelWidget->height();
                if (h > 0)
                    m_savedPortfolioHeight = h;
            }
        });
    }

    if (m_tradingController) {
        connect(m_tradingController, &TradingController::ordersChanged,
                this, &MainWindow::refreshOrders);
        connect(m_tradingController, &TradingController::orderRejected,
                this, &MainWindow::onOrderRejected);
        connect(m_tradingController, &TradingController::portfolioChanged,
                this, &MainWindow::refreshPortfolio);

        refreshOrders(m_tradingController->orders());
        refreshPortfolio(m_tradingController->snapshot(),
                         m_tradingController->positions());
    }

    if (m_backtestController) {
        connect(m_backtestController, &BacktestController::backtestFinished,
                this, &MainWindow::handleBacktestFinished);
    }
}

void MainWindow::onFeedModeChanged(int index)
{
    const auto mode = feedModeFromIndex(index);
    if (m_chartController)
        m_chartController->setFeedMode(mode);
    updateIntervalOptionsForMode(mode);
    updateSymbolPlaceholder(mode);
    persistSettings();
}

void MainWindow::onIntervalChanged(int)
{
    applySelectedInterval(m_feedRunning);
    persistSettings();
}

void MainWindow::onHistoryDepthChanged(int)
{
    applyHistoryDepth(m_feedRunning);
    persistSettings();
}

void MainWindow::onStartFeed()
{
    QString symbol = m_symbolEdit->text().trimmed();
    const auto mode = feedModeFromIndex(m_feedSelector->currentIndex());
    if (symbol.isEmpty()) {
        symbol = defaultSymbolForMode(mode);
        m_symbolEdit->setText(symbol);
    }

    if (m_chartController) {
        if (!m_chartController->startFeed(symbol)) {
            setStatus(StatusTone::Warning, tr("Enter a symbol"));
            return;
        }
        m_lastSymbol = symbol.toUpper();
    }

    persistSettings();
}

void MainWindow::onStopFeed()
{
    if (m_chartController)
        m_chartController->stopFeed();
}

void MainWindow::onWatchlistToggled(bool expanded)
{
    toggleWatchlistPanel(expanded, true);
}

void MainWindow::onOrderPanelToggled(bool expanded)
{
    toggleOrderPanel(expanded, true);
}

void MainWindow::onPortfolioToggled(bool expanded)
{
    togglePortfolioPanel(expanded, true);
}

void MainWindow::onAddWatchlistSymbol()
{
    QString symbol = m_watchlistInput->text().trimmed().toUpper();
    if (symbol.isEmpty())
        return;
    if (!m_watchlist.contains(symbol)) {
        m_watchlist.append(symbol);
        populateWatchlist(symbol);
        persistWatchlist();
    } else {
        populateWatchlist(symbol);
    }
    m_watchlistInput->clear();
}

void MainWindow::onRemoveWatchlistSymbol()
{
    auto *item = m_watchlistView->currentItem();
    if (!item)
        return;
    const QString symbol = item->text();
    m_watchlist.removeAll(symbol);
    populateWatchlist();
    persistWatchlist();
}

void MainWindow::onWatchlistSymbolActivated(QListWidgetItem *item)
{
    if (!item)
        return;
    const QString symbol = item->text();
    m_symbolEdit->setText(symbol);
    persistSettings();
}

void MainWindow::onOrderTypeChanged(int)
{
    updateOrderPriceVisibility();
}

void MainWindow::updateOrderPriceVisibility()
{
    const OrderManager::OrderType type = currentOrderType();
    const bool needsPrice = type != OrderManager::OrderType::Market;
    m_orderPriceEdit->setEnabled(needsPrice);
    if (!needsPrice) {
        m_orderPriceEdit->clear();
        m_orderPriceEdit->setPlaceholderText("Market (auto)");
    } else {
        m_orderPriceEdit->setPlaceholderText(type == OrderManager::OrderType::Stop
                                                 ? "Stop price"
                                                 : "Price");
    }
}

OrderManager::OrderType MainWindow::currentOrderType() const
{
    const QString typeText = m_orderTypeCombo->currentText().trimmed().toUpper();
    if (typeText == QLatin1String("LIMIT"))
        return OrderManager::OrderType::Limit;
    if (typeText == QLatin1String("STOP"))
        return OrderManager::OrderType::Stop;
    return OrderManager::OrderType::Market;
}

void MainWindow::onOrderSideChanged(int)
{
    updateOrderButtonAccent();
}

void MainWindow::updateOrderButtonAccent()
{
    if (!m_placeOrderButton || !m_orderSideCombo)
        return;

    const QString side = m_orderSideCombo->currentText();
    const bool isBuy = side.compare(QStringLiteral("Buy"), Qt::CaseInsensitive) == 0;
    m_placeOrderButton->setProperty("accent", isBuy ? "buy" : "sell");
    m_placeOrderButton->setText(isBuy ? tr("Buy") : tr("Sell / Short"));
    m_placeOrderButton->style()->unpolish(m_placeOrderButton);
    m_placeOrderButton->style()->polish(m_placeOrderButton);
    m_placeOrderButton->update();
}

void MainWindow::updateToggleButtonState(QToolButton *button, bool active)
{
    if (!button)
        return;
    button->setProperty("active", active);
    button->setChecked(active);
    button->style()->unpolish(button);
    button->style()->polish(button);
    button->update();
}

void MainWindow::updateSymbolPlaceholder(MarketDataProvider::FeedMode mode)
{
    if (!m_symbolEdit)
        return;

    QString placeholder;
    switch (mode) {
    case MarketDataProvider::FeedMode::Binance:
        placeholder = tr("Symbol (e.g. BTCUSDT)");
        break;
    case MarketDataProvider::FeedMode::Stocks:
        placeholder = tr("Symbol (e.g. AAPL)");
        break;
    case MarketDataProvider::FeedMode::Synthetic:
    default:
        placeholder = tr("Symbol (any text)");
        break;
    }
    m_symbolEdit->setPlaceholderText(placeholder);
}

QString MainWindow::defaultSymbolForMode(MarketDataProvider::FeedMode mode) const
{
    switch (mode) {
    case MarketDataProvider::FeedMode::Binance:
        return QStringLiteral("btcusdt");
    case MarketDataProvider::FeedMode::Stocks:
        return QStringLiteral("AAPL");
    case MarketDataProvider::FeedMode::Synthetic:
    default:
        return QStringLiteral("btcusdt");
    }
}

QString MainWindow::errorCodeToMessage(const QString &code) const
{
    const QString upper = code.toUpper();
    if (upper == QLatin1String("ERR_INVALID_QTY"))
        return tr("Quantity must be positive");
    if (upper == QLatin1String("ERR_INVALID_PRICE"))
        return tr("Enter a valid price");
    if (upper == QLatin1String("ERR_INVALID_SYMBOL"))
        return tr("Enter a symbol");
    if (upper == QLatin1String("ERR_INVALID_SIDE"))
        return tr("Unsupported order side");
    if (upper == QLatin1String("ERR_INSUFFICIENT_FUNDS"))
        return tr("Insufficient available funds");
    if (upper == QLatin1String("ERR_INSUFFICIENT_MARGIN"))
        return tr("Insufficient margin");
    if (upper == QLatin1String("ERR_PARTIAL_FILL"))
        return tr("Partial fill");
    return code;
}

void MainWindow::applyTheme(Theme theme)
{
    m_theme = theme;
    if (m_chart) {
        m_chart->setTheme(theme == Theme::Light ? ChartWidget::Theme::Light
                                                : ChartWidget::Theme::Dark);
    }
    if (m_themeToggle) {
        const QSignalBlocker blocker(m_themeToggle);
        const bool light = theme == Theme::Light;
        m_themeToggle->setChecked(light);
        m_themeToggle->setText(light ? QStringLiteral("☀️") : QStringLiteral("🌙"));
        m_themeToggle->setToolTip(light ? tr("Switch to Dark Mode")
                                        : tr("Switch to Light Mode"));
        m_themeToggle->style()->unpolish(m_themeToggle);
        m_themeToggle->style()->polish(m_themeToggle);
        m_themeToggle->update();
    }

    const auto style = ui::themeStyle(theme == Theme::Light ? ui::ThemeVariant::Light
                                                            : ui::ThemeVariant::Dark);
    qApp->setPalette(style.palette);
    qApp->setStyleSheet(style.styleSheet);
    updateOrderButtonAccent();
    updateToggleButtonState(m_watchlistToggle, m_watchlistToggle && m_watchlistToggle->isChecked());
    updateToggleButtonState(m_orderToggleButton, m_orderToggleButton && m_orderToggleButton->isChecked());
    updateToggleButtonState(m_portfolioToggleButton, m_portfolioToggleButton && m_portfolioToggleButton->isChecked());
}

void MainWindow::setStatus(StatusTone tone, const QString &text)
{
    if (!m_statusLabel)
        return;

    const char *toneName = "neutral";
    switch (tone) {
    case StatusTone::Success:
        toneName = "success";
        break;
    case StatusTone::Info:
        toneName = "info";
        break;
    case StatusTone::Warning:
        toneName = "warning";
        break;
    case StatusTone::Error:
        toneName = "error";
        break;
    case StatusTone::Neutral:
    default:
        toneName = "neutral";
        break;
    }

    m_statusLabel->setText(text);
    m_statusLabel->setProperty("tone", toneName);
    m_statusLabel->style()->unpolish(m_statusLabel);
    m_statusLabel->style()->polish(m_statusLabel);
    m_statusLabel->update();
}

void MainWindow::onOrderRejected(const QString &symbol, const QString &errorCode, double rejectedQuantity)
{
    QString message = errorCodeToMessage(errorCode);
    if (rejectedQuantity > 0.0) {
        QLocale locale;
        message = tr("%1 (rejected %2)")
                      .arg(message,
                           locale.toString(rejectedQuantity, 'f', m_quantityPrecision));
    }
    setStatus(StatusTone::Error, tr("%1 [%2]").arg(message, symbol));
}

void MainWindow::onThemeToggled(bool checked)
{
    applyTheme(checked ? Theme::Light : Theme::Dark);
    persistSettings();
}

void MainWindow::onModeChanged(bool backtestMode)
{
    if (m_tradeModeButton) {
        const QSignalBlocker blocker(m_tradeModeButton);
        m_tradeModeButton->setChecked(!backtestMode);
    }
    if (m_backtestModeButton) {
        const QSignalBlocker blocker(m_backtestModeButton);
        m_backtestModeButton->setChecked(backtestMode);
    }
    applyMode(backtestMode ? UIMode::Backtest : UIMode::Trade);
}

void MainWindow::onRunBacktest()
{
    if (!m_backtestController)
        return;
    if (m_mode != UIMode::Backtest)
        applyMode(UIMode::Backtest);

    const BacktestConfig config = collectBacktestConfig();
    const bool csvSelected = m_btDataSourceCombo && (m_btDataSourceCombo->currentIndex() == 3);
    if (csvSelected) {
        if (config.ohlcCsvPath.trimmed().isEmpty()) {
            setStatus(StatusTone::Error, tr("Select a CSV file"));
            return;
        }
        const QFileInfo info(config.ohlcCsvPath);
        if (!info.exists() || !info.isFile()) {
            setStatus(StatusTone::Error, tr("CSV file not found"));
            return;
        }
    }
    if (m_btRunButton)
        m_btRunButton->setEnabled(false);
    const BacktestResult result = m_backtestController->runBacktest(config);
    Q_UNUSED(result);
    if (m_btRunButton)
        m_btRunButton->setEnabled(true);
}

void MainWindow::onResetBacktest()
{
    if (m_backtestController)
        m_backtestController->reset();
    clearBacktestUi();
    if (m_chart)
        m_chart->clearCandles();
}

void MainWindow::onExportBacktestReport()
{
    if (!m_backtestController)
        return;

    const BacktestResult result = m_backtestController->lastResult();
    if (result.candles.isEmpty()) {
        setStatus(StatusTone::Warning, tr("Run a backtest first"));
        return;
    }

    const QString symbol = result.config.symbol.trimmed().isEmpty()
                               ? QStringLiteral("backtest")
                               : result.config.symbol.trimmed().toUpper();
    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    const QString defaultName = symbol + QStringLiteral("_backtest_") + stamp;
    const QString defaultPath = QDir::home().absoluteFilePath(defaultName + QStringLiteral(".json"));

    QString selectedFilter;
    QString path = QFileDialog::getSaveFileName(
        this,
        tr("Export Backtest Results"),
        defaultPath,
        tr("JSON (*.json);;CSV (*.csv)"),
        &selectedFilter);
    if (path.isEmpty())
        return;

    const bool wantsJson = path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)
                           || selectedFilter.contains(QStringLiteral("JSON"), Qt::CaseInsensitive);
    const bool wantsCsv = path.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive)
                          || selectedFilter.contains(QStringLiteral("CSV"), Qt::CaseInsensitive);

    if (wantsJson && !path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
        path += QStringLiteral(".json");
    if (wantsCsv && !path.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive))
        path += QStringLiteral(".csv");

    BacktestReportExporter exporter;
    const auto exportResult = wantsJson ? exporter.exportJson(result, path)
                                        : exporter.exportCsv(result, path);
    if (!exportResult.ok) {
        setStatus(StatusTone::Error, tr("Export failed: %1").arg(exportResult.error));
        return;
    }

    setStatus(StatusTone::Success, tr("Exported: %1").arg(QFileInfo(exportResult.writtenPath).fileName()));
}

void MainWindow::handleBacktestFinished(const BacktestResult &result)
{
    showBacktestResult(result);
}

MarketDataProvider::FeedMode MainWindow::dataSourceFromIndex(int index) const
{
    return feedModeFromIndex(index);
}

void MainWindow::applyMode(UIMode mode)
{
    if (m_mode == mode)
        return;

    m_mode = mode;
    if (m_backtestController)
        m_backtestController->setTradingMode(mode == UIMode::Trade ? TradingMode::Live
                                                                   : TradingMode::Backtest);
    if (m_mode == UIMode::Backtest)
        onStopFeed();

    if (m_orderModeStack) {
        QWidget *target = (m_mode == UIMode::Trade) ? m_tradeTicketPage : m_backtestPage;
        if (target) {
            m_orderModeStack->setCurrentWidget(target);
            target->setVisible(true);
            target->updateGeometry();
            target->update();
        }
    }

    if (m_portfolioStack) {
        QWidget *target = (m_mode == UIMode::Trade) ? m_portfolioContent : m_backtestSummaryWidget;
        if (target) {
            m_portfolioStack->setCurrentWidget(target);
            target->setVisible(true);
            target->updateGeometry();
            target->update();
        }
    }

    QTimer::singleShot(0, this, [this]() {
        if (m_orderModeStack) {
            m_orderModeStack->updateGeometry();
            m_orderModeStack->update();
        }
        if (m_portfolioStack) {
            m_portfolioStack->updateGeometry();
            m_portfolioStack->update();
        }
    });

    if (m_orderToggleButton)
        m_orderToggleButton->setText(m_mode == UIMode::Trade ? tr("Trade") : tr("Backtest"));

    if (m_mode == UIMode::Trade) {
        clearBacktestUi();
    } else if (m_chart) {
        m_chart->clearCandles();
    }

    updateToolbarState();
}

void MainWindow::onResetAccount()
{
    if (m_mode != UIMode::Trade || !m_tradingController)
        return;

    const auto response = QMessageBox::question(
        this,
        tr("Reset account"),
        tr("This will clear all orders and reset the portfolio to $100,000.\n\nContinue?"),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (response != QMessageBox::Yes)
        return;

    m_tradingController->resetAccount(100000.0);
    setStatus(StatusTone::Success, tr("Account reset"));
}

void MainWindow::updateToolbarState()
{
    const bool live = (m_mode == UIMode::Trade);
    auto setEnabledSafe = [live](QWidget *widget, bool alwaysEnabled = false) {
        if (widget)
            widget->setEnabled(alwaysEnabled ? true : live);
    };
    setEnabledSafe(m_feedSelector);
    setEnabledSafe(m_intervalSelector);
    setEnabledSafe(m_historySelector);
    setEnabledSafe(m_startButton);
    setEnabledSafe(m_stopButton);
    setEnabledSafe(m_resetAccountButton);
    if (m_symbolEdit)
        m_symbolEdit->setEnabled(true);
}

BacktestConfig MainWindow::collectBacktestConfig() const
{
    BacktestConfig config;
    const int dataSourceIndex = m_btDataSourceCombo ? m_btDataSourceCombo->currentIndex() : 0;
    config.feedMode = dataSourceFromIndex(dataSourceIndex);
    config.interval = selectedIntervalCode();
    config.startDate = m_btStartDateEdit ? m_btStartDateEdit->date() : QDate::currentDate().addDays(-30);
    config.endDate = m_btEndDateEdit ? m_btEndDateEdit->date() : QDate::currentDate();
    config.initialCapital = m_btInitialCapitalEdit ? m_btInitialCapitalEdit->text().toDouble() : 100000.0;
    config.riskPerTradePct = m_btRiskEdit ? m_btRiskEdit->text().toDouble() : 2.0;
    if (dataSourceIndex == 3 && m_btCsvPathEdit)
        config.ohlcCsvPath = sanitizeUserFilePath(m_btCsvPathEdit->text());
    const QString symbol = m_symbolEdit ? m_symbolEdit->text().trimmed().toUpper() : QString();
    config.symbol = symbol.isEmpty() ? defaultSymbolForMode(config.feedMode) : symbol;
    if (config.interval.isEmpty())
        config.interval = QStringLiteral("1m");

    if (config.initialCapital <= 0.0)
        config.initialCapital = 100000.0;
    if (config.riskPerTradePct <= 0.0)
        config.riskPerTradePct = 1.0;
    config.strategy = (m_btStrategyCombo && m_btStrategyCombo->currentIndex() == 1)
                          ? BacktestStrategy::MovingAverage
                          : BacktestStrategy::PassiveHold;
    config.fastPeriod = m_btFastSpin ? m_btFastSpin->value() : 5;
    config.slowPeriod = m_btSlowSpin ? m_btSlowSpin->value() : 20;
    return config;
}

void MainWindow::showBacktestResult(const BacktestResult &result)
{
    if (m_portfolioStack && m_backtestSummaryWidget)
        m_portfolioStack->setCurrentWidget(m_backtestSummaryWidget);

    if (result.candles.isEmpty()) {
        if (m_btExportButton)
            m_btExportButton->setEnabled(false);
        if (m_chart) {
            m_chart->setSymbol(result.config.symbol.toUpper());
            m_chart->clearCandles();
            m_chart->setTradeMarkers({});
        }
        setStatus(StatusTone::Error, tr("Backtest failed (no data)"));
        return;
    }

    if (m_btExportButton)
        m_btExportButton->setEnabled(true);

    QLocale locale;
    if (m_btInitialValueLabel)
        m_btInitialValueLabel->setText(locale.toCurrencyString(result.initialCapital, "$"));
    if (m_btFinalEquityLabel)
        m_btFinalEquityLabel->setText(locale.toCurrencyString(result.finalEquity, "$"));
    if (m_btNetPnlLabel)
        m_btNetPnlLabel->setText(locale.toCurrencyString(result.netPnl, "$"));
    if (m_btDrawdownLabel)
        m_btDrawdownLabel->setText(locale.toCurrencyString(result.maxDrawdown, "$"));
    if (m_btWinRateLabel) {
        if (result.tradeCount > 0) {
            m_btWinRateLabel->setText(locale.toString(result.winRate * 100.0, 'f', 1) + QLatin1Char('%'));
        } else {
            m_btWinRateLabel->setText(QStringLiteral("-"));
        }
    }
    if (m_btTradeCountLabel)
        m_btTradeCountLabel->setText(QString::number(result.tradeCount));

    refreshTradesTable(result.trades);

    if (m_chart) {
        m_chart->setSymbol(result.config.symbol.toUpper());
        m_chart->setCandles(result.candles);
        m_chart->setTradeMarkers(markersForTrades(result.candles, result.trades));
    }

    if (m_statusLabel)
        setStatus(StatusTone::Success, tr("Backtest complete"));
}

void MainWindow::refreshTradesTable(const QList<CompletedTrade> &trades)
{
    if (!m_tradesTable)
        return;
    QLocale locale;
    m_tradesTable->setRowCount(trades.size());
    for (int row = 0; row < trades.size(); ++row) {
        const CompletedTrade &trade = trades.at(row);
        auto setItem = [&](int column, const QString &text) {
            auto *item = new QTableWidgetItem(text);
            item->setFlags(Qt::ItemIsEnabled);
            item->setTextAlignment((column >= 3) ? (Qt::AlignRight | Qt::AlignVCenter)
                                                 : (Qt::AlignLeft | Qt::AlignVCenter));
            m_tradesTable->setItem(row, column, item);
        };
        setItem(0, trade.symbol);
        setItem(1, trade.entryTime.toLocalTime().toString("yyyy-MM-dd hh:mm"));
        setItem(2, trade.exitTime.toLocalTime().toString("yyyy-MM-dd hh:mm"));
        setItem(3, locale.toString(trade.quantity, 'f', 4));
        setItem(4, locale.toString(trade.entryPrice, 'f', 2));
        setItem(5, locale.toString(trade.exitPrice, 'f', 2));
        setItem(6, locale.toCurrencyString(trade.pnl, "$"));
    }
}

void MainWindow::clearBacktestUi()
{
    auto resetLabel = [](QLabel *label) {
        if (label)
            label->setText(QStringLiteral("-"));
    };
    resetLabel(m_btInitialValueLabel);
    resetLabel(m_btFinalEquityLabel);
    resetLabel(m_btNetPnlLabel);
    resetLabel(m_btDrawdownLabel);
    resetLabel(m_btWinRateLabel);
    if (m_btTradeCountLabel)
        m_btTradeCountLabel->setText(QStringLiteral("-"));
    if (m_tradesTable)
        m_tradesTable->setRowCount(0);
    if (m_chart)
        m_chart->setTradeMarkers({});
    if (m_btExportButton)
        m_btExportButton->setEnabled(false);
}

QVector<ChartWidget::TradeMarker> MainWindow::markersForTrades(const QVector<Candle> &candles,
                                                               const QList<CompletedTrade> &trades) const
{
    QVector<ChartWidget::TradeMarker> markers;
    if (candles.isEmpty() || trades.isEmpty())
        return markers;

    auto findIndexForTime = [&](const QDateTime &timestamp) -> int {
        if (!timestamp.isValid())
            return 0;
        int bestIndex = 0;
        qint64 bestDiff = std::numeric_limits<qint64>::max();
        for (int i = 0; i < candles.size(); ++i) {
            const qint64 diff = qAbs(candles[i].timestamp.msecsTo(timestamp));
            if (diff < bestDiff) {
                bestDiff = diff;
                bestIndex = i;
                if (diff == 0)
                    break;
            }
        }
        return bestIndex;
    };

    for (const CompletedTrade &trade : trades) {
        ChartWidget::TradeMarker entryMarker;
        entryMarker.index = findIndexForTime(trade.entryTime);
        entryMarker.price = trade.entryPrice;
        entryMarker.isBuy = true;
        entryMarker.quantity = trade.quantity;
        entryMarker.pnl = 0.0;
        markers.append(entryMarker);

        ChartWidget::TradeMarker exitMarker;
        exitMarker.index = findIndexForTime(trade.exitTime);
        exitMarker.price = trade.exitPrice;
        exitMarker.isBuy = false;
        exitMarker.quantity = trade.quantity;
        exitMarker.pnl = trade.pnl;
        markers.append(exitMarker);
    }

    return markers;
}

void MainWindow::toggleWatchlistPanel(bool expanded, bool animate)
{
    if (m_watchlistToggle) {
        if (m_watchlistToggle->isChecked() != expanded) {
            const QSignalBlocker blocker(m_watchlistToggle);
            m_watchlistToggle->setChecked(expanded);
        }
        m_watchlistToggle->setToolTip(expanded ? tr("Hide watchlist")
                                               : tr("Show watchlist"));
        updateToggleButtonState(m_watchlistToggle, expanded);
    }

    if (!m_horizontalSplit || !m_watchlistPanelWidget || !m_chartPanelWidget)
        return;

    QList<int> currentSizes = m_horizontalSplit->sizes();
    const int watchIndex = m_horizontalSplit->indexOf(m_watchlistPanelWidget);
    const int chartIndex = m_horizontalSplit->indexOf(m_chartPanelWidget);

    if (watchIndex < 0 || chartIndex < 0)
        return;

    if (!expanded) {
        const int currentWidth = currentSizes.value(watchIndex);
        if (currentWidth > 0)
            m_savedWatchlistWidth = currentWidth;
    } else if (m_savedWatchlistWidth <= 0) {
        m_savedWatchlistWidth = std::max(m_watchlistPanelWidget->sizeHint().width(), 220);
    }

    const int desiredWidth = expanded ? m_savedWatchlistWidth : 0;
    QList<int> targetSizes = currentSizes;
    const int delta = currentSizes.value(watchIndex) - desiredWidth;
    targetSizes[watchIndex] = desiredWidth;
    targetSizes[chartIndex] = std::max(1, currentSizes.value(chartIndex) + delta);

    auto finish = [this, expanded]() {
        if (m_watchlistPanelWidget)
            m_watchlistPanelWidget->setVisible(expanded);
        if (m_watchlistContainer)
            m_watchlistContainer->setVisible(expanded);
    };

    if (expanded) {
        if (m_watchlistPanelWidget)
            m_watchlistPanelWidget->setVisible(true);
        if (m_watchlistContainer)
            m_watchlistContainer->setVisible(true);
    }

    if (!animate) {
        m_horizontalSplit->setSizes(targetSizes);
        if (expanded) {
            if (auto *effect = qobject_cast<QGraphicsOpacityEffect *>(m_watchlistPanelWidget->graphicsEffect())) {
                effect->setOpacity(1.0);
            }
        }
        finish();
    } else {
        if (m_watchlistPanelWidget) {
            auto *effect = qobject_cast<QGraphicsOpacityEffect *>(m_watchlistPanelWidget->graphicsEffect());
            if (!effect) {
                effect = new QGraphicsOpacityEffect(m_watchlistPanelWidget);
                m_watchlistPanelWidget->setGraphicsEffect(effect);
            }
            if (expanded)
                effect->setOpacity(0.0);
        }
        animateOpacity(m_watchlistPanelWidget, expanded ? 1.0 : 0.0, 200);
        animateSplitterSizes(m_horizontalSplit, currentSizes, targetSizes, finish);
    }
}

void MainWindow::toggleOrderPanel(bool expanded, bool animate)
{
    if (m_orderToggleButton) {
        if (m_orderToggleButton->isChecked() != expanded) {
            const QSignalBlocker blocker(m_orderToggleButton);
            m_orderToggleButton->setChecked(expanded);
        }
        m_orderToggleButton->setToolTip(expanded ? tr("Hide trade ticket")
                                                 : tr("Show trade ticket"));
        updateToggleButtonState(m_orderToggleButton, expanded);
    }

    if (!m_horizontalSplit || !m_orderPanelWidget || !m_chartPanelWidget)
        return;

    QList<int> currentSizes = m_horizontalSplit->sizes();
    const int orderIndex = m_horizontalSplit->indexOf(m_orderPanelWidget);
    const int chartIndex = m_horizontalSplit->indexOf(m_chartPanelWidget);

    if (orderIndex < 0 || chartIndex < 0)
        return;

    if (!expanded) {
        const int currentWidth = currentSizes.value(orderIndex);
        if (currentWidth > 0)
            m_savedOrderWidth = currentWidth;
    } else if (m_savedOrderWidth <= 0) {
        m_savedOrderWidth = std::max(m_orderPanelWidget->sizeHint().width(), 220);
    }

    const int desiredWidth = expanded ? m_savedOrderWidth : 0;
    QList<int> targetSizes = currentSizes;
    const int delta = currentSizes.value(orderIndex) - desiredWidth;
    targetSizes[orderIndex] = desiredWidth;
    targetSizes[chartIndex] = std::max(1, currentSizes.value(chartIndex) + delta);

    auto finish = [this, expanded]() {
        if (m_orderPanelWidget)
            m_orderPanelWidget->setVisible(expanded);
        if (m_orderContainer)
            m_orderContainer->setVisible(expanded);
    };

    if (expanded) {
        if (m_orderPanelWidget)
            m_orderPanelWidget->setVisible(true);
        if (m_orderContainer)
            m_orderContainer->setVisible(true);
    }

    if (!animate) {
        m_horizontalSplit->setSizes(targetSizes);
        if (expanded) {
            if (auto *effect = qobject_cast<QGraphicsOpacityEffect *>(m_orderPanelWidget->graphicsEffect())) {
                effect->setOpacity(1.0);
            }
        }
        finish();
    } else {
        if (m_orderPanelWidget) {
            auto *effect = qobject_cast<QGraphicsOpacityEffect *>(m_orderPanelWidget->graphicsEffect());
            if (!effect) {
                effect = new QGraphicsOpacityEffect(m_orderPanelWidget);
                m_orderPanelWidget->setGraphicsEffect(effect);
            }
            if (expanded)
                effect->setOpacity(0.0);
        }
        animateOpacity(m_orderPanelWidget, expanded ? 1.0 : 0.0, 200);
        animateSplitterSizes(m_horizontalSplit, currentSizes, targetSizes, finish);
    }
}

void MainWindow::togglePortfolioPanel(bool expanded, bool animate)
{
    if (m_portfolioToggleButton) {
        if (m_portfolioToggleButton->isChecked() != expanded) {
            const QSignalBlocker blocker(m_portfolioToggleButton);
            m_portfolioToggleButton->setChecked(expanded);
        }
        m_portfolioToggleButton->setToolTip(expanded ? tr("Hide portfolio")
                                                     : tr("Show portfolio"));
        updateToggleButtonState(m_portfolioToggleButton, expanded);
    }

    if (expanded && m_portfolioStack)
        m_portfolioStack->setVisible(true);

    if (!m_verticalSplit || !m_portfolioPanelWidget || !m_topAreaWidget)
        return;

    QList<int> currentSizes = m_verticalSplit->sizes();
    const int portfolioIndex = m_verticalSplit->indexOf(m_portfolioPanelWidget);
    const int topIndex = m_verticalSplit->indexOf(m_topAreaWidget);

    if (portfolioIndex < 0 || topIndex < 0)
        return;

    if (!expanded) {
        const int currentHeight = currentSizes.value(portfolioIndex);
        if (currentHeight > 0)
            m_savedPortfolioHeight = currentHeight;
    } else if (m_savedPortfolioHeight <= 0) {
        m_savedPortfolioHeight = std::max(m_portfolioPanelWidget->sizeHint().height(), 200);
    }

    const int desiredHeight = expanded ? m_savedPortfolioHeight : 0;
    QList<int> targetSizes = currentSizes;
    const int delta = currentSizes.value(portfolioIndex) - desiredHeight;
    targetSizes[portfolioIndex] = desiredHeight;
    targetSizes[topIndex] = std::max(1, currentSizes.value(topIndex) + delta);

    auto finish = [this, expanded]() {
        if (m_portfolioPanelWidget)
            m_portfolioPanelWidget->setVisible(expanded);
        if (m_portfolioStack)
            m_portfolioStack->setVisible(expanded);
    };

    if (expanded && m_portfolioPanelWidget)
        m_portfolioPanelWidget->setVisible(true);

    if (!animate) {
        m_verticalSplit->setSizes(targetSizes);
        if (expanded) {
            if (auto *effect = qobject_cast<QGraphicsOpacityEffect *>(m_portfolioPanelWidget->graphicsEffect())) {
                effect->setOpacity(1.0);
            }
        }
        finish();
    } else {
        if (m_portfolioPanelWidget) {
            auto *effect = qobject_cast<QGraphicsOpacityEffect *>(m_portfolioPanelWidget->graphicsEffect());
            if (!effect) {
                effect = new QGraphicsOpacityEffect(m_portfolioPanelWidget);
                m_portfolioPanelWidget->setGraphicsEffect(effect);
            }
            if (expanded)
                effect->setOpacity(0.0);
        }
        animateOpacity(m_portfolioPanelWidget, expanded ? 1.0 : 0.0, 200);
        animateSplitterSizes(m_verticalSplit, currentSizes, targetSizes, finish);
    }
}

void MainWindow::onPlaceOrder()
{
    if (!m_tradingController)
        return;

    const QString symbol = m_symbolEdit->text().trimmed().toUpper();
    const QString side = m_orderSideCombo->currentText().toUpper();
    const double quantity = m_orderQtyEdit->text().toDouble();
    double price = m_orderPriceEdit->text().toDouble();

    if (symbol.isEmpty() || quantity <= 0.0) {
        setStatus(StatusTone::Warning, tr("Invalid order"));
        return;
    }

    const OrderManager::OrderType type = currentOrderType();
    if (type == OrderManager::OrderType::Limit && price <= 0.0) {
        setStatus(StatusTone::Warning, tr("Enter limit price"));
        return;
    }

    if (type == OrderManager::OrderType::Stop && price <= 0.0) {
        setStatus(StatusTone::Warning, tr("Enter stop price"));
        return;
    }

    if (type == OrderManager::OrderType::Market && price <= 0.0) {
        const Quote referenceQuote = m_chartController ? m_chartController->lastQuote() : m_lastQuote;
        const double referencePrice = referenceQuote.last > 0.0
                                          ? referenceQuote.last
                                          : referenceQuote.mid();
        if (referencePrice <= 0.0) {
            setStatus(StatusTone::Warning, tr("Awaiting price data"));
            return;
        }
        price = referencePrice;
    }

    const OrderManager::OrderPlacementResult result = m_tradingController->placeOrder(type, symbol, side, quantity, price);

    if (!result.accepted) {
        setStatus(StatusTone::Error, errorCodeToMessage(result.errorCode));
        return;
    }

    QString statusText;
    if (result.partial) {
        const QString reason = result.errorCode.isEmpty()
        ? tr("Partial fill")
        : errorCodeToMessage(result.errorCode);
        const double rejectedQty = result.rejectedQuantity;
        if (rejectedQty > 0.0) {
            auto formatQty = [this](double value) {
                QString text = QString::number(value, 'f', m_quantityPrecision);
                if (text.contains('.')) {
                    while (text.endsWith('0'))
                        text.chop(1);
                    if (text.endsWith('.'))
                        text.chop(1);
                }
                return text;
            };
            statusText = tr("%1 (rejected %2)")
                             .arg(reason, formatQty(rejectedQty));
        } else {
            statusText = reason;
        }
    } else {
        statusText = tr("Order sent");
    }
    setStatus(result.partial ? StatusTone::Warning : StatusTone::Success, statusText);

    if (!m_watchlist.contains(symbol)) {
        m_watchlist.append(symbol);
        populateWatchlist(symbol);
        persistWatchlist();
    } else {
        populateWatchlist(symbol);
    }
}

void MainWindow::onCancelSelectedOrder()
{
    if (!m_tradingController)
        return;
    auto *selection = m_ordersTable->selectionModel();
    if (!selection)
        return;
    const QModelIndexList selected = selection->selectedRows();
    if (selected.isEmpty())
        return;
    const int row = selected.first().row();
    bool ok = false;
    QTableWidgetItem *idItem = m_ordersTable->item(row, 0);
    if (!idItem)
        return;
    int id = idItem->data(Qt::UserRole).toInt(&ok);
    if (!ok)
        id = idItem->text().toInt(&ok);
    if (ok && m_tradingController->cancelOrder(id)) {
        setStatus(StatusTone::Success, tr("Order cancelled"));
    }
}

void MainWindow::onOrderSelectionChanged()
{
    const bool hasSelection = !m_ordersTable->selectedItems().isEmpty();
    if (m_cancelOrderButton)
        m_cancelOrderButton->setEnabled(hasSelection);
}

void MainWindow::refreshOrders(const QList<Order> &orders)
{
    if (m_mode != UIMode::Trade || !m_ordersTable)
        return;

    m_ordersTable->setRowCount(orders.size());
    int row = 0;
    auto formatQuantity = [this](double value) {
        QString text = QString::number(value, 'f', m_quantityPrecision);
        if (text.contains('.')) {
            while (text.endsWith('0'))
                text.chop(1);
            if (text.endsWith('.'))
                text.chop(1);
        }
        return text;
    };
    QLocale locale;
    for (const Order &order : orders) {
        auto makeItem = [&](int column, const QString &text) {
            auto *item = new QTableWidgetItem(text);
            item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            item->setTextAlignment((column == 0 || (column >= 4 && column <= 8))
                                       ? (Qt::AlignRight | Qt::AlignVCenter)
                                       : (Qt::AlignLeft | Qt::AlignVCenter));
            if (column == 9 && !order.errorCode.isEmpty())
                item->setToolTip(errorCodeToMessage(order.errorCode));
            m_ordersTable->setItem(row, column, item);
        };

        auto *idItem = new QTableWidgetItem(QString::number(order.id));
        idItem->setData(Qt::UserRole, order.id);
        idItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        idItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_ordersTable->setItem(row, 0, idItem);

        makeItem(1, order.symbol);
        makeItem(2, order.side);
        makeItem(3, order.type);
        const double requested = order.requestedQuantity > 0.0
                                     ? order.requestedQuantity
                                     : order.quantity;
        makeItem(4, formatQuantity(requested));
        makeItem(5, formatQuantity(order.quantity));
        makeItem(6, formatQuantity(order.filledQuantity));
        const double displayPrice = order.filledPrice > 0.0 ? order.filledPrice : order.price;
        makeItem(7, locale.toString(displayPrice, 'f', 2));
        makeItem(8, locale.toString(order.fee, 'f', 2));
        QString status = order.status;
        if (!order.errorCode.isEmpty())
            status.append(QStringLiteral(" (%1)").arg(order.errorCode));
        makeItem(9, status);
        ++row;
    }
    onOrderSelectionChanged();
}

void MainWindow::refreshPortfolio(const PortfolioSnapshot &snapshot, const QList<Position> &positions)
{
    if (m_mode != UIMode::Trade)
        return;

    QLocale locale;
    auto setCurrency = [&](QLabel *label, double value) {
        label->setText(locale.toCurrencyString(value));
    };
    auto applyPnLTone = [](QLabel *label, double value) {
        if (!label)
            return;

        if (value > 0.0) {
            label->setProperty("pnl", "pos");
        } else if (value < 0.0) {
            label->setProperty("pnl", "neg");
        } else {
            label->setProperty("pnl", QVariant());
        }

        label->style()->unpolish(label);
        label->style()->polish(label);
        label->update();
    };

    setCurrency(m_balanceLabel, snapshot.accountBalance);
    setCurrency(m_equityLabel, snapshot.equity);
    setCurrency(m_realizedLabel, snapshot.realizedPnL);
    setCurrency(m_unrealizedLabel, snapshot.unrealizedPnL);
    setCurrency(m_accountMarginLabel, snapshot.accountMargin);
    setCurrency(m_orderMarginLabel, snapshot.orderMargin);
    setCurrency(m_availableFundsLabel, snapshot.availableFunds);

    applyPnLTone(m_realizedLabel, snapshot.realizedPnL);
    applyPnLTone(m_unrealizedLabel, snapshot.unrealizedPnL);
    applyPnLTone(m_availableFundsLabel, snapshot.availableFunds < 0.0 ? -1.0 : 0.0);

    m_positionsTable->setRowCount(positions.size());
    int row = 0;
    auto formatQuantity = [this](double value) {
        QString text = QString::number(value, 'f', m_quantityPrecision);
        if (text.contains('.')) {
            while (text.endsWith('0'))
                text.chop(1);
            if (text.endsWith('.'))
                text.chop(1);
        }
        return text;
    };
    for (const Position &pos : positions) {
        auto setItem = [&](int column, const QString &text) {
            auto *item = new QTableWidgetItem(text);
            item->setFlags(Qt::ItemIsEnabled);
            item->setTextAlignment((column >= 1) ? (Qt::AlignRight | Qt::AlignVCenter)
                                                 : (Qt::AlignLeft | Qt::AlignVCenter));
            m_positionsTable->setItem(row, column, item);
        };
        setItem(0, pos.symbol);
        setItem(1, formatQuantity(pos.qty));
        setItem(2, locale.toString(pos.avgPx, 'f', 2));
        setItem(3, locale.toString(pos.lastPrice, 'f', 2));
        setItem(4, locale.toString(pos.unrealizedPnL, 'f', 2));
        ++row;
    }
}

void MainWindow::loadStateFromStorage()
{
    QString symbolPreference;
    int feedIndex = m_feedSelector->currentIndex();
    QString intervalPreference = selectedIntervalCode();
    int historyPreference = selectedHistoryDepth();

    if (m_chartController) {
        m_watchlist = m_chartController->loadWatchlist();
        if (m_watchlist.isEmpty()) {
            m_watchlist = {"BTCUSDT", "ETHUSDT", "AAPL", "MSFT", "TSLA", "EURUSD"};
        }

        const QJsonObject settings = m_chartController->loadSettings();
        symbolPreference = settings.value("lastSymbol").toString();
        feedIndex = settings.value("feedMode").toInt(feedIndex);
        intervalPreference = settings.value("interval").toString(intervalPreference);
        historyPreference = settings.value("historyDepth").toInt(historyPreference);
        const QString themePref = settings.value("theme").toString();
        if (themePref.compare(QStringLiteral("light"), Qt::CaseInsensitive) == 0) {
            m_theme = Theme::Light;
        } else if (themePref.compare(QStringLiteral("dark"), Qt::CaseInsensitive) == 0) {
            m_theme = Theme::Dark;
        }
    } else {
        m_watchlist = {"BTCUSDT", "ETHUSDT", "AAPL", "MSFT", "TSLA", "EURUSD"};
    }

    const int maxFeedIndex = m_feedSelector ? std::max(0, m_feedSelector->count() - 1) : 0;
    feedIndex = std::clamp(feedIndex, 0, maxFeedIndex);

    if (symbolPreference.isEmpty()) {
        symbolPreference = defaultSymbolForMode(feedModeFromIndex(feedIndex));
    }

    m_symbolEdit->setText(symbolPreference);

    if (!intervalPreference.isEmpty() && m_intervalSelector) {
        const QSignalBlocker blocker(m_intervalSelector);
        setIntervalSelection(intervalPreference);
    } else if (!intervalPreference.isEmpty()) {
        setIntervalSelection(intervalPreference);
    }
    applySelectedInterval(false);

    if (m_historySelector) {
        const QSignalBlocker blocker(m_historySelector);
        setHistorySelection(historyPreference);
    } else {
        setHistorySelection(historyPreference);
    }
    applyHistoryDepth(false);

    {
        const QSignalBlocker blocker(m_feedSelector);
        m_feedSelector->setCurrentIndex(feedIndex);
    }
    onFeedModeChanged(feedIndex);

    populateWatchlist(symbolPreference.toUpper());
    applyTheme(m_theme);
}

void MainWindow::populateWatchlist(const QString &selectSymbol)
{
    const QString desired = selectSymbol.isEmpty()
    ? (m_watchlistView->currentItem() ? m_watchlistView->currentItem()->text() : QString())
    : selectSymbol;

    m_watchlistView->clear();
    int indexToSelect = -1;
    for (int i = 0; i < m_watchlist.size(); ++i) {
        const QString &sym = m_watchlist.at(i);
        m_watchlistView->addItem(sym);
        if (!desired.isEmpty() && sym.compare(desired, Qt::CaseInsensitive) == 0) {
            indexToSelect = i;
        }
    }

    if (indexToSelect >= 0) {
        m_watchlistView->setCurrentRow(indexToSelect);
    } else if (!m_watchlist.isEmpty()) {
        m_watchlistView->setCurrentRow(0);
    }
    m_watchlistRemoveButton->setEnabled(!m_watchlist.isEmpty());
}

void MainWindow::persistWatchlist()
{
    if (m_chartController)
        m_chartController->saveWatchlist(m_watchlist);
}

void MainWindow::persistSettings()
{
    if (!m_chartController)
        return;
    QJsonObject settings;
    settings.insert("lastSymbol", m_symbolEdit->text().trimmed());
    settings.insert("feedMode", m_feedSelector->currentIndex());
    settings.insert("interval", selectedIntervalCode());
    settings.insert("historyDepth", selectedHistoryDepth());
    settings.insert("theme", m_theme == Theme::Light ? QStringLiteral("light") : QStringLiteral("dark"));
    m_chartController->saveSettings(settings);
}

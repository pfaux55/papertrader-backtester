#pragma once
#include <QMainWindow>
#include <QComboBox>
#include <QPushButton>
#include <QLineEdit>
#include <QLabel>
#include "chartwidget.h"
#include "core/marketdataprovider.h"
#include "core/ordermanager.h"
#include "core/models/order.h"
#include "core/models/position.h"
#include "core/models/portfoliosnapshot.h"
#include "core/models/quote.h"
#include "controllers/chartcontroller.h"
#include "controllers/tradingcontroller.h"
#include "controllers/backtestcontroller.h"
#include "core/backtestmanager.h"

class QListWidget;
class QListWidgetItem;
class QTableWidget;
class QToolButton;
class QFrame;
class QIntValidator;
class QDoubleValidator;
class QSplitter;
class QStackedWidget;
class QDateEdit;
class QSpinBox;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(ChartController *chartController,
                        TradingController *tradingController,
                        BacktestController *backtestController,
                        QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void onStartFeed();
    void onStopFeed();
    void onFeedModeChanged(int index);
    void onIntervalChanged(int index);
    void onHistoryDepthChanged(int index);
    void onWatchlistToggled(bool expanded);
    void onAddWatchlistSymbol();
    void onWatchlistSymbolActivated(QListWidgetItem *item);
    void onRemoveWatchlistSymbol();
    void onOrderTypeChanged(int index);
    void onOrderSideChanged(int index);
    void onPlaceOrder();
    void onCancelSelectedOrder();
    void onOrderSelectionChanged();
    void refreshOrders(const QList<Order> &orders);
    void refreshPortfolio(const PortfolioSnapshot &snapshot, const QList<Position> &positions);
    void onOrderPanelToggled(bool expanded);
    void onPortfolioToggled(bool expanded);
    void onOrderRejected(const QString &symbol, const QString &errorCode, double rejectedQuantity);
    void onThemeToggled(bool checked);
    void onModeChanged(bool backtestMode);
    void onRunBacktest();
    void onResetBacktest();
    void onExportBacktestReport();
    void onResetAccount();
    void handleBacktestFinished(const BacktestResult &result);

private:
    enum class StatusTone { Neutral, Info, Success, Warning, Error };

    ChartWidget *m_chart;

    // Toolbar widgets
    QComboBox  *m_feedSelector;
    QComboBox  *m_intervalSelector;
    QComboBox  *m_historySelector;
    QLineEdit  *m_symbolEdit;
    QPushButton *m_startButton;
    QPushButton *m_stopButton;
    QLabel     *m_statusLabel;
    QToolButton *m_themeToggle;

    // Watchlist UI
    QToolButton *m_watchlistToggle;
    QWidget     *m_watchlistContainer;
    QListWidget *m_watchlistView;
    QLineEdit   *m_watchlistInput;
    QPushButton *m_watchlistAddButton;
    QPushButton *m_watchlistRemoveButton;

    // Order entry UI
    QComboBox   *m_orderTypeCombo;
    QComboBox   *m_orderSideCombo;
    QLineEdit   *m_orderQtyEdit;
    QLineEdit   *m_orderPriceEdit;
    QPushButton *m_placeOrderButton;
    QPushButton *m_cancelOrderButton;
    QTableWidget *m_ordersTable;
    QToolButton *m_orderToggleButton;
    QWidget     *m_orderContainer;

    // Portfolio UI
    QLabel      *m_balanceLabel;
    QLabel      *m_equityLabel;
    QLabel      *m_realizedLabel;
    QLabel      *m_unrealizedLabel;
    QLabel      *m_accountMarginLabel;
    QLabel      *m_orderMarginLabel;
    QLabel      *m_availableFundsLabel;
    QTableWidget *m_positionsTable;
    QToolButton  *m_portfolioToggleButton;
    QWidget      *m_portfolioContent;
    QPushButton  *m_resetAccountButton = nullptr;

    QDoubleValidator *m_qtyValidator;
    QDoubleValidator *m_priceValidator;

    ChartController   *m_chartController = nullptr;
    TradingController *m_tradingController = nullptr;
    BacktestController *m_backtestController = nullptr;

    QSplitter *m_horizontalSplit = nullptr;
    QSplitter *m_verticalSplit = nullptr;
    QWidget   *m_chartPanelWidget = nullptr;
    QWidget   *m_orderPanelWidget = nullptr;
    QWidget   *m_watchlistPanelWidget = nullptr;
    QWidget   *m_topAreaWidget = nullptr;
    QWidget   *m_portfolioPanelWidget = nullptr;
    QStackedWidget *m_orderModeStack = nullptr;
    QWidget   *m_tradeTicketPage = nullptr;
    QWidget   *m_backtestPage = nullptr;
    QStackedWidget *m_ordersStack = nullptr;
    QStackedWidget *m_portfolioStack = nullptr;
    QTableWidget *m_tradesTable = nullptr;
    QWidget   *m_backtestSummaryWidget = nullptr;

    QStringList m_watchlist;
    double m_lastPrice = 0.0;
    Quote  m_lastQuote;
    QString m_lastSymbol;
    int m_quantityPrecision = 6;
    bool m_feedRunning = false;

    int m_savedWatchlistWidth = 260;
    int m_savedOrderWidth = 260;
    int m_savedPortfolioHeight = 240;

    enum class Theme { Dark, Light };
    Theme m_theme = Theme::Dark;
    enum class UIMode { Trade, Backtest };
    UIMode m_mode = UIMode::Trade;
    QPushButton *m_tradeModeButton = nullptr;
    QPushButton *m_backtestModeButton = nullptr;

    void setupUi();
    void setupConnections();
    void buildWatchlistPanel(QFrame *panel);
    void buildOrderPanel(QFrame *panel);
    void buildPortfolioPanel(QFrame *panel);
    void populateIntervalSelector();
    void updateIntervalOptionsForMode(MarketDataProvider::FeedMode mode);
    bool intervalSupportedAtIndex(int index, MarketDataProvider::FeedMode mode) const;
    bool intervalSupportedForMode(const QString &code, MarketDataProvider::FeedMode mode) const;
    QString selectedIntervalCode() const;
    void setIntervalSelection(const QString &code);
    void applySelectedInterval(bool restartFeed);
    void populateHistorySelector();
    int selectedHistoryDepth() const;
    void setHistorySelection(int depth);
    void applyHistoryDepth(bool restartFeed);
    void restartActiveFeed();
    void populateWatchlist(const QString &selectSymbol = QString());
    void persistWatchlist();
    void persistSettings();
    void loadStateFromStorage();
    void updateOrderPriceVisibility();
    OrderManager::OrderType currentOrderType() const;
    void toggleWatchlistPanel(bool expanded, bool animate);
    void toggleOrderPanel(bool expanded, bool animate);
    void togglePortfolioPanel(bool expanded, bool animate);
    void updateOrderButtonAccent();
    void updateToggleButtonState(QToolButton *button, bool active);
    QString errorCodeToMessage(const QString &code) const;
    void applyTheme(Theme theme);
    void setStatus(StatusTone tone, const QString &text);
    void updateSymbolPlaceholder(MarketDataProvider::FeedMode mode);
    QString defaultSymbolForMode(MarketDataProvider::FeedMode mode) const;
    void buildBacktestPanel(QWidget *panel);
    MarketDataProvider::FeedMode dataSourceFromIndex(int index) const;
    void applyMode(UIMode mode);
    void updateToolbarState();
    BacktestConfig collectBacktestConfig() const;
    void showBacktestResult(const BacktestResult &result);
    void refreshTradesTable(const QList<CompletedTrade> &trades);
    void clearBacktestUi();
    QVector<ChartWidget::TradeMarker> markersForTrades(const QVector<Candle> &candles,
                                                       const QList<CompletedTrade> &trades) const;

    QComboBox   *m_btDataSourceCombo = nullptr;
    QDateEdit   *m_btStartDateEdit = nullptr;
    QDateEdit   *m_btEndDateEdit = nullptr;
    QLineEdit   *m_btInitialCapitalEdit = nullptr;
    QLineEdit   *m_btRiskEdit = nullptr;
    QComboBox   *m_btStrategyCombo = nullptr;
    QSpinBox    *m_btFastSpin = nullptr;
    QSpinBox    *m_btSlowSpin = nullptr;
    QLineEdit   *m_btCsvPathEdit = nullptr;
    QPushButton *m_btBrowseCsvButton = nullptr;
    QPushButton *m_btRunButton = nullptr;
    QPushButton *m_btResetButton = nullptr;
    QPushButton *m_btExportButton = nullptr;
    QLabel      *m_btInitialValueLabel = nullptr;
    QLabel      *m_btFinalEquityLabel = nullptr;
    QLabel      *m_btNetPnlLabel = nullptr;
    QLabel      *m_btDrawdownLabel = nullptr;
    QLabel      *m_btWinRateLabel = nullptr;
    QLabel      *m_btTradeCountLabel = nullptr;
};

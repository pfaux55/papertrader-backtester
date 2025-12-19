#include "papertraderapp.h"
#include <QDebug>

Q_LOGGING_CATEGORY(lcApp, "app")

PaperTraderApp::PaperTraderApp(QObject *parent)
    : QObject(parent)
{
    m_dataProvider = new MarketDataProvider(this);
    m_chartManager = new ChartManager(this);
    m_orderManager = new OrderManager(this);
    m_portfolioManager = new PortfolioManager(this);
    m_storageManager = StorageManager::getInstance();
    m_executionSimulator = new ExecutionSimulator(this);
    m_backtestManager = new BacktestManager(this);

    m_chartManager->setMarketDataProvider(m_dataProvider);
    m_chartManager->setStorageManager(m_storageManager);

    m_orderManager->setPortfolioManager(m_portfolioManager);
    m_executionSimulator->setOrderManager(m_orderManager);
    m_executionSimulator->setPortfolioManager(m_portfolioManager);
    m_backtestManager->setOrderManager(m_orderManager);
    m_backtestManager->setPortfolioManager(m_portfolioManager);
    m_backtestManager->setExecutionSimulator(m_executionSimulator);

    QObject::connect(m_dataProvider, &MarketDataProvider::connectionStateChanged,
                     this, [](bool ok){ qCInfo(lcApp) << (ok ? "Connected" : "Disconnected"); });

    QObject::connect(m_dataProvider, &MarketDataProvider::newCandle,
                     m_portfolioManager, &PortfolioManager::onCandle);
    QObject::connect(m_dataProvider, &MarketDataProvider::newCandle,
                     m_executionSimulator, &ExecutionSimulator::onCandle);

    QObject::connect(m_orderManager, &OrderManager::orderFilled,
                     m_portfolioManager, &PortfolioManager::applyFill);
    QObject::connect(m_orderManager, &OrderManager::ordersChanged,
                     m_portfolioManager, &PortfolioManager::onOrdersUpdated);

    // Restore portfolio first so order-margin calculations (from restored open orders)
    // correctly account for existing positions.
    if (m_storageManager && m_portfolioManager) {
        StorageManager::PortfolioData portfolio;
        if (m_storageManager->loadPortfolio(portfolio)) {
            m_portfolioManager->restoreState(portfolio.cash, portfolio.realizedPnL, portfolio.positions);
        }
    }

    if (m_storageManager && m_orderManager) {
        const QList<Order> restored = m_storageManager->loadOrders();
        if (!restored.isEmpty()) {
            m_orderManager->restoreOrders(restored);
        }
    }

    QObject::connect(m_orderManager, &OrderManager::ordersChanged,
                     this, [this](const QList<Order> &orders) {
                         if (m_storageManager) {
                             m_storageManager->saveOrders(orders);
                         }
                     });

    QObject::connect(m_portfolioManager, &PortfolioManager::portfolioChanged,
                     this, [this](const PortfolioSnapshot &snapshot, const QList<Position> &positions) {
                         if (m_storageManager) {
                             StorageManager::PortfolioData portfolio;
                             portfolio.cash = snapshot.accountBalance;
                             portfolio.realizedPnL = snapshot.realizedPnL;
                             portfolio.positions = positions;
                             m_storageManager->savePortfolio(portfolio);
                         }
                     });
}

void PaperTraderApp::start() {
    qCInfo(lcApp) << "Starting PaperTraderApp...";
    m_dataProvider->startFeed(MarketDataProvider::FeedMode::Binance);
}

void PaperTraderApp::stop() {
    qCInfo(lcApp) << "Stopping PaperTraderApp...";
    m_dataProvider->stopFeed();
}

void PaperTraderApp::startFeed(MarketDataProvider::FeedMode mode, const QString &symbol)
{
    if (!m_dataProvider)
        return;
    m_dataProvider->startFeed(mode, symbol);
}

void PaperTraderApp::stopFeed()
{
    if (!m_dataProvider)
        return;
    m_dataProvider->stopFeed();
}

void PaperTraderApp::setTradingMode(TradingMode mode)
{
    if (m_mode == mode)
        return;
    m_mode = mode;
    if (m_mode == TradingMode::Backtest)
        stopFeed();
}

#pragma once

#include <QObject>
#include <QDate>
#include <QVector>
#include <QList>

#include "marketdataprovider.h"
#include "models/candle.h"
#include "models/order.h"
#include "models/portfoliosnapshot.h"

class OrderManager;
class PortfolioManager;
class ExecutionSimulator;

struct CompletedTrade {
    QString symbol;
    QString direction;
    QDateTime entryTime;
    QDateTime exitTime;
    double entryPrice = 0.0;
    double exitPrice = 0.0;
    double quantity = 0.0;
    double pnl = 0.0;
};

enum class BacktestStrategy {
    PassiveHold,
    MovingAverage
};

struct BacktestConfig {
    QString symbol;
    MarketDataProvider::FeedMode feedMode = MarketDataProvider::FeedMode::Synthetic;
    QString interval;      // "1m", "5m", etc (reuses toolbar)
    QString ohlcCsvPath;   // Optional: load candles from CSV instead of generating a series.
    QDate startDate;
    QDate endDate;
    double initialCapital = 100000.0;
    double riskPerTradePct = 1.0;
    BacktestStrategy strategy = BacktestStrategy::PassiveHold;
    int fastPeriod = 5;
    int slowPeriod = 20;
};

struct BacktestResult {
    BacktestConfig config;
    QVector<Candle> candles;
    QList<CompletedTrade> trades;
    PortfolioSnapshot finalSnapshot;
    double initialCapital = 0.0;
    double finalEquity = 0.0;
    double netPnl = 0.0;
    double maxDrawdown = 0.0;
    double winRate = 0.0;  // 0-1 range
    int tradeCount = 0;
};

class BacktestManager : public QObject {
    Q_OBJECT
public:
    explicit BacktestManager(QObject *parent = nullptr);

    void setOrderManager(OrderManager *manager);
    void setPortfolioManager(PortfolioManager *manager);
    void setExecutionSimulator(ExecutionSimulator *simulator);

    BacktestResult run(const BacktestConfig &config);

signals:
    void runStarted(const BacktestConfig &config);
    void runFinished(const BacktestResult &result);

private:
    struct ActiveTrade {
        QString symbol;
        QString direction;
        QDateTime entryTime;
        double quantity = 0.0;
        double avgPrice = 0.0;
    };

    struct StrategyState {
        QVector<double> fastWindow;
        QVector<double> slowWindow;
        double fastAverage = 0.0;
        double slowAverage = 0.0;
        bool armedPassiveEntry = false;
    };

    QVector<Candle> generateSeries(const BacktestConfig &config) const;
    int intervalToMilliseconds(const QString &interval) const;
    void resetEngine(const BacktestConfig &config);
    void ensureDateRangeValid(BacktestConfig &config) const;
    void feedCandle(const Candle &candle);
    void runStrategy(const Candle &candle,
                     const BacktestConfig &config,
                     StrategyState &state);
    void maybeEnterPassive(const Candle &candle,
                           const BacktestConfig &config,
                           StrategyState &state);
    void runMovingAverageStrategy(const Candle &candle,
                                  const BacktestConfig &config,
                                  StrategyState &state);
    double currentPosition(const QString &symbol) const;
    void placeMarket(const QString &symbol,
                     const QString &side,
                     double quantity,
                     double price,
                     const QDateTime &timestamp);
    void finalizeTrade(const QString &symbol,
                       double qty,
                       double price,
                       const QDateTime &timestamp);
    void recordEquity(double equity);
    double computeDrawdown() const;
    double evaluatePositionSize(double price,
                                double riskPct,
                                double capital) const;

    OrderManager *m_orderManager = nullptr;
    PortfolioManager *m_portfolioManager = nullptr;
    ExecutionSimulator *m_executionSimulator = nullptr;

    QList<CompletedTrade> m_completedTrades;
    ActiveTrade m_activeTrade;
    QVector<double> m_equityCurve;
};

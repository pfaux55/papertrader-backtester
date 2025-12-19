#include "backtestmanager.h"

#include <QDateTime>
#include <QHash>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTimeZone>
#include <QtMath>
#include <algorithm>

#include "executionsimulator.h"
#include "ohlccsvloader.h"
#include "ordermanager.h"
#include "portfoliomanager.h"
#include "models/position.h"

BacktestManager::BacktestManager(QObject *parent)
    : QObject(parent) {}

void BacktestManager::setOrderManager(OrderManager *manager)
{
    m_orderManager = manager;
}

void BacktestManager::setPortfolioManager(PortfolioManager *manager)
{
    m_portfolioManager = manager;
}

void BacktestManager::setExecutionSimulator(ExecutionSimulator *simulator)
{
    m_executionSimulator = simulator;
}

BacktestResult BacktestManager::run(const BacktestConfig &inputConfig)
{
    BacktestResult result;
    if (!m_orderManager || !m_portfolioManager)
        return result;

    BacktestConfig config = inputConfig;
    const bool usingCsv = !config.ohlcCsvPath.trimmed().isEmpty();
    if (!usingCsv) {
        ensureDateRangeValid(config);
    }

    emit runStarted(config);

    resetEngine(config);

    QVector<Candle> candles;
    if (usingCsv) {
        OhlcCsvLoader loader;
        const auto loaded = loader.load(config.ohlcCsvPath,
                                        config.symbol,
                                        config.startDate,
                                        config.endDate);
        candles = loaded.candles;
    } else {
        candles = generateSeries(config);
    }

    if (candles.isEmpty()) {
        result.config = config;
        result.initialCapital = config.initialCapital;
        result.finalSnapshot = m_portfolioManager->snapshot();
        result.finalEquity = result.finalSnapshot.equity;
        result.netPnl = result.finalEquity - result.initialCapital;
        emit runFinished(result);
        return result;
    }
    StrategyState strategy;
    m_equityCurve.clear();
    recordEquity(config.initialCapital);

    for (const Candle &candle : candles) {
        feedCandle(candle);
        runStrategy(candle, config, strategy);
        const PortfolioSnapshot snap = m_portfolioManager->snapshot();
        recordEquity(snap.equity > 0.0 ? snap.equity : snap.accountBalance);
    }

    // Close any open exposure at the last known price so results are realized.
    const double openQty = currentPosition(config.symbol);
    if (openQty > 0.0 && !candles.isEmpty()) {
        placeMarket(config.symbol,
                    QStringLiteral("SELL"),
                    openQty,
                    candles.last().close,
                    candles.last().timestamp);
    }

    const PortfolioSnapshot finalSnap = m_portfolioManager->snapshot();
    recordEquity(finalSnap.equity > 0.0 ? finalSnap.equity : finalSnap.accountBalance);

    result.config = config;
    result.candles = candles;
    result.trades = m_completedTrades;
    result.finalSnapshot = finalSnap;
    result.initialCapital = config.initialCapital;
    result.finalEquity = result.finalSnapshot.equity;
    result.netPnl = result.finalEquity - config.initialCapital;
    result.maxDrawdown = computeDrawdown();
    result.tradeCount = m_completedTrades.size();
    if (result.tradeCount > 0) {
        int wins = 0;
        for (const CompletedTrade &trade : m_completedTrades) {
            if (trade.pnl > 0.0)
                ++wins;
        }
        result.winRate = static_cast<double>(wins) / static_cast<double>(result.tradeCount);
    } else {
        result.winRate = 0.0;
    }

    emit runFinished(result);
    return result;
}

void BacktestManager::resetEngine(const BacktestConfig &config)
{
    if (m_orderManager)
        m_orderManager->reset();
    if (m_portfolioManager)
        m_portfolioManager->reset(config.initialCapital);
    if (m_executionSimulator)
        m_executionSimulator->reset();

    m_activeTrade = {};
    m_completedTrades.clear();
    m_equityCurve.clear();
}

void BacktestManager::ensureDateRangeValid(BacktestConfig &config) const
{
    QDate today = QDate::currentDate();
    if (!config.startDate.isValid())
        config.startDate = today.addDays(-30);
    if (!config.endDate.isValid() || config.endDate <= config.startDate)
        config.endDate = config.startDate.addDays(30);
}

QVector<Candle> BacktestManager::generateSeries(const BacktestConfig &config) const
{
    QVector<Candle> candles;

    const int intervalMs = intervalToMilliseconds(config.interval);
    if (intervalMs <= 0)
        return candles;

    QDateTime start(config.startDate, QTime(0, 0), QTimeZone::utc());
    QDateTime end(config.endDate, QTime(23, 59, 59), QTimeZone::utc());
    const qint64 totalMs = start.msecsTo(end);
    if (totalMs <= 0)
        return candles;

    const int maxBars = std::clamp(static_cast<int>(totalMs / intervalMs), 50, 5000);
    candles.reserve(maxBars);

    const QString symbol = config.symbol.isEmpty()
                               ? QStringLiteral("TEST")
                               : config.symbol.toUpper();
    const quint32 seed = qHash(symbol)
                         ^ static_cast<quint32>(config.startDate.toJulianDay())
                         ^ static_cast<quint32>(config.endDate.toJulianDay());
    QRandomGenerator rng(seed);

    double price = 100.0 + rng.generateDouble() * 50.0;
    const double modeVolatility = (config.feedMode == MarketDataProvider::FeedMode::Binance)
                                      ? 4.0
                                      : (config.feedMode == MarketDataProvider::FeedMode::Stocks ? 1.5 : 2.5);

    for (int i = 0; i < maxBars; ++i) {
        const double drift = std::sin(static_cast<double>(i) / 18.0) * modeVolatility;
        const double noise = (rng.generateDouble() - 0.5) * modeVolatility;
        const double open = price;
        double close = price + drift + noise;
        if (close <= 1.0)
            close = 1.0 + rng.generateDouble();
        const double high = std::max(open, close) + rng.generateDouble();
        const double low = std::min(open, close) - rng.generateDouble();

        Candle candle;
        candle.symbol = symbol;
        candle.timestamp = start.addMSecs(static_cast<qint64>(intervalMs) * i);
        candle.open = open;
        candle.close = close;
        candle.high = high;
        candle.low = low < 0.0 ? 0.0 : low;
        candle.volume = 1000 + rng.generateDouble() * 5000;
        candles.append(candle);
        price = close;
    }

    return candles;
}

int BacktestManager::intervalToMilliseconds(const QString &interval) const
{
    if (interval.isEmpty())
        return 60000;

    const QString normalized = interval.trimmed().toLower();
    QRegularExpression re(QStringLiteral("^(\\d+)([smhdw])$"));
    const QRegularExpressionMatch match = re.match(normalized);
    if (!match.hasMatch())
        return 60000;

    const int value = match.captured(1).toInt();
    const QString unit = match.captured(2);
    qint64 multiplier = 1000;
    if (unit == QLatin1String("m"))
        multiplier *= 60;
    else if (unit == QLatin1String("h"))
        multiplier *= 3600;
    else if (unit == QLatin1String("d"))
        multiplier *= 86400;
    else if (unit == QLatin1String("w"))
        multiplier *= 604800;

    const qint64 ms = std::clamp<qint64>(value * multiplier, 1000, 86400ll * 1000ll * 30ll);
    return static_cast<int>(ms);
}

void BacktestManager::feedCandle(const Candle &candle)
{
    if (m_portfolioManager)
        m_portfolioManager->onCandle(candle);
    if (m_executionSimulator)
        m_executionSimulator->onCandle(candle);
    if (m_orderManager)
        m_orderManager->setLastPrice(candle.symbol, candle.close);
}

void BacktestManager::runStrategy(const Candle &candle,
                                  const BacktestConfig &config,
                                  StrategyState &state)
{
    switch (config.strategy) {
    case BacktestStrategy::PassiveHold:
        maybeEnterPassive(candle, config, state);
        break;
    case BacktestStrategy::MovingAverage:
    default:
        runMovingAverageStrategy(candle, config, state);
        break;
    }
}

void BacktestManager::maybeEnterPassive(const Candle &candle,
                                        const BacktestConfig &config,
                                        StrategyState &state)
{
    if (state.armedPassiveEntry)
        return;
    state.armedPassiveEntry = true;

    const double qty = evaluatePositionSize(candle.close, 95.0, config.initialCapital);
    placeMarket(candle.symbol, QStringLiteral("BUY"), qty, candle.close, candle.timestamp);
}

void BacktestManager::runMovingAverageStrategy(const Candle &candle,
                                               const BacktestConfig &config,
                                               StrategyState &state)
{
    const int fastPeriod = std::max(1, config.fastPeriod);
    const int slowPeriod = std::max(fastPeriod + 1, config.slowPeriod);

    state.fastWindow.append(candle.close);
    if (state.fastWindow.size() > fastPeriod)
        state.fastWindow.removeFirst();

    state.slowWindow.append(candle.close);
    if (state.slowWindow.size() > slowPeriod)
        state.slowWindow.removeFirst();

    if (state.slowWindow.size() < slowPeriod)
        return;

    auto averageOf = [](const QVector<double> &window) {
        double sum = 0.0;
        for (double v : window)
            sum += v;
        return window.isEmpty() ? 0.0 : (sum / static_cast<double>(window.size()));
    };

    const double prevFast = state.fastAverage;
    const double prevSlow = state.slowAverage;
    state.fastAverage = averageOf(state.fastWindow);
    state.slowAverage = averageOf(state.slowWindow);

    const bool hasCrossUp = prevFast <= prevSlow && state.fastAverage > state.slowAverage;
    const bool hasCrossDown = prevFast >= prevSlow && state.fastAverage < state.slowAverage;

    const double existingQty = currentPosition(candle.symbol);
    const PortfolioSnapshot snap = m_portfolioManager->snapshot();
    const double qty = evaluatePositionSize(candle.close,
                                            config.riskPerTradePct,
                                            snap.availableFunds > 0.0 ? snap.availableFunds : snap.accountBalance);

    if (hasCrossUp && existingQty <= 0.0 && qty > 0.0) {
        placeMarket(candle.symbol, QStringLiteral("BUY"), qty, candle.close, candle.timestamp);
    } else if (hasCrossDown && existingQty > 0.0) {
        placeMarket(candle.symbol, QStringLiteral("SELL"), existingQty, candle.close, candle.timestamp);
    }
}

double BacktestManager::currentPosition(const QString &symbol) const
{
    if (!m_portfolioManager)
        return 0.0;
    const QList<Position> positions = m_portfolioManager->positions();
    for (const Position &pos : positions) {
        if (pos.symbol.compare(symbol, Qt::CaseInsensitive) == 0)
            return pos.qty;
    }
    return 0.0;
}

void BacktestManager::placeMarket(const QString &symbol,
                                  const QString &side,
                                  double quantity,
                                  double price,
                                  const QDateTime &timestamp)
{
    if (!m_orderManager || quantity <= 0.0 || price <= 0.0)
        return;

    const OrderManager::OrderPlacementResult result =
        m_orderManager->placeOrder(OrderManager::OrderType::Market,
                                   symbol,
                                   side,
                                   quantity,
                                   price);
    if (!result.accepted || result.order.filledQuantity <= 0.0)
        return;

    const bool isBuy = side.compare(QStringLiteral("BUY"), Qt::CaseInsensitive) == 0;
    if (isBuy) {
        const double prevQty = m_activeTrade.quantity;
        const double fillQty = result.order.filledQuantity;
        const double totalQty = prevQty + fillQty;
        if (totalQty <= 0.0)
            return;

        if (!m_activeTrade.entryTime.isValid())
            m_activeTrade.entryTime = timestamp;
        m_activeTrade.symbol = symbol.toUpper();
        m_activeTrade.direction = QStringLiteral("LONG");
        m_activeTrade.avgPrice = ((m_activeTrade.avgPrice * prevQty)
                                  + (result.order.filledPrice * fillQty))
                                 / totalQty;
        m_activeTrade.quantity = totalQty;
    } else {
        finalizeTrade(symbol,
                      result.order.filledQuantity,
                      result.order.filledPrice,
                      timestamp);
    }
}

void BacktestManager::finalizeTrade(const QString &symbol,
                                    double qty,
                                    double price,
                                    const QDateTime &timestamp)
{
    if (m_activeTrade.quantity <= 0.0 || qty <= 0.0)
        return;

    const double closingQty = std::min(qty, m_activeTrade.quantity);
    if (closingQty <= 0.0)
        return;

    CompletedTrade trade;
    trade.symbol = symbol.toUpper();
    trade.direction = m_activeTrade.direction;
    trade.entryTime = m_activeTrade.entryTime.isValid()
                          ? m_activeTrade.entryTime
                          : timestamp;
    trade.exitTime = timestamp;
    trade.entryPrice = m_activeTrade.avgPrice;
    trade.exitPrice = price;
    trade.quantity = closingQty;
    trade.pnl = (price - trade.entryPrice) * closingQty;
    m_completedTrades.append(trade);

    m_activeTrade.quantity -= closingQty;
    if (m_activeTrade.quantity <= 1e-9) {
        m_activeTrade = {};
    }
}

void BacktestManager::recordEquity(double equity)
{
    if (equity <= 0.0)
        return;
    m_equityCurve.append(equity);
}

double BacktestManager::computeDrawdown() const
{
    if (m_equityCurve.isEmpty())
        return 0.0;

    double peak = m_equityCurve.first();
    double maxDrawdown = 0.0;
    for (double point : m_equityCurve) {
        if (point > peak)
            peak = point;
        const double drawdown = (peak - point);
        if (drawdown > maxDrawdown)
            maxDrawdown = drawdown;
    }
    return maxDrawdown;
}

double BacktestManager::evaluatePositionSize(double price,
                                             double riskPct,
                                             double capital) const
{
    if (price <= 0.0 || capital <= 0.0)
        return 0.0;

    double pct = std::clamp(riskPct, 0.1, 100.0) / 100.0;
    const double notional = capital * pct;
    return notional / price;
}

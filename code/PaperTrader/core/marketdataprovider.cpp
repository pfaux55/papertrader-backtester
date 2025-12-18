#include "marketdataprovider.h"
#include <algorithm>
#include <limits>
#include <cmath>
#include <QRandomGenerator>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>


Q_LOGGING_CATEGORY(lcMarket, "market")

namespace {

int intervalToMilliseconds(const QString &interval);

const QSet<QString> kBinanceIntervals = {
    QStringLiteral("1s"), QStringLiteral("5s"), QStringLiteral("15s"), QStringLiteral("30s"),
    QStringLiteral("1m"), QStringLiteral("3m"),
    QStringLiteral("5m"), QStringLiteral("15m"), QStringLiteral("30m"),
    QStringLiteral("1h"), QStringLiteral("2h"), QStringLiteral("4h"),
    QStringLiteral("6h"), QStringLiteral("8h"), QStringLiteral("12h"),
    QStringLiteral("1d"), QStringLiteral("3d"), QStringLiteral("1w")
};

const QSet<QString> kStockIntervals = {
    QStringLiteral("1m"), QStringLiteral("2m"),
    QStringLiteral("5m"), QStringLiteral("15m"),
    QStringLiteral("30m"), QStringLiteral("1h"),
    QStringLiteral("1d"), QStringLiteral("1w")
};

QString yahooIntervalCode(const QString &interval)
{
    if (interval == QLatin1String("1w"))
        return QStringLiteral("1wk");
    return interval;
}

QString yahooRangeForRequest(const QString &interval, int limit)
{
    const qint64 ms = static_cast<qint64>(intervalToMilliseconds(interval));
    const qint64 minutes = (ms / 60000) * std::max(1, limit);
    const qint64 dayMinutes = 24 * 60;

    if (minutes <= dayMinutes) return QStringLiteral("1d");
    if (minutes <= 5 * dayMinutes) return QStringLiteral("5d");
    if (minutes <= 30 * dayMinutes) return QStringLiteral("1mo");
    if (minutes <= 90 * dayMinutes) return QStringLiteral("3mo");
    if (minutes <= 180 * dayMinutes) return QStringLiteral("6mo");
    if (minutes <= 365 * dayMinutes) return QStringLiteral("1y");
    if (minutes <= 2 * 365 * dayMinutes) return QStringLiteral("2y");
    if (minutes <= 5 * 365 * dayMinutes) return QStringLiteral("5y");
    return QStringLiteral("10y");
}

QString normalizeInterval(MarketDataProvider::FeedMode mode,
                          const QString &rawInterval)
{
    QString interval = rawInterval.trimmed().toLower();
    if (interval.isEmpty()) {
        if (mode == MarketDataProvider::FeedMode::Synthetic)
            return QStringLiteral("1s");
        return QStringLiteral("1m");
    }

    if (mode == MarketDataProvider::FeedMode::Binance
        && !kBinanceIntervals.contains(interval)) {
        return QStringLiteral("1m");
    }

    if (mode == MarketDataProvider::FeedMode::Stocks
        && !kStockIntervals.contains(interval)) {
        return QStringLiteral("1m");
    }

    return interval;
}

int intervalToMilliseconds(const QString &interval)
{
    const QRegularExpression re(QStringLiteral("^(\\d+)([smhdw])$"));
    const QRegularExpressionMatch match = re.match(interval.toLower());
    if (!match.hasMatch())
        return 1000;

    const int value = match.captured(1).toInt();
    const QString unit = match.captured(2);

    qint64 multiplier = 1000; // seconds
    if (unit == QLatin1String("m")) multiplier *= 60;
    else if (unit == QLatin1String("h")) multiplier *= 3600;
    else if (unit == QLatin1String("d")) multiplier *= 86400;
    else if (unit == QLatin1String("w")) multiplier *= 604800;

    const qint64 ms = std::max<qint64>(1000, value * multiplier);
    return static_cast<int>(std::min<qint64>(ms, std::numeric_limits<int>::max()));
}

}

MarketDataProvider::MarketDataProvider(QObject *parent)
    : QObject(parent)
{
    QObject::connect(&m_timer, &QTimer::timeout, this, [this]() {
        Candle c;
        c.symbol = m_activeSymbol.isEmpty() ? QStringLiteral("TEST") : m_activeSymbol;
        c.timestamp = QDateTime::currentDateTimeUtc();
        double change = (QRandomGenerator::global()->bounded(-5, 5)) / 10.0;
        c.open = m_lastPrice;
        c.close = m_lastPrice + change;
        c.high = std::max(c.open, c.close) + 0.3;
        c.low  = std::min(c.open, c.close) - 0.3;
        c.volume = QRandomGenerator::global()->bounded(50, 200);
        m_lastPrice = c.close;
        emit newCandle(c);
    });

}

void MarketDataProvider::startFeed(FeedMode mode,
                                   const QString &symbol,
                                   const QString &interval,
                                   int historyDepth)
{
    stopFeed();
    m_currentMode = mode;
    const QString normalizedInterval = normalizeInterval(mode, interval);
    m_requestedHistory = std::clamp(historyDepth, 0, 1000);
    QString requestedSymbol = symbol;
    if (requestedSymbol.isEmpty()) {
        switch (mode) {
        case FeedMode::Binance:
            requestedSymbol = QStringLiteral("btcusdt");
            break;
        case FeedMode::Stocks:
            requestedSymbol = QStringLiteral("AAPL");
            break;
        case FeedMode::Synthetic:
        default:
            requestedSymbol = QStringLiteral("TEST");
            break;
        }
    }
    m_activeSymbol = requestedSymbol.toUpper();
    m_activeInterval = normalizedInterval;

    switch (mode) {
    case FeedMode::Synthetic:
        emitSyntheticHistory(m_activeSymbol, normalizedInterval, m_requestedHistory);
        startSyntheticFeed(normalizedInterval);
        break;

    case FeedMode::Binance: {
        const QString symLower = requestedSymbol.toLower();
        fetchBinanceHistory(m_activeSymbol, normalizedInterval, m_requestedHistory);
        startBinanceFeed(symLower, normalizedInterval);
        break;
    }

    case FeedMode::Stocks: {
        const QString symUpper = requestedSymbol.toUpper();
        m_lastStockTimestamp = 0;
        fetchYahooHistory(symUpper, normalizedInterval, m_requestedHistory);
        startYahooFeed(symUpper, normalizedInterval);
        break;
    }

    }
}

void MarketDataProvider::stopFeed()
{
    // Stop synthetic feed timer (if used)
    if (m_timer.isActive())
        m_timer.stop();

    // Stop Binance websocket (if active)
    if (m_binanceActive && m_socket.isValid()) {
        m_socket.close();
        m_binanceActive = false;
    }

    if (m_stockTimer.isActive())
        m_stockTimer.stop();
    m_stockActive = false;
    m_lastStockTimestamp = 0;

    // Normalize connection state: emit once if we were connected
    if (m_connected) {
        m_connected = false;
        emit connectionStateChanged(false);
    }
}

void MarketDataProvider::startSyntheticFeed(const QString &interval)
{
    const int ms = intervalToMilliseconds(interval);
    m_timer.setInterval(ms);
    m_timer.start();
    if (!m_connected) {
        m_connected = true;
        emit connectionStateChanged(true);
    }
    qCInfo(lcMarket) << "Synthetic feed started.";
}

void MarketDataProvider::startBinanceFeed(const QString &symbol,
                                          const QString &interval)
{
    // ✅ Prevent duplicate signal connections
    QObject::disconnect(&m_socket, nullptr, this, nullptr);
    if (m_socket.isValid()) {
        m_socket.close();
    }

    QString endpoint = QStringLiteral("wss://stream.binance.com:9443/ws/%1@kline_%2")
                           .arg(symbol.toLower(), interval);

    QObject::connect(&m_socket, &QWebSocket::connected, this, [this, symbol]() {
        m_binanceActive = true;
        m_connected = true;
        emit connectionStateChanged(true);
        qCInfo(lcMarket) << "Binance connected:" << symbol;
    });

    QObject::connect(&m_socket, &QWebSocket::disconnected, this, [this]() {
        m_binanceActive = false;
        m_connected = false;
        emit connectionStateChanged(false);
        qCWarning(lcMarket) << "Binance disconnected.";
    });

    QObject::connect(&m_socket, &QWebSocket::textMessageReceived,
                     this, [this](const QString &msg) {
                         QJsonDocument doc = QJsonDocument::fromJson(msg.toUtf8());
                         if (!doc.isObject()) return;
                         QJsonObject k = doc.object().value("k").toObject();
                         if (k.isEmpty() || !k["x"].toBool()) return;  // only closed candles
                         Candle c;
                         c.symbol = doc.object().value("s").toString();
                         c.timestamp = QDateTime::fromMSecsSinceEpoch(k["t"].toVariant().toLongLong());
                         c.open  = k["o"].toString().toDouble();
                         c.high  = k["h"].toString().toDouble();
                         c.low   = k["l"].toString().toDouble();
                         c.close = k["c"].toString().toDouble();
                         c.volume = k["v"].toString().toDouble();
                         emit newCandle(c);
                     });

    qCInfo(lcMarket) << "Connecting to Binance:" << endpoint;
    m_socket.open(QUrl(endpoint));
}

void MarketDataProvider::emitSyntheticHistory(const QString &symbol,
                                              const QString &interval,
                                              int limit)
{
    if (limit <= 0)
        return;

    const QString sym = symbol.isEmpty() ? QStringLiteral("TEST") : symbol.toUpper();
    const int ms = intervalToMilliseconds(interval);
    QDateTime timestamp = QDateTime::currentDateTimeUtc().addMSecs(-static_cast<qint64>(ms) * std::max(0, limit - 1));
    double price = (m_lastPrice > 0.0) ? m_lastPrice : 20000.0;

    for (int i = 0; i < limit; ++i) {
        Candle c;
        c.symbol = sym;
        c.timestamp = timestamp;
        const double change = (QRandomGenerator::global()->bounded(-50, 50)) / 100.0;
        c.open = price;
        c.close = price + change;
        c.high = std::max(c.open, c.close) + 0.5;
        c.low = std::min(c.open, c.close) - 0.5;
        c.volume = QRandomGenerator::global()->bounded(20, 150);
        emit newCandle(c);
        price = c.close;
        timestamp = timestamp.addMSecs(ms);
    }

    m_lastPrice = price;
}

void MarketDataProvider::fetchBinanceHistory(const QString &symbol,
                                             const QString &interval,
                                             int limit)
{
    if (limit <= 0)
        return;

    const int clampedLimit = std::clamp(limit, 1, 1000);
    QUrl url(QStringLiteral("https://api.binance.com/api/v3/klines"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("symbol"), symbol.toUpper());
    query.addQueryItem(QStringLiteral("interval"), interval);
    query.addQueryItem(QStringLiteral("limit"), QString::number(clampedLimit));
    url.setQuery(query);

    QNetworkRequest request(url);
    auto *reply = m_network.get(request);
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, symbol]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            qCWarning(lcMarket) << "Failed to fetch history for" << symbol << reply->errorString();
            return;
        }

        const QByteArray payload = reply->readAll();
        const QJsonDocument doc = QJsonDocument::fromJson(payload);
        if (!doc.isArray())
            return;

        const QJsonArray arr = doc.array();
        for (const QJsonValue &val : arr) {
            const QJsonArray row = val.toArray();
            if (row.size() < 6)
                continue;
            Candle c;
            c.symbol = symbol.toUpper();
            c.timestamp = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(row.at(0).toVariant().toLongLong()), Qt::UTC);
            c.open = row.at(1).toString().toDouble();
            c.high = row.at(2).toString().toDouble();
            c.low = row.at(3).toString().toDouble();
            c.close = row.at(4).toString().toDouble();
            c.volume = row.at(5).toString().toDouble();
            emit newCandle(c);
        }
    });
}

void MarketDataProvider::startYahooFeed(const QString &symbol,
                                        const QString &interval)
{
    QObject::disconnect(&m_stockTimer, nullptr, this, nullptr);
    m_stockTimer.stop();

    const int pollMs = std::clamp(intervalToMilliseconds(interval) / 2, 5000, 60000);
    QObject::connect(&m_stockTimer, &QTimer::timeout,
                     this, [this]() {
                         fetchYahooIncremental(m_activeSymbol, m_activeInterval, 2);
                     });
    m_stockTimer.start(pollMs);
    m_stockActive = true;
    qCInfo(lcMarket) << "Yahoo Finance feed scheduled for" << symbol
                     << "every" << pollMs << "ms";

    fetchYahooIncremental(m_activeSymbol, m_activeInterval, 2);
}

void MarketDataProvider::fetchYahooHistory(const QString &symbol,
                                           const QString &interval,
                                           int limit)
{
    if (limit <= 0)
        return;

    const int clampedLimit = std::clamp(limit, 1, 1200);
    const QString range = yahooRangeForRequest(interval, clampedLimit);

    QUrl url(QStringLiteral("https://query1.finance.yahoo.com/v8/finance/chart/%1")
                 .arg(symbol));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("interval"), yahooIntervalCode(interval));
    query.addQueryItem(QStringLiteral("range"), range);
    query.addQueryItem(QStringLiteral("includePrePost"), QStringLiteral("false"));
    query.addQueryItem(QStringLiteral("corsDomain"), QStringLiteral("finance.yahoo.com"));
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("PaperTrader/1.0 (+cs3307-papertrader)"));

    auto *reply = m_network.get(request);
    QObject::connect(reply, &QNetworkReply::finished,
                     this, [this, reply, symbol, clampedLimit]() {
                         processYahooResponse(reply, symbol, clampedLimit, true);
                     });
}

void MarketDataProvider::fetchYahooIncremental(const QString &symbol,
                                               const QString &interval,
                                               int bars)
{
    if (symbol.isEmpty() || interval.isEmpty())
        return;

    const int clampedBars = std::clamp(bars, 1, 20);
    const QString range = yahooRangeForRequest(interval,
                                               std::max(clampedBars, 30));

    QUrl url(QStringLiteral("https://query1.finance.yahoo.com/v8/finance/chart/%1")
                 .arg(symbol));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("interval"), yahooIntervalCode(interval));
    query.addQueryItem(QStringLiteral("range"), range);
    query.addQueryItem(QStringLiteral("includePrePost"), QStringLiteral("false"));
    query.addQueryItem(QStringLiteral("corsDomain"), QStringLiteral("finance.yahoo.com"));
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("PaperTrader/1.0 (+cs3307-papertrader)"));

    auto *reply = m_network.get(request);
    QObject::connect(reply, &QNetworkReply::finished,
                     this, [this, reply, symbol, clampedBars]() {
                         processYahooResponse(reply, symbol, clampedBars, false);
                     });
}

void MarketDataProvider::processYahooResponse(QNetworkReply *reply,
                                              const QString &symbol,
                                              int limit,
                                              bool forceEmit)
{
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        qCWarning(lcMarket) << "Yahoo Finance request failed for" << symbol
                            << reply->errorString();
        if (m_currentMode == FeedMode::Stocks && m_stockActive) {
            m_connected = false;
            emit connectionStateChanged(false);
        }
        return;
    }

    const QByteArray payload = reply->readAll();
    const QJsonDocument doc = QJsonDocument::fromJson(payload);
    if (!doc.isObject())
        return;

    const QJsonObject chart = doc.object().value(QStringLiteral("chart")).toObject();
    const QJsonArray results = chart.value(QStringLiteral("result")).toArray();
    if (results.isEmpty())
        return;
    const QJsonObject result = results.first().toObject();
    const QJsonArray timestamps = result.value(QStringLiteral("timestamp")).toArray();
    if (timestamps.isEmpty())
        return;

    const QJsonObject indicators = result.value(QStringLiteral("indicators")).toObject();
    const QJsonArray quoteArr = indicators.value(QStringLiteral("quote")).toArray();
    if (quoteArr.isEmpty())
        return;
    const QJsonObject quote = quoteArr.first().toObject();
    const QJsonArray opens = quote.value(QStringLiteral("open")).toArray();
    const QJsonArray highs = quote.value(QStringLiteral("high")).toArray();
    const QJsonArray lows = quote.value(QStringLiteral("low")).toArray();
    const QJsonArray closes = quote.value(QStringLiteral("close")).toArray();
    const QJsonArray volumes = quote.value(QStringLiteral("volume")).toArray();

    const int total = timestamps.size();
    if (total <= 0)
        return;

    const int startIndex = limit > 0 ? std::max(0, total - limit) : 0;
    bool emitted = false;
    for (int i = startIndex; i < total; ++i) {
        if (i >= opens.size() || i >= highs.size()
            || i >= lows.size() || i >= closes.size()
            || i >= volumes.size()) {
            continue;
        }

        const qint64 ts = static_cast<qint64>(timestamps.at(i).toVariant().toLongLong());
        if (ts <= 0)
            continue;

        const qint64 ms = ts * 1000LL;
        if (!forceEmit && ms <= m_lastStockTimestamp)
            continue;

        const QJsonValue openVal = opens.at(i);
        const QJsonValue highVal = highs.at(i);
        const QJsonValue lowVal = lows.at(i);
        const QJsonValue closeVal = closes.at(i);
        const QJsonValue volVal = volumes.at(i);
        if (openVal.isNull() || highVal.isNull()
            || lowVal.isNull() || closeVal.isNull()) {
            continue;
        }

        Candle c;
        c.symbol = symbol.toUpper();
        c.timestamp = QDateTime::fromMSecsSinceEpoch(ms, Qt::UTC);
        c.open = openVal.toDouble();
        c.high = highVal.toDouble();
        c.low = lowVal.toDouble();
        c.close = closeVal.toDouble();
        c.volume = volVal.isNull() ? 0.0 : volVal.toDouble();

        if (std::isnan(c.open) || std::isnan(c.high)
            || std::isnan(c.low) || std::isnan(c.close)) {
            continue;
        }

        m_lastStockTimestamp = ms;
        emit newCandle(c);
        emitted = true;
    }

    if (emitted && m_currentMode == FeedMode::Stocks && !m_connected) {
        m_connected = true;
        emit connectionStateChanged(true);
    }
}

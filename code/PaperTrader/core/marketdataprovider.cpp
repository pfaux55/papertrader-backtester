#include "marketdataprovider.h"
#include <algorithm>
#include <limits>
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

const QSet<QString> kBinanceIntervals = {
    QStringLiteral("1s"), QStringLiteral("5s"), QStringLiteral("15s"), QStringLiteral("30s"),
    QStringLiteral("1m"), QStringLiteral("3m"),
    QStringLiteral("5m"), QStringLiteral("15m"), QStringLiteral("30m"),
    QStringLiteral("1h"), QStringLiteral("2h"), QStringLiteral("4h"),
    QStringLiteral("6h"), QStringLiteral("8h"), QStringLiteral("12h"),
    QStringLiteral("1d"), QStringLiteral("3d"), QStringLiteral("1w")
};

QString normalizeInterval(MarketDataProvider::FeedMode mode,
                          const QString &rawInterval)
{
    QString interval = rawInterval.trimmed().toLower();
    if (interval.isEmpty()) {
        return mode == MarketDataProvider::FeedMode::Synthetic
                   ? QStringLiteral("1s")
                   : QStringLiteral("1m");
    }

    if (mode == MarketDataProvider::FeedMode::Binance
        && !kBinanceIntervals.contains(interval)) {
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
        requestedSymbol = (mode == FeedMode::Binance)
                              ? QStringLiteral("btcusdt")
                              : QStringLiteral("TEST");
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

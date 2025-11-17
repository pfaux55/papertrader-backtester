#pragma once
#include <QObject>
#include <QTimer>
#include <QWebSocket>
#include <QNetworkAccessManager>
#include <QLoggingCategory>
#include "models/candle.h"

Q_DECLARE_LOGGING_CATEGORY(lcMarket)

/**
 * MarketDataProvider: provides synthetic or live market feeds.
 *
 * Supports:
 *  - Synthetic random candles
 *  - Binance live WebSocket feed
 */
class MarketDataProvider : public QObject {
    Q_OBJECT
public:
    enum class FeedMode { Synthetic, Binance };

    explicit MarketDataProvider(QObject *parent = nullptr);

    // Unified public feed entrypoint
    void startFeed(FeedMode mode,
                   const QString &symbol = QString(),
                   const QString &interval = QString(),
                   int historyDepth = 250);
    void stopFeed();

signals:
    void newCandle(const Candle &c);
    void connectionStateChanged(bool connected);

private:
    // ---- Synthetic feed ----
    void startSyntheticFeed(const QString &interval);
    void emitSyntheticHistory(const QString &symbol,
                              const QString &interval,
                              int limit);
    QTimer m_timer;
    double m_lastPrice = 20000.0;

    // ---- Binance feed ----
    void startBinanceFeed(const QString &symbol = "btcusdt",
                          const QString &interval = "1m");
    void fetchBinanceHistory(const QString &symbol,
                             const QString &interval,
                             int limit);
    QWebSocket m_socket;
    QNetworkAccessManager m_network;
    bool m_binanceActive = false;
    bool m_connected = false;
    int m_requestedHistory = 0;
    QString m_activeSymbol;
    QString m_activeInterval;

    FeedMode m_currentMode = FeedMode::Synthetic;
};

#pragma once
#include <QObject>
#include <QTimer>
#include <QWebSocket>
#include <QNetworkAccessManager>
#include <QLoggingCategory>
#include "models/candle.h"

class QNetworkReply;

Q_DECLARE_LOGGING_CATEGORY(lcMarket)

/**
 * MarketDataProvider: provides synthetic or live market feeds.
 *
 * Supports:
 *  - Synthetic random candles
 *  - Binance live crypto feed
 *  - Yahoo Finance REST-based stock feed
 */
class MarketDataProvider : public QObject {
    Q_OBJECT
public:
    enum class FeedMode { Synthetic, Binance, Stocks };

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
    // ---- Stocks feed (Yahoo Finance REST) ----
    void startYahooFeed(const QString &symbol,
                        const QString &interval);
    void fetchYahooHistory(const QString &symbol,
                           const QString &interval,
                           int limit);
    void fetchYahooIncremental(const QString &symbol,
                               const QString &interval,
                               int bars);
    void processYahooResponse(QNetworkReply *reply,
                              const QString &symbol,
                              int limit,
                              bool forceEmit);
    QTimer m_stockTimer;
    bool m_stockActive = false;
    qint64 m_lastStockTimestamp = 0;
    bool m_connected = false;
    int m_requestedHistory = 0;
    QString m_activeSymbol;
    QString m_activeInterval;

    FeedMode m_currentMode = FeedMode::Synthetic;
};

#include "backtestreportexporter.h"

#include <QDate>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStringConverter>
#include <QTextStream>
#include <QTimeZone>

#include "backtestmanager.h"

namespace {

QString toIsoUtc(const QDateTime &dt)
{
    if (!dt.isValid())
        return {};
    return dt.toUTC().toString(Qt::ISODateWithMs);
}

QString toIsoDate(const QDate &date)
{
    if (!date.isValid())
        return {};
    return date.toString(Qt::ISODate);
}

QString feedModeLabel(const BacktestConfig &config)
{
    if (!config.ohlcCsvPath.trimmed().isEmpty())
        return QStringLiteral("CSV");

    switch (config.feedMode) {
    case MarketDataProvider::FeedMode::Binance:
        return QStringLiteral("Binance");
    case MarketDataProvider::FeedMode::Stocks:
        return QStringLiteral("Stocks");
    case MarketDataProvider::FeedMode::Synthetic:
    default:
        return QStringLiteral("Synthetic");
    }
}

QString strategyLabel(BacktestStrategy strategy)
{
    switch (strategy) {
    case BacktestStrategy::MovingAverage:
        return QStringLiteral("MovingAverage");
    case BacktestStrategy::PassiveHold:
    default:
        return QStringLiteral("PassiveHold");
    }
}

QString csvEscape(const QString &field)
{
    QString escaped = field;
    const bool needsQuotes = escaped.contains(QLatin1Char(','))
                             || escaped.contains(QLatin1Char('"'))
                             || escaped.contains(QLatin1Char('\n'))
                             || escaped.contains(QLatin1Char('\r'));
    escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return needsQuotes ? QStringLiteral("\"") + escaped + QStringLiteral("\"") : escaped;
}

QString numberToCsv(double value)
{
    return QString::number(value, 'g', 15);
}

} // namespace

BacktestReportExporter::ExportResult BacktestReportExporter::exportJson(const BacktestResult &result,
                                                                        const QString &filePath) const
{
    ExportResult out;
    if (filePath.trimmed().isEmpty()) {
        out.error = QStringLiteral("Missing file path");
        return out;
    }

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        out.error = QStringLiteral("Unable to open file: %1").arg(filePath);
        return out;
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("generatedAt"), toIsoUtc(QDateTime::currentDateTimeUtc()));

    const BacktestConfig &cfg = result.config;

    QJsonObject config;
    config.insert(QStringLiteral("symbol"), cfg.symbol);
    config.insert(QStringLiteral("dataSource"), feedModeLabel(cfg));
    config.insert(QStringLiteral("interval"), cfg.interval);
    config.insert(QStringLiteral("ohlcCsvPath"), cfg.ohlcCsvPath);
    config.insert(QStringLiteral("startDate"), toIsoDate(cfg.startDate));
    config.insert(QStringLiteral("endDate"), toIsoDate(cfg.endDate));
    config.insert(QStringLiteral("initialCapital"), cfg.initialCapital);
    config.insert(QStringLiteral("riskPerTradePct"), cfg.riskPerTradePct);
    config.insert(QStringLiteral("strategy"), strategyLabel(cfg.strategy));
    config.insert(QStringLiteral("fastPeriod"), cfg.fastPeriod);
    config.insert(QStringLiteral("slowPeriod"), cfg.slowPeriod);
    root.insert(QStringLiteral("config"), config);

    QJsonObject metrics;
    metrics.insert(QStringLiteral("initialCapital"), result.initialCapital);
    metrics.insert(QStringLiteral("finalEquity"), result.finalEquity);
    metrics.insert(QStringLiteral("netPnl"), result.netPnl);
    metrics.insert(QStringLiteral("maxDrawdown"), result.maxDrawdown);
    metrics.insert(QStringLiteral("winRate"), result.winRate);
    metrics.insert(QStringLiteral("tradeCount"), result.tradeCount);
    root.insert(QStringLiteral("metrics"), metrics);

    QJsonObject snapshot;
    snapshot.insert(QStringLiteral("accountBalance"), result.finalSnapshot.accountBalance);
    snapshot.insert(QStringLiteral("equity"), result.finalSnapshot.equity);
    snapshot.insert(QStringLiteral("realizedPnL"), result.finalSnapshot.realizedPnL);
    snapshot.insert(QStringLiteral("unrealizedPnL"), result.finalSnapshot.unrealizedPnL);
    snapshot.insert(QStringLiteral("accountMargin"), result.finalSnapshot.accountMargin);
    snapshot.insert(QStringLiteral("orderMargin"), result.finalSnapshot.orderMargin);
    snapshot.insert(QStringLiteral("availableFunds"), result.finalSnapshot.availableFunds);
    root.insert(QStringLiteral("finalSnapshot"), snapshot);

    QJsonArray trades;
    for (const CompletedTrade &trade : result.trades) {
        QJsonObject obj;
        obj.insert(QStringLiteral("symbol"), trade.symbol);
        obj.insert(QStringLiteral("direction"), trade.direction);
        obj.insert(QStringLiteral("entryTime"), toIsoUtc(trade.entryTime));
        obj.insert(QStringLiteral("exitTime"), toIsoUtc(trade.exitTime));
        obj.insert(QStringLiteral("quantity"), trade.quantity);
        obj.insert(QStringLiteral("entryPrice"), trade.entryPrice);
        obj.insert(QStringLiteral("exitPrice"), trade.exitPrice);
        obj.insert(QStringLiteral("pnl"), trade.pnl);
        trades.append(obj);
    }
    root.insert(QStringLiteral("trades"), trades);

    const QJsonDocument doc(root);
    const QByteArray json = doc.toJson(QJsonDocument::Indented);
    if (file.write(json) < 0) {
        out.error = QStringLiteral("Write failed");
        return out;
    }

    if (!file.commit()) {
        out.error = QStringLiteral("Unable to save file: %1").arg(filePath);
        return out;
    }

    out.ok = true;
    out.writtenPath = QFileInfo(filePath).absoluteFilePath();
    return out;
}

BacktestReportExporter::ExportResult BacktestReportExporter::exportCsv(const BacktestResult &result,
                                                                       const QString &filePath) const
{
    ExportResult out;
    if (filePath.trimmed().isEmpty()) {
        out.error = QStringLiteral("Missing file path");
        return out;
    }

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        out.error = QStringLiteral("Unable to open file: %1").arg(filePath);
        return out;
    }

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);

    const BacktestConfig &cfg = result.config;

    stream << "# PaperTrader Backtest Report v1\n";
    stream << "# generated_at=" << toIsoUtc(QDateTime::currentDateTimeUtc()) << "\n";
    stream << "# symbol=" << cfg.symbol.trimmed().toUpper() << "\n";
    stream << "# data_source=" << feedModeLabel(cfg) << "\n";
    stream << "# interval=" << cfg.interval << "\n";
    if (!cfg.ohlcCsvPath.trimmed().isEmpty())
        stream << "# ohlc_csv_path=" << cfg.ohlcCsvPath << "\n";
    if (cfg.startDate.isValid())
        stream << "# start_date=" << toIsoDate(cfg.startDate) << "\n";
    if (cfg.endDate.isValid())
        stream << "# end_date=" << toIsoDate(cfg.endDate) << "\n";
    stream << "# strategy=" << strategyLabel(cfg.strategy) << "\n";
    stream << "# fast_period=" << cfg.fastPeriod << "\n";
    stream << "# slow_period=" << cfg.slowPeriod << "\n";
    stream << "# initial_capital=" << numberToCsv(result.initialCapital) << "\n";
    stream << "# final_equity=" << numberToCsv(result.finalEquity) << "\n";
    stream << "# net_pnl=" << numberToCsv(result.netPnl) << "\n";
    stream << "# max_drawdown=" << numberToCsv(result.maxDrawdown) << "\n";
    stream << "# win_rate=" << numberToCsv(result.winRate) << "\n";
    stream << "# trade_count=" << result.tradeCount << "\n";

    stream << "symbol,direction,entry_time,exit_time,quantity,entry_price,exit_price,pnl\n";
    for (const CompletedTrade &trade : result.trades) {
        stream << csvEscape(trade.symbol) << ','
               << csvEscape(trade.direction) << ','
               << csvEscape(toIsoUtc(trade.entryTime)) << ','
               << csvEscape(toIsoUtc(trade.exitTime)) << ','
               << numberToCsv(trade.quantity) << ','
               << numberToCsv(trade.entryPrice) << ','
               << numberToCsv(trade.exitPrice) << ','
               << numberToCsv(trade.pnl) << '\n';
    }

    if (stream.status() != QTextStream::Ok) {
        out.error = QStringLiteral("Write failed");
        return out;
    }

    if (!file.commit()) {
        out.error = QStringLiteral("Unable to save file: %1").arg(filePath);
        return out;
    }

    out.ok = true;
    out.writtenPath = QFileInfo(filePath).absoluteFilePath();
    return out;
}

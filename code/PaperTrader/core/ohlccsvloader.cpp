#include "ohlccsvloader.h"

#include <QFile>
#include <QStringConverter>
#include <QTextStream>
#include <QTimeZone>
#include <algorithm>
#include <utility>

namespace {

bool looksLikeHeader(const QStringList &fields)
{
    if (fields.isEmpty())
        return false;
    const QString first = fields.first().trimmed().toLower();
    return first.contains(QStringLiteral("time")) || first.contains(QStringLiteral("date"));
}

bool parseTimestamp(const QString &text, QDateTime &out)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;

    bool numericOk = false;
    const qint64 numeric = trimmed.toLongLong(&numericOk);
    if (numericOk) {
        // Heuristic: treat 13-digit values as milliseconds, 10-digit as seconds.
        if (numeric >= 1000000000000LL) {
            out = QDateTime::fromMSecsSinceEpoch(numeric, Qt::UTC);
        } else {
            out = QDateTime::fromSecsSinceEpoch(numeric, Qt::UTC);
        }
        return out.isValid();
    }

    // ISO 8601 (preferred in sample files).
    out = QDateTime::fromString(trimmed, Qt::ISODateWithMs);
    if (!out.isValid())
        out = QDateTime::fromString(trimmed, Qt::ISODate);
    if (out.isValid())
        out = out.toUTC();

    // Common fallback: "YYYY-MM-DD HH:MM:SS"
    if (!out.isValid()) {
        out = QDateTime::fromString(trimmed, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        if (out.isValid())
            out.setTimeZone(QTimeZone::utc());
    }

    return out.isValid();
}

bool parseDouble(const QString &text, double &out)
{
    bool ok = false;
    out = text.trimmed().toDouble(&ok);
    return ok;
}

} // namespace

OhlcCsvLoader::Result OhlcCsvLoader::load(const QString &filePath,
                                         const QString &symbol,
                                         const QDate &startDate,
                                         const QDate &endDate) const
{
    Result result;

    const QString normalizedSymbol = symbol.trimmed().toUpper();
    if (normalizedSymbol.isEmpty()) {
        result.error = QStringLiteral("Missing symbol");
        return result;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        result.error = QStringLiteral("Unable to open file: %1").arg(filePath);
        return result;
    }

    const bool filterByDate = startDate.isValid() && endDate.isValid() && endDate >= startDate;
    const QDateTime filterStart = filterByDate
                                      ? QDateTime(startDate, QTime(0, 0), QTimeZone::utc())
                                      : QDateTime();
    const QDateTime filterEnd = filterByDate
                                    ? QDateTime(endDate, QTime(23, 59, 59), QTimeZone::utc())
                                    : QDateTime();

    QTextStream in(&file);
    in.setEncoding(QStringConverter::Utf8);

    bool firstNonEmpty = true;
    while (!in.atEnd()) {
        const QString line = in.readLine();
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')))
            continue;

        QStringList fields = trimmed.split(QLatin1Char(','), Qt::KeepEmptyParts);
        if (fields.size() < 5) {
            ++result.skippedRows;
            continue;
        }

        if (firstNonEmpty && looksLikeHeader(fields)) {
            firstNonEmpty = false;
            continue;
        }
        firstNonEmpty = false;

        QDateTime timestamp;
        if (!parseTimestamp(fields.at(0), timestamp)) {
            ++result.skippedRows;
            continue;
        }

        double open = 0.0;
        double high = 0.0;
        double low = 0.0;
        double close = 0.0;
        double volume = 0.0;
        if (!parseDouble(fields.at(1), open)
            || !parseDouble(fields.at(2), high)
            || !parseDouble(fields.at(3), low)
            || !parseDouble(fields.at(4), close)) {
            ++result.skippedRows;
            continue;
        }

        if (fields.size() >= 6)
            parseDouble(fields.at(5), volume);

        if (open <= 0.0 || close <= 0.0) {
            ++result.skippedRows;
            continue;
        }

        const double maxOc = std::max(open, close);
        const double minOc = std::min(open, close);
        if (high <= 0.0)
            high = maxOc;
        if (low <= 0.0)
            low = minOc;
        if (high < maxOc)
            high = maxOc;
        if (low > minOc)
            low = minOc;
        if (low > high)
            std::swap(low, high);
        if (volume < 0.0)
            volume = 0.0;

        if (filterByDate) {
            if (timestamp < filterStart || timestamp > filterEnd) {
                ++result.skippedRows;
                continue;
            }
        }

        Candle candle;
        candle.symbol = normalizedSymbol;
        candle.timestamp = timestamp;
        candle.open = open;
        candle.high = high;
        candle.low = low;
        candle.close = close;
        candle.volume = volume;
        result.candles.append(candle);
        ++result.parsedRows;
    }

    if (result.candles.isEmpty()) {
        if (result.error.isEmpty())
            result.error = QStringLiteral("No candles parsed from file");
        return result;
    }

    std::sort(result.candles.begin(), result.candles.end(), [](const Candle &a, const Candle &b) {
        return a.timestamp < b.timestamp;
    });

    // De-duplicate identical timestamps (keep the first).
    QVector<Candle> deduped;
    deduped.reserve(result.candles.size());
    QDateTime last;
    for (const Candle &c : std::as_const(result.candles)) {
        if (last.isValid() && c.timestamp == last) {
            continue;
        }
        deduped.append(c);
        last = c.timestamp;
    }
    result.candles = std::move(deduped);

    return result;
}

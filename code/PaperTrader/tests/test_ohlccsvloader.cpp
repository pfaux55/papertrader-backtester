#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

#include "core/ohlccsvloader.h"

namespace {

QString writeFile(const QString &dir, const QString &name, const QByteArray &contents)
{
    const QString path = dir + QLatin1Char('/') + name;
    QFile f(path);
    EXPECT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Text));
    f.write(contents);
    f.close();
    return path;
}

} // namespace

TEST(OhlcCsvLoader, ParsesHeaderAndRows)
{
    // Arrange
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    const QByteArray csv =
        "timestamp,open,high,low,close,volume\n"
        "2024-01-01T00:00:00Z,100,101,99,100.5,123\n"
        "2024-01-01T00:01:00Z,100.5,102,100,101,200\n";

    const QString path = writeFile(dir.path(), "sample.csv", csv);

    OhlcCsvLoader loader;

    // Act
    const auto result = loader.load(path, "BTCUSDT");

    // Assert
    ASSERT_TRUE(result.error.isEmpty());
    ASSERT_EQ(result.candles.size(), 2);
    EXPECT_EQ(result.candles.at(0).symbol, QStringLiteral("BTCUSDT"));
    EXPECT_EQ(result.candles.at(0).timestamp.toUTC().toString(Qt::ISODate),
              QStringLiteral("2024-01-01T00:00:00Z"));
    EXPECT_NEAR(result.candles.at(0).open, 100.0, 1e-9);
    EXPECT_NEAR(result.candles.at(0).high, 101.0, 1e-9);
    EXPECT_NEAR(result.candles.at(0).low, 99.0, 1e-9);
    EXPECT_NEAR(result.candles.at(0).close, 100.5, 1e-9);
}

TEST(OhlcCsvLoader, FiltersByDateRangeWhenProvided)
{
    // Arrange
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    const QByteArray csv =
        "timestamp,open,high,low,close,volume\n"
        "2023-12-31T23:59:00Z,100,101,99,100,1\n"
        "2024-01-01T00:00:00Z,100,101,99,100,1\n"
        "2024-01-02T00:00:00Z,100,101,99,100,1\n";

    const QString path = writeFile(dir.path(), "sample.csv", csv);

    OhlcCsvLoader loader;

    // Act: only keep Jan 1st, 2024
    const auto result = loader.load(path,
                                    "AAPL",
                                    QDate(2024, 1, 1),
                                    QDate(2024, 1, 1));

    // Assert
    ASSERT_TRUE(result.error.isEmpty());
    ASSERT_EQ(result.candles.size(), 1);
    EXPECT_EQ(result.candles.at(0).timestamp.toUTC().toString(Qt::ISODate),
              QStringLiteral("2024-01-01T00:00:00Z"));
}

TEST(OhlcCsvLoader, SkipsInvalidRowsAndDeduplicatesTimestamps)
{
    // Arrange
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    const QByteArray csv =
        "timestamp,open,high,low,close,volume\n"
        "2024-01-01T00:00:00Z,100,101,99,100,1\n"
        "2024-01-01T00:00:00Z,100,101,99,100,1\n" // duplicate timestamp
        "2024-01-01T00:01:00Z,not-a-number,101,99,100,1\n"; // invalid

    const QString path = writeFile(dir.path(), "sample.csv", csv);

    OhlcCsvLoader loader;

    // Act
    const auto result = loader.load(path, "ETHUSDT");

    // Assert
    ASSERT_TRUE(result.error.isEmpty());
    ASSERT_EQ(result.candles.size(), 1);
    EXPECT_EQ(result.parsedRows, 2);   // two valid rows parsed before de-duplication
    EXPECT_GE(result.skippedRows, 1);  // invalid row skipped
}


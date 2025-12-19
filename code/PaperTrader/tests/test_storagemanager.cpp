#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>
#include <memory>

#include "core/storagemanager.h"

namespace {

QString watchlistPath(const StorageManager &storage)
{
    return storage.storageRoot() + QStringLiteral("/watchlist.json");
}

QString settingsPath(const StorageManager &storage)
{
    return storage.storageRoot() + QStringLiteral("/settings.json");
}

QString ordersPath(const StorageManager &storage)
{
    return storage.storageRoot() + QStringLiteral("/orders.json");
}

QString portfolioPath(const StorageManager &storage)
{
    return storage.storageRoot() + QStringLiteral("/portfolio.json");
}

} // namespace

class StorageManagerPersistenceTest : public ::testing::Test {
protected:
    static std::unique_ptr<QTemporaryDir> s_tempDir;
    static StorageManager *s_storage;

    static void SetUpTestSuite()
    {
        s_tempDir = std::make_unique<QTemporaryDir>();
        ASSERT_TRUE(s_tempDir->isValid());

        // Initialize the singleton once for the entire test suite.
        s_storage = StorageManager::getInstance(s_tempDir->path());
        ASSERT_NE(s_storage, nullptr);
    }

    void SetUp() override
    {
        // Ensure tests are isolated even though StorageManager is a singleton.
        QFile::remove(watchlistPath(*s_storage));
        QFile::remove(settingsPath(*s_storage));
        QFile::remove(ordersPath(*s_storage));
        QFile::remove(portfolioPath(*s_storage));
    }
};

std::unique_ptr<QTemporaryDir> StorageManagerPersistenceTest::s_tempDir;
StorageManager *StorageManagerPersistenceTest::s_storage = nullptr;

TEST_F(StorageManagerPersistenceTest, MissingFilesReturnEmpty)
{
    // Act + Assert
    EXPECT_TRUE(s_storage->loadWatchlist().isEmpty());
    EXPECT_TRUE(s_storage->loadSettings().isEmpty());
    EXPECT_TRUE(s_storage->loadOrders().isEmpty());

    StorageManager::PortfolioData portfolio;
    EXPECT_FALSE(s_storage->loadPortfolio(portfolio));
    EXPECT_TRUE(portfolio.positions.isEmpty());
}

TEST_F(StorageManagerPersistenceTest, WatchlistRoundTrip)
{
    const QStringList symbols{QStringLiteral("AAPL"), QStringLiteral("MSFT")};

    // Act
    ASSERT_TRUE(s_storage->saveWatchlist(symbols));
    const QStringList loaded = s_storage->loadWatchlist();

    // Assert
    EXPECT_EQ(loaded, symbols);
}

TEST_F(StorageManagerPersistenceTest, CorruptedWatchlistReturnsEmpty)
{
    QFile f(watchlistPath(*s_storage));
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("not-json");
    f.close();

    // Act
    const QStringList loaded = s_storage->loadWatchlist();

    // Assert
    EXPECT_TRUE(loaded.isEmpty());
}

TEST_F(StorageManagerPersistenceTest, SettingsRoundTrip)
{
    QJsonObject settings;
    settings.insert(QStringLiteral("theme"), QStringLiteral("dark"));
    settings.insert(QStringLiteral("depth"), 250);

    // Act
    ASSERT_TRUE(s_storage->saveSettings(settings));
    const QJsonObject loaded = s_storage->loadSettings();

    // Assert
    EXPECT_EQ(loaded.value(QStringLiteral("theme")).toString(), QStringLiteral("dark"));
    EXPECT_EQ(loaded.value(QStringLiteral("depth")).toInt(), 250);
}

TEST_F(StorageManagerPersistenceTest, CorruptedSettingsReturnsEmptyObject)
{
    QFile f(settingsPath(*s_storage));
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("{broken json");
    f.close();

    // Act
    const QJsonObject loaded = s_storage->loadSettings();

    // Assert
    EXPECT_TRUE(loaded.isEmpty());
}

TEST_F(StorageManagerPersistenceTest, OrdersRoundTrip)
{
    // Arrange
    Order first;
    first.id = 1;
    first.symbol = QStringLiteral("AAPL");
    first.type = QStringLiteral("Limit");
    first.side = QStringLiteral("BUY");
    first.status = QStringLiteral("Open");
    first.price = 150.25;
    first.quantity = 10.0;
    first.requestedQuantity = 10.0;
    first.timestamp = QDateTime::fromSecsSinceEpoch(1700000000, Qt::UTC);

    Order second;
    second.id = 2;
    second.symbol = QStringLiteral("MSFT");
    second.type = QStringLiteral("Market");
    second.side = QStringLiteral("SELL");
    second.status = QStringLiteral("Filled");
    second.price = 0.0;
    second.quantity = 0.0;
    second.requestedQuantity = 5.0;
    second.filledPrice = 325.75;
    second.filledQuantity = 5.0;
    second.fee = 1.23;
    second.timestamp = QDateTime::fromSecsSinceEpoch(1700000100, Qt::UTC);

    const QList<Order> orders{first, second};

    // Act
    ASSERT_TRUE(s_storage->saveOrders(orders));
    const QList<Order> loaded = s_storage->loadOrders();

    // Assert
    ASSERT_EQ(loaded.size(), orders.size());
    EXPECT_EQ(loaded.at(0).id, 1);
    EXPECT_EQ(loaded.at(0).symbol, QStringLiteral("AAPL"));
    EXPECT_EQ(loaded.at(0).type, QStringLiteral("Limit"));
    EXPECT_EQ(loaded.at(0).side, QStringLiteral("BUY"));
    EXPECT_EQ(loaded.at(0).status, QStringLiteral("Open"));
    EXPECT_DOUBLE_EQ(loaded.at(0).price, 150.25);
    EXPECT_DOUBLE_EQ(loaded.at(0).quantity, 10.0);
    EXPECT_DOUBLE_EQ(loaded.at(0).requestedQuantity, 10.0);
    EXPECT_EQ(loaded.at(0).timestamp.toMSecsSinceEpoch(), first.timestamp.toMSecsSinceEpoch());

    EXPECT_EQ(loaded.at(1).id, 2);
    EXPECT_EQ(loaded.at(1).symbol, QStringLiteral("MSFT"));
    EXPECT_EQ(loaded.at(1).type, QStringLiteral("Market"));
    EXPECT_EQ(loaded.at(1).side, QStringLiteral("SELL"));
    EXPECT_EQ(loaded.at(1).status, QStringLiteral("Filled"));
    EXPECT_DOUBLE_EQ(loaded.at(1).requestedQuantity, 5.0);
    EXPECT_DOUBLE_EQ(loaded.at(1).filledPrice, 325.75);
    EXPECT_DOUBLE_EQ(loaded.at(1).filledQuantity, 5.0);
    EXPECT_DOUBLE_EQ(loaded.at(1).fee, 1.23);
    EXPECT_EQ(loaded.at(1).timestamp.toMSecsSinceEpoch(), second.timestamp.toMSecsSinceEpoch());
}

TEST_F(StorageManagerPersistenceTest, CorruptedOrdersReturnsEmpty)
{
    QFile f(ordersPath(*s_storage));
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("{broken json");
    f.close();

    // Act
    const QList<Order> loaded = s_storage->loadOrders();

    // Assert
    EXPECT_TRUE(loaded.isEmpty());
}

TEST_F(StorageManagerPersistenceTest, PortfolioRoundTrip)
{
    // Arrange
    StorageManager::PortfolioData portfolio;
    portfolio.cash = 12345.67;
    portfolio.realizedPnL = -12.34;

    Position aapl;
    aapl.symbol = QStringLiteral("AAPL");
    aapl.qty = 10.0;
    aapl.avgPx = 150.0;
    aapl.lastPrice = 155.0;
    aapl.realizedPnL = 1.0;
    aapl.shortCollateral = 0.0;

    Position tsla;
    tsla.symbol = QStringLiteral("tsla"); // ensure symbol normalization in load/restore paths
    tsla.qty = -2.0;
    tsla.avgPx = 200.0;
    tsla.lastPrice = 190.0;
    tsla.shortCollateral = 400.0;

    portfolio.positions = QList<Position>{aapl, tsla};

    // Act
    ASSERT_TRUE(s_storage->savePortfolio(portfolio));

    StorageManager::PortfolioData loaded;
    ASSERT_TRUE(s_storage->loadPortfolio(loaded));

    // Assert
    EXPECT_DOUBLE_EQ(loaded.cash, 12345.67);
    EXPECT_DOUBLE_EQ(loaded.realizedPnL, -12.34);
    ASSERT_EQ(loaded.positions.size(), 2);

    EXPECT_EQ(loaded.positions.at(0).symbol, QStringLiteral("AAPL"));
    EXPECT_NEAR(loaded.positions.at(0).qty, 10.0, 1e-9);

    EXPECT_EQ(loaded.positions.at(1).symbol, QStringLiteral("TSLA"));
    EXPECT_NEAR(loaded.positions.at(1).qty, -2.0, 1e-9);
}

TEST_F(StorageManagerPersistenceTest, CorruptedPortfolioReturnsFalseAndLeavesOutputDefault)
{
    QFile f(portfolioPath(*s_storage));
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("not-json");
    f.close();

    // Act
    StorageManager::PortfolioData loaded;
    const bool ok = s_storage->loadPortfolio(loaded);

    // Assert
    EXPECT_FALSE(ok);
    EXPECT_TRUE(loaded.positions.isEmpty());
}

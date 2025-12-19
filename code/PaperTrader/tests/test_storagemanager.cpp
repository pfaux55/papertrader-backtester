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
    }
};

std::unique_ptr<QTemporaryDir> StorageManagerPersistenceTest::s_tempDir;
StorageManager *StorageManagerPersistenceTest::s_storage = nullptr;

TEST_F(StorageManagerPersistenceTest, MissingFilesReturnEmpty)
{
    // Act + Assert
    EXPECT_TRUE(s_storage->loadWatchlist().isEmpty());
    EXPECT_TRUE(s_storage->loadSettings().isEmpty());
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

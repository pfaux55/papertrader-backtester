#pragma once
#include <QObject>
#include <QStringList>
#include <QJsonObject>
#include <QList>

#include "models/order.h"
#include "models/position.h"

class StorageManager : public QObject {
    Q_OBJECT
public:
    // Singleton Pattern (Lecture 8): global access point + enforced single instance.
    static StorageManager *getInstance();
    // Test hook: allows unit tests to force the storage root (still single-instance).
    static StorageManager *getInstance(const QString &storageRoot);

    StorageManager(const StorageManager &) = delete;
    StorageManager &operator=(const StorageManager &) = delete;

    QStringList loadWatchlist() const;
    bool saveWatchlist(const QStringList &symbols);

    QJsonObject loadSettings() const;
    bool saveSettings(const QJsonObject &settings);

    struct PortfolioData {
        double cash = 0.0;
        double realizedPnL = 0.0;
        QList<Position> positions;
    };

    bool loadPortfolio(PortfolioData &out) const;
    bool savePortfolio(const PortfolioData &data);

    QList<Order> loadOrders() const;
    bool saveOrders(const QList<Order> &orders);

    QString storageRoot() const { return m_storageRoot; }

private:
    explicit StorageManager(QObject *parent = nullptr);
    explicit StorageManager(const QString &storageRoot, QObject *parent = nullptr);

    QString ensureStorageDir() const;
    QString filePath(const QString &name) const;

    QString m_storageRoot;
    static StorageManager *s_instance;
};

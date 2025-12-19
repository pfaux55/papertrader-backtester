#pragma once
#include <QObject>
#include <QStringList>
#include <QJsonObject>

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

    QString storageRoot() const { return m_storageRoot; }

private:
    explicit StorageManager(QObject *parent = nullptr);
    explicit StorageManager(const QString &storageRoot, QObject *parent = nullptr);

    QString ensureStorageDir() const;
    QString filePath(const QString &name) const;

    QString m_storageRoot;
    static StorageManager *s_instance;
};

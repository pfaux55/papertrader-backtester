#include "storagemanager.h"

#include <algorithm>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QStandardPaths>

static const char *kWatchlistFile = "watchlist.json";
static const char *kSettingsFile  = "settings.json";
static const char *kOrdersFile    = "orders.json";
static const char *kPortfolioFile = "portfolio.json";

namespace {

QJsonObject orderToJson(const Order &order)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), order.id);
    obj.insert(QStringLiteral("symbol"), order.symbol);
    obj.insert(QStringLiteral("price"), order.price);
    obj.insert(QStringLiteral("quantity"), order.quantity);
    obj.insert(QStringLiteral("requestedQuantity"), order.requestedQuantity);
    obj.insert(QStringLiteral("side"), order.side);
    obj.insert(QStringLiteral("type"), order.type);
    obj.insert(QStringLiteral("status"), order.status);

    if (order.timestamp.isValid()) {
        obj.insert(QStringLiteral("timestampMs"),
                   static_cast<double>(order.timestamp.toMSecsSinceEpoch()));
    }

    obj.insert(QStringLiteral("filledPrice"), order.filledPrice);
    obj.insert(QStringLiteral("filledQuantity"), order.filledQuantity);
    obj.insert(QStringLiteral("fee"), order.fee);
    obj.insert(QStringLiteral("errorCode"), order.errorCode);
    return obj;
}

Order orderFromJson(const QJsonObject &obj, bool *ok)
{
    Order order;
    order.id = obj.value(QStringLiteral("id")).toInt(0);
    if (order.id <= 0) {
        if (ok)
            *ok = false;
        return order;
    }

    order.symbol = obj.value(QStringLiteral("symbol")).toString();
    order.price = obj.value(QStringLiteral("price")).toDouble(0.0);
    order.quantity = obj.value(QStringLiteral("quantity")).toDouble(0.0);
    order.requestedQuantity = obj.value(QStringLiteral("requestedQuantity")).toDouble(order.quantity);
    order.side = obj.value(QStringLiteral("side")).toString();
    order.type = obj.value(QStringLiteral("type")).toString();
    order.status = obj.value(QStringLiteral("status")).toString();

    const double ts = obj.value(QStringLiteral("timestampMs")).toDouble(0.0);
    if (ts > 0.0) {
        order.timestamp = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(ts), Qt::UTC);
    }

    order.filledPrice = obj.value(QStringLiteral("filledPrice")).toDouble(0.0);
    order.filledQuantity = obj.value(QStringLiteral("filledQuantity")).toDouble(0.0);
    order.fee = obj.value(QStringLiteral("fee")).toDouble(0.0);
    order.errorCode = obj.value(QStringLiteral("errorCode")).toString();

    if (ok)
        *ok = true;
    return order;
}

} // namespace

StorageManager *StorageManager::s_instance = nullptr;

StorageManager *StorageManager::getInstance()
{
    if (s_instance == nullptr) {
        s_instance = new StorageManager();
    }
    return s_instance;
}

StorageManager *StorageManager::getInstance(const QString &storageRoot)
{
    if (s_instance == nullptr) {
        s_instance = new StorageManager(storageRoot);
    }
    return s_instance;
}

StorageManager::StorageManager(QObject *parent)
    : StorageManager(QString{}, parent)
{
}

StorageManager::StorageManager(const QString &storageRoot, QObject *parent)
    : QObject(parent)
{
    if (!storageRoot.trimmed().isEmpty()) {
        // Allows unit tests to run against a deterministic temporary directory without
        // writing to the user's real AppData/Home locations.
        m_storageRoot = QDir::cleanPath(storageRoot);
        return;
    }

    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!base.isEmpty()) {
        m_storageRoot = base + "/PaperTrader";
    } else {
        m_storageRoot = QDir::homePath() + "/.papertrader";
    }
}

QString StorageManager::ensureStorageDir() const
{
    QDir dir(m_storageRoot);
    if (!dir.exists()) {
        dir.mkpath(".");
    }
    return dir.absolutePath();
}

QString StorageManager::filePath(const QString &name) const
{
    return ensureStorageDir() + QLatin1Char('/') + name;
}

QStringList StorageManager::loadWatchlist() const
{
    QFile f(filePath(kWatchlistFile));
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    QStringList result;
    if (doc.isArray()) {
        for (const QJsonValue &val : doc.array()) {
            if (val.isString()) {
                result.append(val.toString());
            }
        }
    }
    return result;
}

bool StorageManager::saveWatchlist(const QStringList &symbols)
{
    QFile f(filePath(kWatchlistFile));
    if (!f.open(QIODevice::WriteOnly)) {
        return false;
    }

    QJsonArray arr;
    for (const QString &sym : symbols) {
        arr.append(sym);
    }
    const QJsonDocument doc(arr);
    f.write(doc.toJson(QJsonDocument::Compact));
    return true;
}

QJsonObject StorageManager::loadSettings() const
{
    QFile f(filePath(kSettingsFile));
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (doc.isObject()) {
        return doc.object();
    }
    return {};
}

bool StorageManager::saveSettings(const QJsonObject &settings)
{
    QFile f(filePath(kSettingsFile));
    if (!f.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QJsonDocument doc(settings);
    f.write(doc.toJson(QJsonDocument::Compact));
    return true;
}

QList<Order> StorageManager::loadOrders() const
{
    QFile f(filePath(kOrdersFile));
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());

    QJsonArray arr;
    if (doc.isArray()) {
        arr = doc.array();
    } else if (doc.isObject()) {
        const QJsonValue ordersVal = doc.object().value(QStringLiteral("orders"));
        if (ordersVal.isArray())
            arr = ordersVal.toArray();
    } else {
        return {};
    }

    QList<Order> result;
    QSet<int> seenIds;
    result.reserve(arr.size());

    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;

        bool ok = false;
        Order order = orderFromJson(val.toObject(), &ok);
        if (!ok)
            continue;
        if (seenIds.contains(order.id))
            continue;
        seenIds.insert(order.id);
        result.append(order);
    }

    return result;
}

bool StorageManager::saveOrders(const QList<Order> &orders)
{
    QFile f(filePath(kOrdersFile));
    if (!f.open(QIODevice::WriteOnly)) {
        return false;
    }

    QJsonArray arr;
    for (const Order &order : orders) {
        arr.append(orderToJson(order));
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("orders"), arr);

    const QJsonDocument doc(root);
    const qint64 written = f.write(doc.toJson(QJsonDocument::Compact));
    return written >= 0;
}

namespace {

QJsonObject positionToJson(const Position &position)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("symbol"), position.symbol);
    obj.insert(QStringLiteral("qty"), position.qty);
    obj.insert(QStringLiteral("avgPx"), position.avgPx);
    obj.insert(QStringLiteral("realizedPnL"), position.realizedPnL);
    obj.insert(QStringLiteral("unrealizedPnL"), position.unrealizedPnL);
    obj.insert(QStringLiteral("lastPrice"), position.lastPrice);
    obj.insert(QStringLiteral("shortCollateral"), position.shortCollateral);
    return obj;
}

Position positionFromJson(const QJsonObject &obj, bool *ok)
{
    Position position;
    position.symbol = obj.value(QStringLiteral("symbol")).toString().trimmed().toUpper();
    if (position.symbol.isEmpty()) {
        if (ok)
            *ok = false;
        return position;
    }

    position.qty = obj.value(QStringLiteral("qty")).toDouble(0.0);
    position.avgPx = obj.value(QStringLiteral("avgPx")).toDouble(0.0);
    position.realizedPnL = obj.value(QStringLiteral("realizedPnL")).toDouble(0.0);
    position.unrealizedPnL = obj.value(QStringLiteral("unrealizedPnL")).toDouble(0.0);
    position.lastPrice = obj.value(QStringLiteral("lastPrice")).toDouble(0.0);
    position.shortCollateral = obj.value(QStringLiteral("shortCollateral")).toDouble(0.0);

    if (ok)
        *ok = true;
    return position;
}

} // namespace

bool StorageManager::loadPortfolio(PortfolioData &out) const
{
    out = PortfolioData{};

    QFile f(filePath(kPortfolioFile));
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) {
        return false;
    }

    const QJsonObject root = doc.object();
    if (!root.contains(QStringLiteral("cash"))) {
        return false;
    }

    out.cash = root.value(QStringLiteral("cash")).toDouble(0.0);
    out.realizedPnL = root.value(QStringLiteral("realizedPnL")).toDouble(0.0);

    const QJsonValue positionsVal = root.value(QStringLiteral("positions"));
    if (!positionsVal.isArray()) {
        return true;
    }

    const QJsonArray positionsArr = positionsVal.toArray();

    QSet<QString> seen;
    for (const QJsonValue &val : positionsArr) {
        if (!val.isObject())
            continue;

        bool ok = false;
        Position position = positionFromJson(val.toObject(), &ok);
        if (!ok)
            continue;
        if (seen.contains(position.symbol))
            continue;

        seen.insert(position.symbol);
        out.positions.append(position);
    }

    return true;
}

bool StorageManager::savePortfolio(const PortfolioData &data)
{
    QFile f(filePath(kPortfolioFile));
    if (!f.open(QIODevice::WriteOnly)) {
        return false;
    }

    QList<Position> positions = data.positions;
    std::sort(positions.begin(), positions.end(), [](const Position &a, const Position &b) {
        return QString::compare(a.symbol, b.symbol, Qt::CaseInsensitive) < 0;
    });

    QJsonArray positionsArr;
    for (const Position &position : positions) {
        positionsArr.append(positionToJson(position));
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("cash"), data.cash);
    root.insert(QStringLiteral("realizedPnL"), data.realizedPnL);
    root.insert(QStringLiteral("positions"), positionsArr);

    const QJsonDocument doc(root);
    const qint64 written = f.write(doc.toJson(QJsonDocument::Compact));
    return written >= 0;
}

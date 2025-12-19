#include "ordermanager.h"

#include <QDateTime>
#include <algorithm>

#include "orderfactory.h"
#include "portfoliomanager.h"

OrderManager::OrderManager(QObject *parent)
    : QObject(parent) {}

namespace {

const OrderFactory &factoryFor(OrderManager::OrderType type)
{
    static const MarketOrderFactory marketFactory;
    static const LimitOrderFactory limitFactory;
    static const StopOrderFactory stopFactory;

    switch (type) {
    case OrderManager::OrderType::Market:
        return marketFactory;
    case OrderManager::OrderType::Limit:
        return limitFactory;
    case OrderManager::OrderType::Stop:
        return stopFactory;
    }

    // Defensive fallback (should never happen): return a valid factory.
    return marketFactory;
}

} // namespace

QString OrderManager::normaliseSymbol(const QString &symbol) const
{
    return symbol.trimmed().toUpper();
}

Order OrderManager::createOrder(OrderType type,
                                const QString &symbol,
                                const QString &side,
                                double quantity,
                                double price)
{
    const int id = m_nextId++;
    return factoryFor(type).createOrder(id,
                                       normaliseSymbol(symbol),
                                       side.trimmed().toUpper(),
                                       quantity,
                                       price,
                                       QDateTime::currentDateTimeUtc());
}

OrderManager::OrderPlacementResult OrderManager::placeOrder(OrderType type,
                                                            const QString &symbol,
                                                            const QString &side,
                                                            double quantity,
                                                            double price)
{
    OrderPlacementResult result;
    result.rejectedQuantity = quantity;

    const QString key = normaliseSymbol(symbol);
    if (key.isEmpty()) {
        result.errorCode = QStringLiteral("ERR_INVALID_SYMBOL");
        emit orderRejected(symbol, result.errorCode, quantity);
        return result;
    }

    if (quantity <= 0.0) {
        result.errorCode = QStringLiteral("ERR_INVALID_QTY");
        emit orderRejected(key, result.errorCode, quantity);
        return result;
    }

    const bool isMarket = type == OrderType::Market;
    const bool requiresPrice = !isMarket;
    if (requiresPrice && price <= 0.0) {
        result.errorCode = QStringLiteral("ERR_INVALID_PRICE");
        emit orderRejected(key, result.errorCode, quantity);
        return result;
    }

    PortfolioManager::OrderValidationResult validation;

    if (m_portfolio) {
        validation = m_portfolio->validateOrder(isMarket, key, side, quantity, price);
        if (!validation.accepted) {
            result.errorCode = validation.errorCode;
            emit orderRejected(key, validation.errorCode, quantity);
            return result;
        }
    } else {
        validation.accepted = true;
        validation.acceptedQuantity = quantity;
        validation.effectivePrice = (isMarket && price <= 0.0)
                                        ? m_lastPrices.value(key, price)
                                        : price;
    }

    double effectivePrice = validation.effectivePrice;
    if (isMarket && effectivePrice <= 0.0) {
        effectivePrice = m_lastPrices.value(key, price);
    }
    if (!isMarket && effectivePrice <= 0.0)
        effectivePrice = price;

    Order order = createOrder(type, key, side, quantity, effectivePrice);
    order.quantity = validation.acceptedQuantity;
    order.errorCode = validation.errorCode;

    if (isMarket) {
        order.status = validation.partial
                           ? QStringLiteral("PartiallyFilled")
                           : QStringLiteral("Filled");
        order.filledPrice = effectivePrice;
        order.filledQuantity = validation.acceptedQuantity;
        order.fee = validation.fee;
    }

    m_orders.insert(order.id, order);
    emit orderPlaced(order);
    emit ordersChanged(m_orders.values());

    result.accepted = true;
    result.partial = validation.partial;
    result.order = order;
    result.errorCode = validation.errorCode;
    result.rejectedQuantity = std::max(0.0, quantity - validation.acceptedQuantity);

    if (order.status.compare(QStringLiteral("Filled"), Qt::CaseInsensitive) == 0
        || order.status.compare(QStringLiteral("PartiallyFilled"), Qt::CaseInsensitive) == 0) {
        emit orderFilled(order);
    }

    if (validation.partial && !validation.errorCode.isEmpty()) {
        emit orderRejected(key, validation.errorCode, result.rejectedQuantity);
    }

    if (type == OrderType::Stop) {
        const bool isBuy = order.side.compare(QStringLiteral("BUY"), Qt::CaseInsensitive) == 0;
        const bool isSell = order.side.compare(QStringLiteral("SELL"), Qt::CaseInsensitive) == 0;
        const double last = m_lastPrices.value(key, 0.0);
        const double stop = order.price;
        const bool triggered = (isBuy && last > 0.0 && last >= stop)
                               || (isSell && last > 0.0 && last <= stop);
        if (triggered && order.quantity > 0.0) {
            double fee = 0.0;
            if (m_portfolio) {
                fee = m_portfolio->estimateFee(stop, order.quantity);
            }
            applyFill(order.id, stop, order.quantity, fee);
        }
    }

    return result;
}

bool OrderManager::cancelOrder(int orderId)
{
    if (!m_orders.contains(orderId))
        return false;

    Order order = m_orders.value(orderId);
    if (order.status == QStringLiteral("Filled"))
        return false;

    order.status = QStringLiteral("Cancelled");
    m_orders.insert(orderId, order);
    emit orderCancelled(order);
    emit ordersChanged(m_orders.values());
    return true;
}

int OrderManager::cancelAllActiveOrders()
{
    int cancelled = 0;

    for (auto it = m_orders.begin(); it != m_orders.end(); ++it) {
        Order &order = it.value();

        const bool isFilled = order.status.compare(QStringLiteral("Filled"), Qt::CaseInsensitive) == 0;
        const bool isCancelled = order.status.compare(QStringLiteral("Cancelled"), Qt::CaseInsensitive) == 0;
        const bool isActive = !isFilled && !isCancelled && order.quantity > 0.0;
        if (!isActive)
            continue;

        order.status = QStringLiteral("Cancelled");
        ++cancelled;
    }

    if (cancelled > 0) {
        emit ordersChanged(m_orders.values());
    }

    return cancelled;
}

void OrderManager::applyFill(int orderId, double price, double quantity, double fee)
{
    if (!m_orders.contains(orderId) || quantity <= 0.0)
        return;

    Order stored = m_orders.value(orderId);
    if (stored.status == QStringLiteral("Cancelled")
        || stored.status == QStringLiteral("Filled")) {
        return;
    }

    const double remaining = std::max(0.0, stored.quantity);
    const double fillQty = std::min(quantity, remaining);
    if (fillQty <= 0.0)
        return;

    const double previouslyFilled = stored.filledQuantity;
    const double newTotalFilled = previouslyFilled + fillQty;

    double averageFill = price;
    if (previouslyFilled > 0.0 && stored.filledPrice > 0.0) {
        averageFill = ((stored.filledPrice * previouslyFilled) + (price * fillQty))
        / newTotalFilled;
    }

    stored.quantity = remaining - fillQty;
    if (stored.quantity <= 1e-9) {
        stored.quantity = 0.0;
        stored.status = QStringLiteral("Filled");
    } else {
        stored.status = QStringLiteral("PartiallyFilled");
    }

    stored.filledQuantity = newTotalFilled;
    stored.filledPrice = averageFill;
    stored.fee += fee;

    m_orders.insert(orderId, stored);
    emit ordersChanged(m_orders.values());

    Order fillEvent = stored;
    fillEvent.filledQuantity = fillQty;
    fillEvent.filledPrice = price;
    fillEvent.fee = fee;

    emit orderFilled(fillEvent);
}

void OrderManager::setLastPrice(const QString &symbol, double price)
{
    m_lastPrices.insert(normaliseSymbol(symbol), price);
}

void OrderManager::restoreOrders(const QList<Order> &orders)
{
    m_orders.clear();

    int maxId = 0;
    for (const Order &order : orders) {
        if (order.id <= 0)
            continue;
        if (m_orders.contains(order.id))
            continue;

        Order restored = order;
        restored.symbol = normaliseSymbol(restored.symbol);
        restored.side = restored.side.trimmed().toUpper();
        if (restored.status.trimmed().isEmpty())
            restored.status = QStringLiteral("Open");

        m_orders.insert(restored.id, restored);
        maxId = std::max(maxId, restored.id);
    }

    m_nextId = maxId > 0 ? maxId + 1 : 1;
    emit ordersChanged(m_orders.values());
}

void OrderManager::setPortfolioManager(PortfolioManager *manager)
{
    m_portfolio = manager;
}

void OrderManager::reset()
{
    m_nextId = 1;
    m_orders.clear();
    m_lastPrices.clear();
    emit ordersChanged(m_orders.values());
}

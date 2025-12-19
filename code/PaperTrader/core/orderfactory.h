#pragma once

#include <QDateTime>
#include <QString>

#include "models/order.h"

// Factory Method Pattern (Lecture 8):
// - Abstract creator: OrderFactory
// - Concrete creators: MarketOrderFactory, LimitOrderFactory, StopOrderFactory
// - Product: Order (DTO used throughout the app)

class OrderFactory {
public:
    virtual ~OrderFactory() = default;

    virtual Order createOrder(int id,
                              const QString &symbol,
                              const QString &side,
                              double requestedQuantity,
                              double price,
                              const QDateTime &timestamp) const = 0;
};

class MarketOrderFactory final : public OrderFactory {
public:
    Order createOrder(int id,
                      const QString &symbol,
                      const QString &side,
                      double requestedQuantity,
                      double price,
                      const QDateTime &timestamp) const override
    {
        Order order;
        order.id = id;
        order.symbol = symbol;
        order.quantity = requestedQuantity;
        order.requestedQuantity = requestedQuantity;
        order.side = side;
        order.type = QStringLiteral("Market");
        order.price = price;
        order.status = QStringLiteral("Open");
        order.timestamp = timestamp;
        return order;
    }
};

class LimitOrderFactory final : public OrderFactory {
public:
    Order createOrder(int id,
                      const QString &symbol,
                      const QString &side,
                      double requestedQuantity,
                      double price,
                      const QDateTime &timestamp) const override
    {
        Order order;
        order.id = id;
        order.symbol = symbol;
        order.quantity = requestedQuantity;
        order.requestedQuantity = requestedQuantity;
        order.side = side;
        order.type = QStringLiteral("Limit");
        order.price = price;
        order.status = QStringLiteral("Open");
        order.timestamp = timestamp;
        return order;
    }
};

class StopOrderFactory final : public OrderFactory {
public:
    Order createOrder(int id,
                      const QString &symbol,
                      const QString &side,
                      double requestedQuantity,
                      double price,
                      const QDateTime &timestamp) const override
    {
        Order order;
        order.id = id;
        order.symbol = symbol;
        order.quantity = requestedQuantity;
        order.requestedQuantity = requestedQuantity;
        order.side = side;
        order.type = QStringLiteral("Stop");
        order.price = price;
        order.status = QStringLiteral("Open");
        order.timestamp = timestamp;
        return order;
    }
};


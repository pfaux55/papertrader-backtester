#include <gtest/gtest.h>

#include <QObject>

#include "core/ordermanager.h"

namespace {

const Order *findOrder(const QList<Order> &orders, int id)
{
    for (const Order &o : orders) {
        if (o.id == id)
            return &o;
    }
    return nullptr;
}

} // namespace

struct InvalidOrderCase {
    OrderManager::OrderType type;
    QString symbol;
    QString side;
    double quantity;
    double price;
    QString expectedError;
};

class OrderManagerInvalidInputs : public ::testing::TestWithParam<InvalidOrderCase> {};

TEST_P(OrderManagerInvalidInputs, RejectsInvalidPlacement)
{
    // Arrange
    OrderManager orders;

    int rejectedCount = 0;
    QString rejectedCode;
    QObject::connect(&orders, &OrderManager::orderRejected, &orders,
                     [&](const QString &, const QString &code, double) {
                         ++rejectedCount;
                         rejectedCode = code;
                     });

    const auto c = GetParam();

    // Act
    const auto result = orders.placeOrder(c.type, c.symbol, c.side, c.quantity, c.price);

    // Assert
    EXPECT_FALSE(result.accepted);
    EXPECT_EQ(result.errorCode, c.expectedError);
    EXPECT_EQ(rejectedCount, 1);
    EXPECT_EQ(rejectedCode, c.expectedError);
    EXPECT_TRUE(orders.orders().isEmpty());
}

INSTANTIATE_TEST_SUITE_P(
    OrderManagerValidation,
    OrderManagerInvalidInputs,
    ::testing::Values(
        InvalidOrderCase{OrderManager::OrderType::Market, QString(), QStringLiteral("BUY"), 1.0, 0.0, QStringLiteral("ERR_INVALID_SYMBOL")},
        InvalidOrderCase{OrderManager::OrderType::Limit,  QStringLiteral("AAPL"), QStringLiteral("BUY"), 0.0, 10.0, QStringLiteral("ERR_INVALID_QTY")},
        InvalidOrderCase{OrderManager::OrderType::Limit,  QStringLiteral("AAPL"), QStringLiteral("BUY"), 1.0, 0.0, QStringLiteral("ERR_INVALID_PRICE")},
        InvalidOrderCase{OrderManager::OrderType::Stop,   QStringLiteral("AAPL"), QStringLiteral("BUY"), 1.0, 0.0, QStringLiteral("ERR_INVALID_PRICE")}));

TEST(OrderManagerStopOrders, ImmediateTriggerFillsAndUpdatesStoredOrder)
{
    // Arrange
    OrderManager orders;
    orders.setLastPrice(QStringLiteral("AAPL"), 105.0);

    int filledCount = 0;
    double filledPrice = 0.0;
    QObject::connect(&orders, &OrderManager::orderFilled, &orders,
                     [&](const Order &fill) {
                         ++filledCount;
                         filledPrice = fill.filledPrice;
                     });

    // Act
    const auto result = orders.placeOrder(OrderManager::OrderType::Stop,
                                         QStringLiteral("AAPL"),
                                         QStringLiteral("BUY"),
                                         /*quantity=*/1.0,
                                         /*stopPrice=*/100.0);

    // Assert
    ASSERT_TRUE(result.accepted);
    EXPECT_EQ(filledCount, 1);
    EXPECT_NEAR(filledPrice, 100.0, 1e-9);

    const Order *stored = findOrder(orders.orders(), result.order.id);
    ASSERT_NE(stored, nullptr);
    EXPECT_EQ(stored->type, QStringLiteral("Stop"));
    EXPECT_EQ(stored->status, QStringLiteral("Filled"));
    EXPECT_NEAR(stored->filledPrice, 100.0, 1e-9);
    EXPECT_NEAR(stored->filledQuantity, 1.0, 1e-9);
    EXPECT_NEAR(stored->quantity, 0.0, 1e-9);
}

TEST(OrderManagerApplyFill, UpdatesAverageFillAcrossMultipleFills)
{
    // Arrange
    OrderManager orders;
    const auto place = orders.placeOrder(OrderManager::OrderType::Limit,
                                         QStringLiteral("MSFT"),
                                         QStringLiteral("BUY"),
                                         /*quantity=*/10.0,
                                         /*price=*/100.0);
    ASSERT_TRUE(place.accepted);

    int filledCount = 0;
    QList<Order> fills;
    QObject::connect(&orders, &OrderManager::orderFilled, &orders,
                     [&](const Order &fill) {
                         ++filledCount;
                         fills.append(fill);
                     });

    // Act
    orders.applyFill(place.order.id, /*price=*/100.0, /*qty=*/4.0, /*fee=*/0.0);
    orders.applyFill(place.order.id, /*price=*/110.0, /*qty=*/6.0, /*fee=*/0.0);

    // Assert
    EXPECT_EQ(filledCount, 2);
    ASSERT_EQ(fills.size(), 2);

    EXPECT_NEAR(fills.at(0).filledQuantity, 4.0, 1e-9);
    EXPECT_NEAR(fills.at(0).filledPrice, 100.0, 1e-9);
    EXPECT_EQ(fills.at(0).status, QStringLiteral("PartiallyFilled"));

    EXPECT_NEAR(fills.at(1).filledQuantity, 6.0, 1e-9);
    EXPECT_NEAR(fills.at(1).filledPrice, 110.0, 1e-9);
    EXPECT_EQ(fills.at(1).status, QStringLiteral("Filled"));

    const Order *stored = findOrder(orders.orders(), place.order.id);
    ASSERT_NE(stored, nullptr);
    EXPECT_EQ(stored->status, QStringLiteral("Filled"));
    EXPECT_NEAR(stored->filledQuantity, 10.0, 1e-9);
    EXPECT_NEAR(stored->filledPrice, 106.0, 1e-9); // (4*100 + 6*110) / 10
    EXPECT_NEAR(stored->quantity, 0.0, 1e-9);
}

#include <gtest/gtest.h>

#include <QObject>

#include "core/executionsimulator.h"
#include "core/ordermanager.h"

namespace {

Candle makeCandle(const QString &symbol, double open, double high, double low, double close)
{
    Candle c;
    c.symbol = symbol;
    c.open = open;
    c.high = high;
    c.low = low;
    c.close = close;
    return c;
}

const Order *findOrder(const QList<Order> &orders, int id)
{
    for (const Order &o : orders) {
        if (o.id == id)
            return &o;
    }
    return nullptr;
}

} // namespace

class ExecutionSimulatorTest : public ::testing::Test {
protected:
    OrderManager orders;
    ExecutionSimulator sim;

    void SetUp() override
    {
        sim.setOrderManager(&orders);
        sim.setPortfolioManager(nullptr); // deterministic fee handling (fee=0)
    }
};

TEST_F(ExecutionSimulatorTest, LimitBuyFillsWhenCandleTradesThroughLimit)
{
    // Arrange
    const auto place = orders.placeOrder(OrderManager::OrderType::Limit,
                                         QStringLiteral("AAPL"),
                                         QStringLiteral("BUY"),
                                         /*quantity=*/10.0,
                                         /*limitPrice=*/100.0);
    ASSERT_TRUE(place.accepted);

    int filledCount = 0;
    double fillPrice = 0.0;
    double fillQty = 0.0;
    QObject::connect(&orders, &OrderManager::orderFilled, &orders,
                     [&](const Order &fill) {
                         ++filledCount;
                         fillPrice = fill.filledPrice;
                         fillQty = fill.filledQuantity;
                     });

    // Act
    sim.onCandle(makeCandle(QStringLiteral("AAPL"),
                            /*open=*/105.0,
                            /*high=*/110.0,
                            /*low=*/95.0,
                            /*close=*/107.0));

    // Assert
    EXPECT_EQ(filledCount, 1);
    EXPECT_NEAR(fillQty, 10.0, 1e-9);
    EXPECT_NEAR(fillPrice, 100.0, 1e-9); // min(limit, close) => 100

    const Order *stored = findOrder(orders.orders(), place.order.id);
    ASSERT_NE(stored, nullptr);
    EXPECT_EQ(stored->status, QStringLiteral("Filled"));
    EXPECT_NEAR(stored->quantity, 0.0, 1e-9);
}

TEST_F(ExecutionSimulatorTest, StopBuyTriggersWhenHighCrossesStopAndFillsAtStopPrice)
{
    // Arrange
    const auto place = orders.placeOrder(OrderManager::OrderType::Stop,
                                         QStringLiteral("MSFT"),
                                         QStringLiteral("BUY"),
                                         /*quantity=*/2.0,
                                         /*stopPrice=*/50.0);
    ASSERT_TRUE(place.accepted);

    int filledCount = 0;
    double fillPrice = 0.0;
    QObject::connect(&orders, &OrderManager::orderFilled, &orders,
                     [&](const Order &fill) {
                         ++filledCount;
                         fillPrice = fill.filledPrice;
                     });

    // Act (does not reach stop)
    sim.onCandle(makeCandle(QStringLiteral("MSFT"),
                            /*open=*/48.0,
                            /*high=*/49.0,
                            /*low=*/47.5,
                            /*close=*/48.5));
    // Act (crosses stop)
    sim.onCandle(makeCandle(QStringLiteral("MSFT"),
                            /*open=*/49.0,
                            /*high=*/55.0,
                            /*low=*/49.0,
                            /*close=*/54.0));

    // Assert
    EXPECT_EQ(filledCount, 1);
    EXPECT_NEAR(fillPrice, 50.0, 1e-9);

    const Order *stored = findOrder(orders.orders(), place.order.id);
    ASSERT_NE(stored, nullptr);
    EXPECT_EQ(stored->status, QStringLiteral("Filled"));
    EXPECT_NEAR(stored->filledQuantity, 2.0, 1e-9);
    EXPECT_NEAR(stored->filledPrice, 50.0, 1e-9);
}

TEST_F(ExecutionSimulatorTest, StopSellUsesCloseWhenHighLowMissing)
{
    // Arrange: stop sell triggers when low <= stop. If low=0, it falls back to close.
    const auto place = orders.placeOrder(OrderManager::OrderType::Stop,
                                         QStringLiteral("TSLA"),
                                         QStringLiteral("SELL"),
                                         /*quantity=*/1.0,
                                         /*stopPrice=*/90.0);
    ASSERT_TRUE(place.accepted);

    int filledCount = 0;
    QObject::connect(&orders, &OrderManager::orderFilled, &orders,
                     [&](const Order &) { ++filledCount; });

    Candle c;
    c.symbol = QStringLiteral("TSLA");
    c.high = 0.0;
    c.low = 0.0;
    c.close = 85.0; // below stop => should trigger via fallback

    // Act
    sim.onCandle(c);

    // Assert
    EXPECT_EQ(filledCount, 1);
    const Order *stored = findOrder(orders.orders(), place.order.id);
    ASSERT_NE(stored, nullptr);
    EXPECT_EQ(stored->status, QStringLiteral("Filled"));
    EXPECT_NEAR(stored->filledPrice, 90.0, 1e-9);
}


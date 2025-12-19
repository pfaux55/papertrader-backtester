#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <QObject>

#include "core/ordermanager.h"
#include "core/portfoliomanager.h"

using ::testing::Eq;
using ::testing::Return;

class MockPortfolioManager : public PortfolioManager {
public:
    using PortfolioManager::PortfolioManager;

    MOCK_METHOD(OrderValidationResult,
                validateOrder,
                (bool isMarket,
                 const QString &symbol,
                 const QString &side,
                 double quantity,
                 double price),
                (const, override));
};

TEST(OrderManagerPlaceOrder, MarketOrderUsesPortfolioValidationAndFills)
{
    // Arrange
    OrderManager orders;
    MockPortfolioManager portfolio;
    orders.setPortfolioManager(&portfolio);

    PortfolioManager::OrderValidationResult validation;
    validation.accepted = true;
    validation.partial = false;
    validation.acceptedQuantity = 10.0;
    validation.effectivePrice = 100.0;
    validation.fee = 0.4;

    EXPECT_CALL(portfolio,
                validateOrder(true,
                              Eq(QStringLiteral("BTCUSDT")),
                              Eq(QStringLiteral("BUY")),
                              10.0,
                              0.0))
        .Times(1)
        .WillOnce(Return(validation));

    // Act
    const auto result = orders.placeOrder(OrderManager::OrderType::Market,
                                         QStringLiteral(" btcusdt "),
                                         QStringLiteral("BUY"),
                                         10.0,
                                         0.0);

    // Assert
    EXPECT_TRUE(result.accepted);
    EXPECT_FALSE(result.partial);
    EXPECT_TRUE(result.errorCode.isEmpty());
    EXPECT_NEAR(result.rejectedQuantity, 0.0, 1e-9);

    EXPECT_EQ(result.order.symbol, QStringLiteral("BTCUSDT"));
    EXPECT_EQ(result.order.type, QStringLiteral("Market"));
    EXPECT_EQ(result.order.side, QStringLiteral("BUY"));
    EXPECT_EQ(result.order.status, QStringLiteral("Filled"));
    EXPECT_NEAR(result.order.filledQuantity, 10.0, 1e-9);
    EXPECT_NEAR(result.order.filledPrice, 100.0, 1e-9);
    EXPECT_NEAR(result.order.fee, 0.4, 1e-9);
}

TEST(OrderManagerPlaceOrder, RejectsWhenPortfolioValidationFails)
{
    // Arrange
    OrderManager orders;
    MockPortfolioManager portfolio;
    orders.setPortfolioManager(&portfolio);

    PortfolioManager::OrderValidationResult validation;
    validation.accepted = false;
    validation.errorCode = QStringLiteral("ERR_INSUFFICIENT_FUNDS");

    EXPECT_CALL(portfolio,
                validateOrder(false,
                              Eq(QStringLiteral("AAPL")),
                              Eq(QStringLiteral("BUY")),
                              10.0,
                              150.0))
        .Times(1)
        .WillOnce(Return(validation));

    int rejectedCount = 0;
    QString rejectedSymbol;
    QString rejectedCode;
    double rejectedQty = 0.0;
    QObject::connect(&orders, &OrderManager::orderRejected, &orders,
                     [&](const QString &symbol, const QString &code, double qty) {
                         ++rejectedCount;
                         rejectedSymbol = symbol;
                         rejectedCode = code;
                         rejectedQty = qty;
                     });

    // Act
    const auto result = orders.placeOrder(OrderManager::OrderType::Limit,
                                         QStringLiteral("aapl"),
                                         QStringLiteral("BUY"),
                                         10.0,
                                         150.0);

    // Assert
    EXPECT_FALSE(result.accepted);
    EXPECT_EQ(result.errorCode, QStringLiteral("ERR_INSUFFICIENT_FUNDS"));
    EXPECT_NEAR(result.rejectedQuantity, 10.0, 1e-9);
    EXPECT_TRUE(result.order.symbol.isEmpty());

    EXPECT_EQ(rejectedCount, 1);
    EXPECT_EQ(rejectedSymbol, QStringLiteral("AAPL"));
    EXPECT_EQ(rejectedCode, QStringLiteral("ERR_INSUFFICIENT_FUNDS"));
    EXPECT_NEAR(rejectedQty, 10.0, 1e-9);

    EXPECT_TRUE(orders.orders().isEmpty());
}

TEST(OrderManagerPlaceOrder, PartialMarketOrderEmitsRejectedForRemainder)
{
    // Arrange
    OrderManager orders;
    MockPortfolioManager portfolio;
    orders.setPortfolioManager(&portfolio);

    PortfolioManager::OrderValidationResult validation;
    validation.accepted = true;
    validation.partial = true;
    validation.acceptedQuantity = 3.0;
    validation.effectivePrice = 50.0;
    validation.fee = 0.06;
    validation.errorCode = QStringLiteral("ERR_INSUFFICIENT_MARGIN");

    EXPECT_CALL(portfolio,
                validateOrder(true,
                              Eq(QStringLiteral("MSFT")),
                              Eq(QStringLiteral("SELL")),
                              5.0,
                              0.0))
        .Times(1)
        .WillOnce(Return(validation));

    int rejectedCount = 0;
    double rejectedQty = 0.0;
    QObject::connect(&orders, &OrderManager::orderRejected, &orders,
                     [&](const QString &, const QString &, double qty) {
                         ++rejectedCount;
                         rejectedQty = qty;
                     });

    int filledCount = 0;
    double filledQty = 0.0;
    QObject::connect(&orders, &OrderManager::orderFilled, &orders,
                     [&](const Order &fill) {
                         ++filledCount;
                         filledQty = fill.filledQuantity;
                     });

    // Act
    const auto result = orders.placeOrder(OrderManager::OrderType::Market,
                                         QStringLiteral("MSFT"),
                                         QStringLiteral("SELL"),
                                         5.0,
                                         0.0);

    // Assert
    EXPECT_TRUE(result.accepted);
    EXPECT_TRUE(result.partial);
    EXPECT_EQ(result.errorCode, QStringLiteral("ERR_INSUFFICIENT_MARGIN"));
    EXPECT_NEAR(result.rejectedQuantity, 2.0, 1e-9);

    EXPECT_EQ(result.order.status, QStringLiteral("PartiallyFilled"));
    EXPECT_NEAR(result.order.filledQuantity, 3.0, 1e-9);
    EXPECT_NEAR(result.order.filledPrice, 50.0, 1e-9);

    EXPECT_EQ(filledCount, 1);
    EXPECT_NEAR(filledQty, 3.0, 1e-9);

    EXPECT_EQ(rejectedCount, 1);
    EXPECT_NEAR(rejectedQty, 2.0, 1e-9);
}


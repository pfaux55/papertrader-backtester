#include <gtest/gtest.h>

#include <QObject>

#include "core/portfoliomanager.h"
#include "core/ordermanager.h"

namespace {

Order filledOrder(const QString &symbol,
                  const QString &side,
                  double filledQuantity,
                  double filledPrice,
                  double fee = 0.0)
{
    Order order;
    order.symbol = symbol;
    order.side = side;
    order.filledQuantity = filledQuantity;
    order.filledPrice = filledPrice;
    order.fee = fee;
    order.status = QStringLiteral("Filled");
    return order;
}

} // namespace

TEST(PortfolioManagerValidateOrder, BuyPartiallyAcceptedWhenFundsInsufficient)
{
    // Arrange
    PortfolioManager portfolio;
    portfolio.reset(/*startingCash=*/100.0);

    const double price = 10.0;
    const double qtyRequested = 10.0;

    const double feeRate = portfolio.estimateFee(price, 1.0) / price;
    const double perUnitCost = price * (1.0 + feeRate);
    const double expectedQty = 100.0 / perUnitCost;

    // Act
    const auto result = portfolio.validateOrder(/*isMarket=*/false,
                                                QStringLiteral("AAPL"),
                                                QStringLiteral("BUY"),
                                                qtyRequested,
                                                price);

    // Assert
    EXPECT_TRUE(result.accepted);
    EXPECT_TRUE(result.partial);
    EXPECT_EQ(result.errorCode, QStringLiteral("ERR_PARTIAL_FILL"));
    EXPECT_NEAR(result.acceptedQuantity, expectedQty, 1e-9);
    EXPECT_NEAR(result.fee, portfolio.estimateFee(price, result.acceptedQuantity), 1e-9);
}

TEST(PortfolioManagerValidateOrder, ShortPartiallyAcceptedWhenMarginInsufficient)
{
    // Arrange
    PortfolioManager portfolio;
    portfolio.reset(/*startingCash=*/100.0);

    const double price = 100.0;
    const double qtyRequested = 10.0;

    // Act
    const auto result = portfolio.validateOrder(/*isMarket=*/false,
                                                QStringLiteral("TSLA"),
                                                QStringLiteral("SELL"),
                                                qtyRequested,
                                                price);

    // Assert
    EXPECT_TRUE(result.accepted);
    EXPECT_TRUE(result.partial);
    EXPECT_EQ(result.errorCode, QStringLiteral("ERR_PARTIAL_FILL"));
    EXPECT_GT(result.acceptedQuantity, 0.0);
    EXPECT_LT(result.acceptedQuantity, qtyRequested);
}

TEST(PortfolioManagerOrdersUpdated, ReservesMarginForOpenOrdersInSnapshot)
{
    // Arrange
    PortfolioManager portfolio;
    portfolio.reset(/*startingCash=*/1000.0);

    Order open;
    open.symbol = QStringLiteral("AAPL");
    open.side = QStringLiteral("BUY");
    open.type = QStringLiteral("Limit");
    open.status = QStringLiteral("Open");
    open.quantity = 10.0;
    open.price = 10.0;

    const double feeRate = portfolio.estimateFee(open.price, 1.0) / open.price;
    const double expectedMargin = open.quantity * open.price * (1.0 + feeRate);

    // Act
    portfolio.onOrdersUpdated(QList<Order>{open});

    // Assert
    const PortfolioSnapshot snap = portfolio.snapshot();
    EXPECT_NEAR(snap.orderMargin, expectedMargin, 1e-9);
    EXPECT_NEAR(snap.availableFunds, 1000.0 - expectedMargin, 1e-9);

    // Act: clearing open orders releases reserved margin
    portfolio.onOrdersUpdated(QList<Order>{});

    // Assert
    const PortfolioSnapshot snap2 = portfolio.snapshot();
    EXPECT_NEAR(snap2.orderMargin, 0.0, 1e-9);
    EXPECT_NEAR(snap2.availableFunds, 1000.0, 1e-9);
}

TEST(PortfolioManagerValidateOrder, SideFlipClosesExistingLongBeforeOpeningShort)
{
    // Arrange
    PortfolioManager portfolio;
    portfolio.reset(/*startingCash=*/1000.0);

    // Open a long position: buy 5 @ 10.
    portfolio.applyFill(filledOrder(QStringLiteral("AAPL"),
                                    QStringLiteral("BUY"),
                                    /*qty=*/5.0,
                                    /*price=*/10.0,
                                    /*fee=*/0.0));

    // Act: sell 8 @ 10 should close 5 then open 3 short (if margin allows).
    const auto result = portfolio.validateOrder(/*isMarket=*/false,
                                                QStringLiteral("AAPL"),
                                                QStringLiteral("SELL"),
                                                /*quantity=*/8.0,
                                                /*price=*/10.0);

    // Assert
    EXPECT_TRUE(result.accepted);
    EXPECT_FALSE(result.partial);
    EXPECT_TRUE(result.errorCode.isEmpty());
    EXPECT_NEAR(result.acceptedQuantity, 8.0, 1e-9);
}

TEST(PortfolioPersistenceIntegration, RestoredPortfolioAffectsReservedOrderMarginForRestoredOrders)
{
    // Arrange: restored portfolio already holds AAPL long 10.
    PortfolioManager portfolio;
    portfolio.reset(/*startingCash=*/1000.0);

    Position aapl;
    aapl.symbol = QStringLiteral("AAPL");
    aapl.qty = 10.0;
    aapl.avgPx = 100.0;
    aapl.lastPrice = 100.0;
    portfolio.restoreState(/*cash=*/1000.0, /*realizedPnL=*/0.0, QList<Position>{aapl});

    OrderManager orders;
    QObject::connect(&orders, &OrderManager::ordersChanged,
                     &portfolio, &PortfolioManager::onOrdersUpdated);

    Order sellToClose;
    sellToClose.id = 1;
    sellToClose.symbol = QStringLiteral("AAPL");
    sellToClose.side = QStringLiteral("SELL");
    sellToClose.type = QStringLiteral("Limit");
    sellToClose.status = QStringLiteral("Open");
    sellToClose.quantity = 10.0;
    sellToClose.requestedQuantity = 10.0;
    sellToClose.price = 100.0;

    // Act: restore open order list after restoring portfolio state
    orders.restoreOrders(QList<Order>{sellToClose});

    // Assert: SELL order fully closes existing long, so it reserves no *additional* margin.
    const PortfolioSnapshot snap = portfolio.snapshot();
    EXPECT_NEAR(snap.orderMargin, 0.0, 1e-9);
    EXPECT_NEAR(snap.availableFunds, 1000.0, 1e-9);
}

TEST(PortfolioPersistenceIntegration, RestoringOrdersWithoutPositionsReservesShortMargin)
{
    // Arrange: empty portfolio, then restore an open SELL order.
    PortfolioManager portfolio;
    portfolio.reset(/*startingCash=*/1000.0);

    OrderManager orders;
    QObject::connect(&orders, &OrderManager::ordersChanged,
                     &portfolio, &PortfolioManager::onOrdersUpdated);

    Order openSell;
    openSell.id = 1;
    openSell.symbol = QStringLiteral("AAPL");
    openSell.side = QStringLiteral("SELL");
    openSell.type = QStringLiteral("Limit");
    openSell.status = QStringLiteral("Open");
    openSell.quantity = 10.0;
    openSell.requestedQuantity = 10.0;
    openSell.price = 100.0;

    const double expectedMargin = 10.0 * 100.0 * 0.5; // short margin rate default

    // Act
    orders.restoreOrders(QList<Order>{openSell});

    // Assert
    const PortfolioSnapshot snap = portfolio.snapshot();
    EXPECT_NEAR(snap.orderMargin, expectedMargin, 1e-9);
    EXPECT_NEAR(snap.availableFunds, 1000.0 - expectedMargin, 1e-9);
}

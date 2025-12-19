#include <gtest/gtest.h>

#include "core/portfoliomanager.h"

namespace {

Order filledOrder(const QString &symbol,
                  const QString &side,
                  double filledQuantity,
                  double filledPrice,
                  double fee)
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

const Position *findPosition(const QList<Position> &positions, const QString &symbol)
{
    const QString target = symbol.trimmed().toUpper();
    for (const Position &pos : positions) {
        if (pos.symbol.trimmed().toUpper() == target)
            return &pos;
    }
    return nullptr;
}

} // namespace

TEST(PortfolioManagerValidateOrder, RejectsInvalidInputs)
{
    // Arrange
    PortfolioManager portfolio;
    portfolio.reset(1000.0);

    // Act + Assert (invalid symbol)
    {
        const auto result = portfolio.validateOrder(/*isMarket=*/true,
                                                    QString(),
                                                    QStringLiteral("BUY"),
                                                    /*quantity=*/1.0,
                                                    /*price=*/0.0);
        EXPECT_FALSE(result.accepted);
        EXPECT_EQ(result.errorCode.toStdString(), "ERR_INVALID_SYMBOL");
    }

    // Act + Assert (invalid quantity)
    {
        const auto result = portfolio.validateOrder(/*isMarket=*/true,
                                                    QStringLiteral("AAPL"),
                                                    QStringLiteral("BUY"),
                                                    /*quantity=*/0.0,
                                                    /*price=*/0.0);
        EXPECT_FALSE(result.accepted);
        EXPECT_EQ(result.errorCode.toStdString(), "ERR_INVALID_QTY");
    }

    // Act + Assert (invalid side)
    {
        const auto result = portfolio.validateOrder(/*isMarket=*/true,
                                                    QStringLiteral("AAPL"),
                                                    QStringLiteral("HOLD"),
                                                    /*quantity=*/1.0,
                                                    /*price=*/0.0);
        EXPECT_FALSE(result.accepted);
        EXPECT_EQ(result.errorCode.toStdString(), "ERR_INVALID_SIDE");
    }

    // Act + Assert (limit requires valid price)
    {
        const auto result = portfolio.validateOrder(/*isMarket=*/false,
                                                    QStringLiteral("AAPL"),
                                                    QStringLiteral("BUY"),
                                                    /*quantity=*/1.0,
                                                    /*price=*/0.0);
        EXPECT_FALSE(result.accepted);
        EXPECT_EQ(result.errorCode.toStdString(), "ERR_INVALID_PRICE");
    }
}

TEST(PortfolioManagerApplyFill, LongThenSellUpdatesCashAndRealizedPnl)
{
    // Arrange
    PortfolioManager portfolio;
    portfolio.reset(1000.0);

    const Order buy = filledOrder(QStringLiteral("AAPL"),
                                  QStringLiteral("BUY"),
                                  /*filledQuantity=*/10.0,
                                  /*filledPrice=*/10.0,
                                  /*fee=*/1.0);

    const Order sell = filledOrder(QStringLiteral("AAPL"),
                                   QStringLiteral("SELL"),
                                   /*filledQuantity=*/10.0,
                                   /*filledPrice=*/12.0,
                                   /*fee=*/1.2);

    // Act
    portfolio.applyFill(buy);

    // Assert
    EXPECT_NEAR(portfolio.cash(), 1000.0 - (10.0 * 10.0) - 1.0, 1e-9);
    EXPECT_NEAR(portfolio.realizedPnL(), -1.0, 1e-9);
    {
        const QList<Position> positions = portfolio.positions();
        const Position *pos = findPosition(positions, QStringLiteral("AAPL"));
        ASSERT_NE(pos, nullptr);
        EXPECT_NEAR(pos->qty, 10.0, 1e-9);
        EXPECT_NEAR(pos->avgPx, 10.0, 1e-9);
    }

    // Act
    portfolio.applyFill(sell);

    // Assert
    // Profit = (12 - 10) * 10 = 20. Fees = 1.0 + 1.2 = 2.2. Net = 17.8.
    EXPECT_NEAR(portfolio.realizedPnL(), 17.8, 1e-9);
    EXPECT_NEAR(portfolio.cash(), 1000.0 + 17.8, 1e-9);
    EXPECT_TRUE(portfolio.positions().isEmpty());
}

TEST(PortfolioManagerApplyFill, ShortThenCoverReleasesCollateralAndRealizedPnl)
{
    // Arrange
    PortfolioManager portfolio;
    portfolio.reset(1000.0);

    const Order shortSell = filledOrder(QStringLiteral("TSLA"),
                                        QStringLiteral("SELL"),
                                        /*filledQuantity=*/10.0,
                                        /*filledPrice=*/10.0,
                                        /*fee=*/1.0);

    const Order coverBuy = filledOrder(QStringLiteral("TSLA"),
                                       QStringLiteral("BUY"),
                                       /*filledQuantity=*/10.0,
                                       /*filledPrice=*/8.0,
                                       /*fee=*/1.0);

    // Act
    portfolio.applyFill(shortSell);

    // Assert: opening a short locks proceeds as collateral; only fee hits cash.
    EXPECT_NEAR(portfolio.cash(), 999.0, 1e-9);
    EXPECT_NEAR(portfolio.realizedPnL(), -1.0, 1e-9);
    {
        const QList<Position> positions = portfolio.positions();
        const Position *pos = findPosition(positions, QStringLiteral("TSLA"));
        ASSERT_NE(pos, nullptr);
        EXPECT_NEAR(pos->qty, -10.0, 1e-9);
        EXPECT_NEAR(pos->avgPx, 10.0, 1e-9);
        EXPECT_NEAR(pos->shortCollateral, 100.0, 1e-9);
    }

    // Act
    portfolio.applyFill(coverBuy);

    // Assert: covering releases collateral, pays to buy back, and charges fee.
    // Gross P&L = (10 - 8) * 10 = 20. Fees = 2. Net = 18.
    EXPECT_NEAR(portfolio.realizedPnL(), 18.0, 1e-9);
    EXPECT_NEAR(portfolio.cash(), 1018.0, 1e-9);
    EXPECT_TRUE(portfolio.positions().isEmpty());
}


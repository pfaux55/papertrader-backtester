#pragma once
#include <QString>

struct Position {
    QString symbol;
    double qty{};
    double avgPx{};
    double realizedPnL{};
    double unrealizedPnL{};
    double lastPrice{};
    double shortCollateral{}; // Proceeds held when the position is short
};

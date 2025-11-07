#pragma once
#include <QString>

struct ExecutionReport {
    int orderId{};
    QString status;   // "Filled", "Cancelled"
    double fillPx{};
    double fillQty{};
};


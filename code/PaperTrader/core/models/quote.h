#pragma once
#include <QDateTime>

struct Quote {
    QDateTime timestamp;
    double bid{}, ask{}, last{};
};


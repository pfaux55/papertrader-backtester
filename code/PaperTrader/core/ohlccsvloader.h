#pragma once

#include <QDate>
#include <QString>
#include <QVector>

#include "models/candle.h"

class OhlcCsvLoader {
public:
    struct Result {
        QVector<Candle> candles;
        QString error;
        int parsedRows = 0;
        int skippedRows = 0;
    };

    Result load(const QString &filePath,
                const QString &symbol,
                const QDate &startDate = QDate(),
                const QDate &endDate = QDate()) const;
};


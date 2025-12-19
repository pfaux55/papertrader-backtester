#pragma once

#include <QString>

struct BacktestResult;

class BacktestReportExporter {
public:
    struct ExportResult {
        bool ok = false;
        QString error;
        QString writtenPath;
    };

    ExportResult exportJson(const BacktestResult &result, const QString &filePath) const;
    ExportResult exportCsv(const BacktestResult &result, const QString &filePath) const;
};


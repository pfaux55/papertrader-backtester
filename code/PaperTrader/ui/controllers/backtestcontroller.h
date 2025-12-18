#pragma once

#include <QObject>

#include "core/backtestmanager.h"

class PaperTraderApp;
enum class TradingMode;

class BacktestController : public QObject {
    Q_OBJECT
public:
    explicit BacktestController(PaperTraderApp *app, QObject *parent = nullptr);

    BacktestResult runBacktest(const BacktestConfig &config);
    void reset();
    BacktestResult lastResult() const { return m_lastResult; }
    void setTradingMode(TradingMode mode);

signals:
    void backtestStarted(const BacktestConfig &config);
    void backtestFinished(const BacktestResult &result);

private:
    PaperTraderApp *m_app = nullptr;
    BacktestManager *m_backtestManager = nullptr;
    BacktestResult m_lastResult;
};

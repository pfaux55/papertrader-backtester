#include "backtestcontroller.h"

#include "core/papertraderapp.h"

BacktestController::BacktestController(PaperTraderApp *app, QObject *parent)
    : QObject(parent),
      m_app(app)
{
    if (m_app)
        m_backtestManager = m_app->backtestManager();
}

BacktestResult BacktestController::runBacktest(const BacktestConfig &config)
{
    if (!m_app || !m_backtestManager)
        return {};

    m_app->setTradingMode(TradingMode::Backtest);
    emit backtestStarted(config);
    m_lastResult = m_backtestManager->run(config);
    emit backtestFinished(m_lastResult);
    return m_lastResult;
}

void BacktestController::reset()
{
    m_lastResult = {};
}

void BacktestController::setTradingMode(TradingMode mode)
{
    if (m_app)
        m_app->setTradingMode(mode);
}

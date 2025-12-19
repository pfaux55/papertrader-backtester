#pragma once
#include <QWidget>
#include <QVector>
#include <QLoggingCategory>
#include <QMargins>
#include "core/models/candle.h"

Q_DECLARE_LOGGING_CATEGORY(lcChart)

class ChartWidget : public QWidget {
    Q_OBJECT
public:
    explicit ChartWidget(QWidget *parent = nullptr);
    void appendCandle(const Candle &c);
    void clearCandles();
    void setCandles(const QVector<Candle> &candles);
    void setSymbol(const QString &symbol);
    enum class Theme { Dark, Light };
    void setTheme(Theme theme);
    struct TradeMarker {
        int index = -1;
        double price = 0.0;
        bool isBuy = true;
        QString label;
        double quantity = 0.0;
        double pnl = 0.0;
    };
    void setTradeMarkers(const QVector<TradeMarker> &markers);


protected:
    void paintEvent(QPaintEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void resizeEvent(QResizeEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    QVector<Candle> m_candles;
    QVector<TradeMarker> m_markers;
    QString m_symbol;
    double m_scale = 1.0;
    int m_candleWidth = 6;
    int m_spacing = 2;
    double m_viewStart = 0.0;
    double m_visibleCount = 0.0;
    double m_verticalScale = 1.0;
    double m_verticalPan = 0.0;
    QPoint m_lastMousePos;
    QPoint m_hoverPos;
    bool m_panning = false;
    bool m_followTail = true;
    bool m_crosshairActive = false;
    QMargins m_chartMargins{60, 20, 80, 40};
    Theme m_theme = Theme::Dark;

    int total() const { return static_cast<int>(m_candles.size()); }
    int pitch() const { return std::max(1, m_candleWidth + m_spacing); }
    void refreshVisibleFromWidth();
    void clampView();
    bool latestVisible() const;
    QRect chartRect() const;
    int indexAtX(int x, const QRect &area) const;
    double yToPrice(int y, double minPrice, const QRect &area, double yScale, double yOffset) const;
    void drawCandles(QPainter &p, const QRect &area,
                     int startIdx, int endIdx,
                     double minPrice, double maxPrice,
                     double yScale, double yOffset);
    void drawGridAndAxes(QPainter &p, const QRect &area,
                         int startIdx, int endIdx,
                         double minPrice, double maxPrice,
                         double yScale, double yOffset);
    void drawLastPrice(QPainter &p, const QRect &area,
                       double minPrice, double yScale, double yOffset) const;
    void drawCrosshair(QPainter &p, const QRect &area,
                       int startIdx, int endIdx,
                       double minPrice, double yScale, double yOffset) const;
    void drawTradeMarkers(QPainter &p, const QRect &area,
                          int startIdx, int endIdx,
                          double minPrice, double yScale,
                          double yOffset);
    double priceToY(double price, double minPrice,
                    const QRect &area, double yScale, double yOffset) const;
    double niceStep(double rawStep) const;
};

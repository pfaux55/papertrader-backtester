#include "chartwidget.h"

#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygon>
#include <QResizeEvent>
#include <QWheelEvent>
#include <QDateTime>
#include <QFontMetrics>
#include <algorithm>
#include <limits>
#include <cmath>
#include <QtGlobal>

Q_LOGGING_CATEGORY(lcChart, "chart")

namespace {
struct ChartColors {
    QColor emptyBackground;
    QColor gradientTop;
    QColor gradientBottom;
    QColor gridLine;
    QColor axisBorder;
    QColor axisText;
    QColor candleUp;
    QColor candleDown;
    QColor wickUp;
    QColor wickDown;
    QColor crosshair;
    QColor overlayText;
    QColor overlayBackground;
    QColor lastPriceLine;
    QColor liveBadgeBackground;
    QColor liveBadgeText;
};

ChartColors colorsForTheme(ChartWidget::Theme theme)
{
    if (theme == ChartWidget::Theme::Light) {
        return {
            QColor("#f5f6fa"),
            QColor("#ffffff"),
            QColor("#e3e9f7"),
            QColor(27, 35, 50, 35),
            QColor(27, 35, 50, 60),
            QColor(27, 35, 50),
            QColor("#0bbf7a"),
            QColor("#e04646"),
            QColor(11, 191, 122, 180),
            QColor(224, 70, 70, 180),
            QColor(27, 35, 50, 100),
            QColor("#1b2332"),
            QColor(255, 255, 255, 220),
            QColor("#2f6df7"),
            QColor(47, 109, 247, 180),
            QColor("#ffffff")
        };
    }

    return {
        QColor("#111319"),
        QColor("#10131b"),
        QColor("#07090f"),
        QColor(255, 255, 255, 30),
        QColor(255, 255, 255, 40),
        QColor(200, 210, 230),
        QColor("#12d980"),
        QColor("#ff6476"),
        QColor(18, 217, 128, 180),
        QColor(255, 100, 118, 180),
        QColor(174, 182, 217, 120),
        QColor("#e6ecf4"),
        QColor(15, 19, 32, 220),
        QColor("#3366ff"),
        QColor(18, 217, 128, 180),
        QColor("#0f1320")
    };
}
} // namespace

ChartWidget::ChartWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(300);
    setMouseTracking(true);
}

void ChartWidget::setSymbol(const QString &symbol)
{
    if (m_symbol == symbol)
        return;
    m_symbol = symbol;
    update();
}

void ChartWidget::setTheme(Theme theme)
{
    if (m_theme == theme)
        return;
    m_theme = theme;
    update();
}

void ChartWidget::appendCandle(const Candle &c)
{
    m_candles.append(c);
    refreshVisibleFromWidth();

    if (m_followTail) {
        const double rightEdge = static_cast<double>(total());
        m_viewStart = std::max(0.0, rightEdge - m_visibleCount);
    }

    clampView();
    if (isVisible()) update();
}

void ChartWidget::setCandles(const QVector<Candle> &candles)
{
    m_candles = candles;
    refreshVisibleFromWidth();
    m_followTail = false;
    m_viewStart = std::max(0.0, static_cast<double>(total()) - m_visibleCount);
    clampView();
    update();
}

void ChartWidget::setTradeMarkers(const QVector<TradeMarker> &markers)
{
    m_markers = markers;
    update();
}

void ChartWidget::refreshVisibleFromWidth()
{
    const int w = std::max(1, chartRect().width());
    m_visibleCount = std::max(1.0, w / static_cast<double>(pitch()));
}

void ChartWidget::clampView()
{
    refreshVisibleFromWidth();
    const double maxStart = std::max(0.0, static_cast<double>(total()) - m_visibleCount);
    m_viewStart = std::clamp(m_viewStart, 0.0, maxStart);
}

bool ChartWidget::latestVisible() const
{
    return (m_viewStart + m_visibleCount) >= (static_cast<double>(total()) - 0.5);
}

void ChartWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const ChartColors palette = colorsForTheme(m_theme);

    if (m_candles.isEmpty()) {
        p.fillRect(rect(), palette.emptyBackground);
        p.setPen(palette.axisText);
        QFont f = font();
        f.setPointSizeF(f.pointSizeF() * 1.1);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.drawText(rect().adjusted(0, 0, 0, -10), Qt::AlignCenter, tr("No chart data"));
        QFont small = font();
        small.setPointSizeF(small.pointSizeF() * 0.95);
        p.setFont(small);
        p.setPen(QColor(palette.axisText.red(), palette.axisText.green(), palette.axisText.blue(), 170));
        p.drawText(rect().adjusted(0, 28, 0, 0), Qt::AlignCenter, tr("Start a feed or run a backtest"));
        return;
    }

    QLinearGradient grad(rect().topLeft(), rect().bottomLeft());
    grad.setColorAt(0.0, palette.gradientTop);
    grad.setColorAt(1.0, palette.gradientBottom);
    p.fillRect(rect(), grad);

    refreshVisibleFromWidth();
    clampView();

    const QRect area = chartRect();
    const int totalCount = total();
    const int startIdx = std::clamp(static_cast<int>(std::floor(m_viewStart)), 0, std::max(0, totalCount - 1));
    const int endIdx = std::clamp(static_cast<int>(std::ceil(m_viewStart + m_visibleCount)),
                                  startIdx + 1, totalCount);

    double minP = std::numeric_limits<double>::max();
    double maxP = std::numeric_limits<double>::lowest();
    for (int i = startIdx; i < endIdx; ++i) {
        minP = std::min(minP, m_candles[i].low);
        maxP = std::max(maxP, m_candles[i].high);
    }
    if (qFuzzyCompare(minP, maxP)) {
        minP -= 1.0;
        maxP += 1.0;
    }

    const double priceRange = std::max(1e-6, maxP - minP);
    const double yScale = (area.height() / priceRange) * m_verticalScale;
    const double yOffset = m_verticalPan * area.height();

    drawGridAndAxes(p, area, startIdx, endIdx, minP, maxP, yScale, yOffset);
    drawCandles(p, area, startIdx, endIdx, minP, maxP, yScale, yOffset);
    drawTradeMarkers(p, area, startIdx, endIdx, minP, yScale, yOffset);
    drawLastPrice(p, area, minP, yScale, yOffset);
    drawCrosshair(p, area, startIdx, endIdx, minP, yScale, yOffset);

    if (m_followTail && !m_panning) {
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(palette.liveBadgeBackground);
        const QRect badge(width() - 70, height() - 34, 56, 22);
        p.drawRoundedRect(badge, 8, 8);
        p.setPen(palette.liveBadgeText);
        QFont f = font();
        f.setPointSizeF(f.pointSizeF() * 0.9);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.drawText(badge, Qt::AlignCenter, tr("LIVE"));
        p.restore();
    }
}

QRect ChartWidget::chartRect() const
{
    QRect area = rect();
    area.adjust(m_chartMargins.left(), m_chartMargins.top(),
                -m_chartMargins.right(), -m_chartMargins.bottom());
    if (area.width() <= 0 || area.height() <= 0) {
        area = QRect(m_chartMargins.left(), m_chartMargins.top(), 1, 1);
    }
    return area;
}

int ChartWidget::indexAtX(int x, const QRect &area) const
{
    const double rel = (static_cast<double>(x) - static_cast<double>(area.left()))
                           / std::max(1.0, static_cast<double>(pitch()));
    const int idx = static_cast<int>(std::floor(m_viewStart + rel + 0.5));
    return std::clamp(idx, 0, std::max(0, total() - 1));
}

double ChartWidget::yToPrice(int y, double minPrice,
                             const QRect &area, double yScale, double yOffset) const
{
    return minPrice + ((static_cast<double>(area.bottom()) - y - yOffset) / yScale);
}

void ChartWidget::drawCandles(QPainter &p, const QRect &area,
                              int startIdx, int endIdx,
                              double minP, double maxP,
                              double yScale, double yOffset)
{
    Q_UNUSED(maxP);
    const ChartColors palette = colorsForTheme(m_theme);
    const int pxPitch = pitch();
    const int baseX = area.left();
    const int maxX = area.right();

    p.save();
    p.setClipRect(area);
    p.setRenderHint(QPainter::Antialiasing, false);

    for (int i = startIdx; i < endIdx; ++i) {
        const Candle &c = m_candles[i];
        const double rel = static_cast<double>(i) - m_viewStart;
        const int x = baseX + static_cast<int>(rel * pxPitch);
        if (x > maxX + m_candleWidth)
            continue;

        const double yO = priceToY(c.open,  minP, area, yScale, yOffset);
        const double yC = priceToY(c.close, minP, area, yScale, yOffset);
        const double yH = priceToY(c.high,  minP, area, yScale, yOffset);
        const double yL = priceToY(c.low,   minP, area, yScale, yOffset);

        const bool up = c.close >= c.open;
        const QColor body = up ? palette.candleUp : palette.candleDown;
        const QColor wick = up ? palette.wickUp : palette.wickDown;

        p.setPen(QPen(wick, 1));
        const int midX = x + m_candleWidth / 2;
        p.drawLine(midX, static_cast<int>(yH), midX, static_cast<int>(yL));

        p.setBrush(body);
        const int bodyTop = static_cast<int>(std::min(yO, yC));
        int bodyHeight = static_cast<int>(std::fabs(yC - yO));
        if (bodyHeight < 1) bodyHeight = 1;
        QRect bodyRect(x, bodyTop, m_candleWidth, bodyHeight);
        bodyRect = bodyRect.intersected(area);
        p.drawRect(bodyRect);
    }

    p.restore();
}

void ChartWidget::wheelEvent(QWheelEvent *e)
{
    const bool ctrl = e->modifiers() & Qt::ControlModifier;
    const double steps = e->angleDelta().y() / 120.0;

    if (ctrl) {
        m_verticalScale *= (1.0 + steps * 0.1);
        m_verticalScale = std::clamp(m_verticalScale, 0.5, 3.0);
    } else {
        const double oldVisible = m_visibleCount;
        m_scale *= (1.0 + steps * 0.1);
        m_scale = std::clamp(m_scale, 0.5, 4.0);
        m_candleWidth = std::max(3, static_cast<int>(6 * m_scale));

        refreshVisibleFromWidth();
        const double oldRight = m_viewStart + oldVisible;
        m_viewStart = oldRight - m_visibleCount;

        if (m_followTail) {
            const double rightEdge = static_cast<double>(total());
            m_viewStart = std::max(0.0, rightEdge - m_visibleCount);
        }
    }

    m_followTail = !m_panning && latestVisible();
    clampView();
    update();
}

void ChartWidget::mousePressEvent(QMouseEvent *e)
{
    m_lastMousePos = e->pos();
    m_panning = true;
    m_followTail = false;
    setCursor(Qt::ClosedHandCursor);
}

void ChartWidget::mouseMoveEvent(QMouseEvent *e)
{
    m_hoverPos = e->pos();
    m_crosshairActive = chartRect().contains(m_hoverPos);

    if (!m_panning) {
        update();
        return;
    }
    const int dx = e->pos().x() - m_lastMousePos.x();
    const int dy = e->pos().y() - m_lastMousePos.y();
    const double pxPerCandle = std::max(1.0, static_cast<double>(pitch()));
    m_viewStart -= dx / pxPerCandle;
    m_verticalPan -= dy / static_cast<double>(std::max(1, chartRect().height()));
    m_verticalPan = std::clamp(m_verticalPan, -1.0, 1.0);
    clampView();
    m_lastMousePos = e->pos();
    update();
}

void ChartWidget::mouseReleaseEvent(QMouseEvent *)
{
    m_panning = false;
    m_followTail = latestVisible();
    unsetCursor();
}

void ChartWidget::clearCandles()
{
    m_candles.clear();
    m_markers.clear();
    m_viewStart = 0.0;
    m_followTail = true;
    m_verticalPan = 0.0;
    m_verticalScale = 1.0;
    m_crosshairActive = false;
    m_symbol.clear();
    update();
}

void ChartWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    refreshVisibleFromWidth();
    clampView();
}

void ChartWidget::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    m_crosshairActive = false;
    update();
}

double ChartWidget::priceToY(double price, double minPrice,
                             const QRect &area, double yScale, double yOffset) const
{
    return area.bottom() - ((price - minPrice) * yScale) - yOffset;
}

void ChartWidget::drawGridAndAxes(QPainter &p, const QRect &area,
                                  int startIdx, int endIdx,
                                  double minPrice, double maxPrice,
                                  double yScale, double yOffset)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    const ChartColors palette = colorsForTheme(m_theme);

    const double visibleMin = minPrice - (yOffset / yScale);
    const double visibleMax = minPrice + ((area.height() - yOffset) / yScale);
    const double priceSpan = visibleMax - visibleMin;

    const double priceStep = niceStep(priceSpan / 6.0);
    const double firstLevel = std::floor(visibleMin / priceStep) * priceStep;

    QPen gridPen(palette.gridLine);
    gridPen.setStyle(Qt::SolidLine);
    p.setPen(gridPen);

    QFont labelFont = font();
    labelFont.setPointSizeF(labelFont.pointSizeF() * 0.9);
    p.setFont(labelFont);
    const QFontMetrics fm(labelFont);

    auto formatPrice = [&](double value) -> QString {
        const int decimals = (priceStep < 1.0) ? 4 : 2;
        return QString::number(value, 'f', decimals);
    };

    for (double level = firstLevel; level <= visibleMax + priceStep; level += priceStep) {
        const double y = priceToY(level, minPrice, area, yScale, yOffset);
        if (y < area.top() - 1 || y > area.bottom() + 1)
            continue;
        p.drawLine(area.left(), static_cast<int>(y), area.right(), static_cast<int>(y));

        const QString labelText = formatPrice(level);
        const int h = fm.height();
        QRect labelRect(area.right() + 8, static_cast<int>(y) - (h / 2),
                        m_chartMargins.right() - 12, h);
        p.setPen(palette.axisText);
        p.drawText(labelRect, Qt::AlignRight | Qt::AlignVCenter, labelText);
    }

    // chart border
    p.setPen(palette.axisBorder);
    p.drawRect(area);

    // time axis
    const int visibleCount = std::max(1, endIdx - startIdx);
    const int pxPitch = pitch();
    const int baseX = area.left();
    const int approxLabelW = fm.horizontalAdvance(QStringLiteral("MMM d hh:mm")) + 18;
    const int desiredPxStep = std::max(approxLabelW, area.width() / 6);
    const int step = std::max(1, desiredPxStep / std::max(1, pxPitch));

    QDateTime firstTs;
    QDateTime lastTs;
    for (int i = startIdx; i < endIdx; ++i) {
        const QDateTime ts = m_candles[i].timestamp;
        if (!ts.isValid())
            continue;
        if (!firstTs.isValid())
            firstTs = ts;
        lastTs = ts;
    }
    const qint64 spanSeconds = (firstTs.isValid() && lastTs.isValid())
                                   ? std::max<qint64>(1, firstTs.secsTo(lastTs))
                                   : 0;
    auto formatTimestamp = [spanSeconds](const QDateTime &utc) -> QString {
        if (!utc.isValid())
            return QString();
        const QDateTime local = utc.toLocalTime();
        if (spanSeconds < 3600) {
            return local.toString("hh:mm:ss");
        } else if (spanSeconds < 86400) {
            return local.toString("hh:mm");
        } else if (spanSeconds < 86400 * 7) {
            return local.toString("MMM d hh:mm");
        } else if (spanSeconds < 86400 * 30) {
            return local.toString("MMM d");
        }
        return local.toString("MMM d, yyyy");
    };

    const int timeLabelW = std::min(140, std::max(80, desiredPxStep));
    int lastLabelRight = std::numeric_limits<int>::min();
    for (int i = startIdx; i < endIdx; i += step) {
        const double rel = static_cast<double>(i) - m_viewStart;
        const int x = baseX + static_cast<int>(rel * pxPitch);
        if (x < area.left() || x > area.right())
            continue;

        const int left = x - (timeLabelW / 2);
        const int right = left + timeLabelW;
        if (left <= lastLabelRight)
            continue;

        p.setPen(palette.gridLine);
        p.drawLine(x, area.top(), x, area.bottom());

        const Candle &c = m_candles[i];
        QString text = formatTimestamp(c.timestamp);
        if (text.isEmpty()) {
            text = QString::number(i);
        }

        QRect textRect(left, area.bottom() + 8, timeLabelW, m_chartMargins.bottom() - 16);
        p.setPen(palette.axisText);
        p.drawText(textRect, Qt::AlignHCenter | Qt::AlignTop, text);
        lastLabelRight = right;
    }

    p.restore();
}

void ChartWidget::drawLastPrice(QPainter &p, const QRect &area,
                                double minPrice, double yScale, double yOffset) const
{
    if (m_candles.isEmpty())
        return;

    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setClipRect(area.adjusted(-2, -2, m_chartMargins.right(), 2));

    const ChartColors palette = colorsForTheme(m_theme);
    const double last = m_candles.last().close;
    const double y = priceToY(last, minPrice, area, yScale, yOffset);
    if (y < area.top() - 1 || y > area.bottom() + 1) {
        p.restore();
        return;
    }

    QPen pen(palette.lastPriceLine);
    pen.setStyle(Qt::DashLine);
    pen.setWidthF(1.0);
    p.setPen(pen);
    p.drawLine(area.left(), static_cast<int>(y), area.right(), static_cast<int>(y));

    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.9);
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    const QFontMetrics fm(f);

    const QString text = QString::number(last, 'f', last < 1.0 ? 4 : 2);
    const int padX = 8;
    const int padY = 4;
    const QSize boxSize(fm.horizontalAdvance(text) + padX * 2, fm.height() + padY * 2);
    QRect box(area.right() + 8,
              static_cast<int>(y) - boxSize.height() / 2,
              m_chartMargins.right() - 12,
              boxSize.height());
    box.setWidth(std::min(box.width(), boxSize.width()));

    QRect rounded = box.adjusted(0, 0, -1, -1);
    p.setPen(Qt::NoPen);
    p.setBrush(palette.overlayBackground);
    p.drawRoundedRect(rounded, 8, 8);
    p.setPen(palette.overlayText);
    p.drawText(rounded.adjusted(padX, padY, -padX, -padY), Qt::AlignLeft | Qt::AlignVCenter, text);

    p.restore();
}

void ChartWidget::drawCrosshair(QPainter &p, const QRect &area,
                                int startIdx, int endIdx,
                                double minPrice, double yScale, double yOffset) const
{
    if (!m_crosshairActive || !area.contains(m_hoverPos) || m_candles.isEmpty())
        return;

    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setClipRect(area.adjusted(-2, -2, m_chartMargins.right(), m_chartMargins.bottom()));

    const ChartColors palette = colorsForTheme(m_theme);

    const int idx = indexAtX(m_hoverPos.x(), area);
    if (idx < startIdx || idx >= endIdx) {
        p.restore();
        return;
    }

    const int pxPitch = pitch();
    const double rel = static_cast<double>(idx) - m_viewStart;
    const int x = area.left() + static_cast<int>(rel * pxPitch) + (m_candleWidth / 2);
    const int y = std::clamp(m_hoverPos.y(), area.top(), area.bottom());

    QPen pen(palette.crosshair);
    pen.setStyle(Qt::DashLine);
    pen.setWidthF(1.0);
    p.setPen(pen);
    p.drawLine(area.left(), y, area.right(), y);
    p.drawLine(x, area.top(), x, area.bottom());

    const Candle &c = m_candles[idx];
    const double hoverPrice = yToPrice(y, minPrice, area, yScale, yOffset);

    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.9);
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    const QFontMetrics fm(f);

    const QString priceText = QString::number(hoverPrice, 'f', hoverPrice < 1.0 ? 4 : 2);
    const int padX = 8;
    const int padY = 4;

    const QSize priceSize(fm.horizontalAdvance(priceText) + padX * 2, fm.height() + padY * 2);
    QRect priceBox(area.right() + 8,
                   y - priceSize.height() / 2,
                   m_chartMargins.right() - 12,
                   priceSize.height());
    priceBox.setWidth(std::min(priceBox.width(), priceSize.width()));

    p.setPen(Qt::NoPen);
    p.setBrush(palette.overlayBackground);
    p.drawRoundedRect(priceBox.adjusted(0, 0, -1, -1), 8, 8);
    p.setPen(palette.overlayText);
    p.drawText(priceBox.adjusted(padX, padY, -padX, -padY), Qt::AlignLeft | Qt::AlignVCenter, priceText);

    QString timeText = c.timestamp.isValid() ? c.timestamp.toLocalTime().toString("yyyy-MM-dd HH:mm")
                                            : QString::number(idx);
    const QSize timeSize(fm.horizontalAdvance(timeText) + padX * 2, fm.height() + padY * 2);
    QRect timeBox(x - (timeSize.width() / 2),
                  area.bottom() + 8,
                  timeSize.width(),
                  timeSize.height());
    timeBox = timeBox.intersected(QRect(area.left(), area.bottom() + 2, area.width(), m_chartMargins.bottom() - 4));
    if (!timeBox.isEmpty()) {
        p.setPen(Qt::NoPen);
        p.setBrush(palette.overlayBackground);
        p.drawRoundedRect(timeBox.adjusted(0, 0, -1, -1), 8, 8);
        p.setPen(palette.overlayText);
        p.drawText(timeBox.adjusted(padX, padY, -padX, -padY), Qt::AlignCenter, timeText);
    }

    QString header = m_symbol.isEmpty() ? QString() : (m_symbol + QLatin1Char(' '));
    const QString ohlc = QStringLiteral("O %1  H %2  L %3  C %4")
                             .arg(QString::number(c.open, 'f', c.open < 1.0 ? 4 : 2),
                                  QString::number(c.high, 'f', c.high < 1.0 ? 4 : 2),
                                  QString::number(c.low, 'f', c.low < 1.0 ? 4 : 2),
                                  QString::number(c.close, 'f', c.close < 1.0 ? 4 : 2));
    const QString info = header + ohlc;
    const QSize infoSize(fm.horizontalAdvance(info) + padX * 2, fm.height() + padY * 2);
    QRect infoBox(area.left() + 10, area.top() + 10, infoSize.width(), infoSize.height());
    p.setPen(Qt::NoPen);
    p.setBrush(palette.overlayBackground);
    p.drawRoundedRect(infoBox.adjusted(0, 0, -1, -1), 10, 10);
    p.setPen(palette.overlayText);
    p.drawText(infoBox.adjusted(padX, padY, -padX, -padY), Qt::AlignLeft | Qt::AlignVCenter, info);

    p.restore();
}

void ChartWidget::drawTradeMarkers(QPainter &p, const QRect &area,
                                   int startIdx, int endIdx,
                                   double minPrice, double yScale,
                                   double yOffset)
{
    if (m_markers.isEmpty())
        return;

    p.save();
    p.setClipRect(area);
    p.setRenderHint(QPainter::Antialiasing, true);
    for (const TradeMarker &marker : m_markers) {
        if (marker.index < startIdx || marker.index >= endIdx)
            continue;

        const double rel = static_cast<double>(marker.index) - m_viewStart;
        const int x = area.left() + static_cast<int>(rel * pitch()) + (m_candleWidth / 2);
        const double y = priceToY(marker.price, minPrice, area, yScale, yOffset);
        const ChartColors palette = colorsForTheme(m_theme);
        const bool isBuy = marker.isBuy;
        const QColor color = isBuy ? palette.candleUp : palette.candleDown;
        const QColor outline = isBuy ? palette.wickUp : palette.wickDown;

        QPolygon poly;
        const int size = 8;
        if (isBuy) {
            poly << QPoint(x, static_cast<int>(y) - size)
                 << QPoint(x - size, static_cast<int>(y) + size)
                 << QPoint(x + size, static_cast<int>(y) + size);
        } else {
            poly << QPoint(x, static_cast<int>(y) + size)
                 << QPoint(x - size, static_cast<int>(y) - size)
                 << QPoint(x + size, static_cast<int>(y) - size);
        }
        p.setBrush(color);
        p.setPen(QPen(outline, 1));
        p.drawPolygon(poly);
    }
    p.restore();
}

double ChartWidget::niceStep(double rawStep) const
{
    if (rawStep <= 0.0)
        return 1.0;

    const double exponent = std::floor(std::log10(rawStep));
    const double fraction = rawStep / std::pow(10.0, exponent);
    double niceFraction;
    if (fraction < 1.5) niceFraction = 1.0;
    else if (fraction < 3.0) niceFraction = 2.0;
    else if (fraction < 7.0) niceFraction = 5.0;
    else niceFraction = 10.0;
    return niceFraction * std::pow(10.0, exponent);
}

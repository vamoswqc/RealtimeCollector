#include "temperaturechart.h"
#include "collector.h"

#include <QPainter>
#include <QPolygonF>
#include <QtGlobal>
#include <algorithm>
#include <limits>

TemperatureChart::TemperatureChart(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(190);
}

void TemperatureChart::appendSample(const WeatherSample &sample)
{
    if (!sample.collectedAt.isValid() || !qIsFinite(sample.temperature))
        return;
    const QPointF point(sample.collectedAt.toMSecsSinceEpoch(), sample.temperature);
    auto &series = seriesByCity_[sample.city];
    const auto position = std::upper_bound(series.begin(), series.end(), point.x(),
        [](qreal time, const QPointF &existing) { return time < existing.x(); });
    series.insert(position, point);
    update();
}

void TemperatureChart::clear()
{
    seriesByCity_.clear();
    update();
}

void TemperatureChart::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), palette().base());
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(palette().text().color());
    if (seriesByCity_.isEmpty()) {
        painter.drawText(rect(), Qt::AlignCenter, tr("当前筛选条件下没有温度记录"));
        return;
    }

    qreal first = std::numeric_limits<qreal>::max();
    qreal last = std::numeric_limits<qreal>::lowest();
    qreal minimum = first;
    qreal maximum = last;
    for (const auto &series : seriesByCity_) {
        first = qMin(first, series.first().x());
        last = qMax(last, series.last().x());
        for (const auto &point : series) {
            minimum = qMin(minimum, point.y());
            maximum = qMax(maximum, point.y());
        }
    }
    const bool singleTime = first == last;
    const qreal pad = qMax(qreal(0.5), (maximum - minimum) * 0.1);
    minimum -= pad;
    maximum += pad;

    const QFontMetrics metrics(painter.font());
    const int precision = maximum - minimum < 4 ? 2 : 1;
    const qreal left = qMax(56, qMax(metrics.horizontalAdvance(QString::number(minimum, 'f', precision)),
                                   metrics.horizontalAdvance(QString::number(maximum, 'f', precision))) + 18);
    const QRectF plot(left, 34, width() - left - 24, height() - 84);
    if (plot.width() < 120 || plot.height() < 55)
        return;
    const QColor textColor = palette().text().color();
    const QColor gridColor = palette().midlight().color();
    const auto metricTitle = tr("温度 (°C)");
    const int metricTitleWidth = metrics.horizontalAdvance(metricTitle);
    painter.drawText(QRectF(8, 4, metricTitleWidth + 4, 22),
                     Qt::AlignLeft | Qt::AlignVCenter, metricTitle);

    for (int tick = 0; tick <= 4; ++tick) {
        const qreal ratio = tick / 4.0;
        const qreal y = plot.bottom() - plot.height() * ratio;
        painter.setPen(gridColor);
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        painter.setPen(textColor);
        painter.drawText(QRectF(2, y - 9, plot.left() - 9, 18), Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(minimum + (maximum - minimum) * ratio, 'f', precision));
    }
    painter.drawLine(plot.bottomLeft(), plot.bottomRight());
    painter.drawLine(plot.bottomLeft(), plot.topLeft());

    const auto firstTime = QDateTime::fromMSecsSinceEpoch(qint64(first));
    const auto lastTime = QDateTime::fromMSecsSinceEpoch(qint64(last));
    const QString timeFormat = firstTime.date() == lastTime.date() ? QStringLiteral("HH:mm:ss")
                                                                  : QStringLiteral("MM-dd HH:mm");
    const int tickCount = singleTime ? 1 : qBound(2, int(plot.width() / 120), 5);
    for (int tick = 0; tick < tickCount; ++tick) {
        const qreal ratio = singleTime ? 0.5 : qreal(tick) / (tickCount - 1);
        const qreal x = plot.left() + plot.width() * ratio;
        const auto date = QDateTime::fromMSecsSinceEpoch(qint64(first + (last - first) * ratio));
        const auto label = date.toString(timeFormat);
        const qreal labelWidth = metrics.horizontalAdvance(label) + 6;
        const qreal labelX = qBound(qreal(0), x - labelWidth / 2, width() - labelWidth);
        painter.drawLine(QPointF(x, plot.bottom()), QPointF(x, plot.bottom() + 4));
        painter.drawText(QRectF(labelX, plot.bottom() + 6, labelWidth, 18), Qt::AlignCenter, label);
    }
    painter.drawText(QRectF(plot.left(), plot.bottom() + 26, plot.width(), 18), Qt::AlignCenter,
                     firstTime.date() == lastTime.date()
                        ? tr("采集时间（%1）").arg(firstTime.date().toString(Qt::ISODate))
                        : tr("采集时间"));

    const QColor colors[]{QColor(32, 101, 181), QColor(204, 93, 33), QColor(25, 133, 100),
                          QColor(127, 80, 173)};
    int colorIndex = 0;
    qreal legendX = qMax(plot.left() + 38, qreal(metricTitleWidth + 24));
    for (auto it = seriesByCity_.cbegin(); it != seriesByCity_.cend(); ++it) {
        const auto color = colors[colorIndex++ % 4];
        const auto &series = it.value();
        QPolygonF points;
        points.reserve(series.size());
        for (const auto &point : series) {
            const qreal x = singleTime ? plot.center().x() : plot.left() + plot.width() * (point.x() - first) / (last - first);
            const qreal y = plot.bottom() - plot.height() * (point.y() - minimum) / (maximum - minimum);
            points.append(QPointF(x, y));
        }
        painter.setPen(QPen(color, 2));
        painter.drawPolyline(points);
        if (points.size() <= 40) {
            painter.setBrush(color);
            for (const auto &point : points)
                painter.drawEllipse(point, 2.5, 2.5);
        }

        const int legendWidth = metrics.horizontalAdvance(it.key()) + 34;
        if (legendX + legendWidth < width()) {
            painter.drawLine(QPointF(legendX, 15), QPointF(legendX + 14, 15));
            painter.setPen(textColor);
            painter.drawText(QRectF(legendX + 18, 4, legendWidth - 18, 22),
                             Qt::AlignLeft | Qt::AlignVCenter, it.key());
            legendX += legendWidth;
        }
    }
}

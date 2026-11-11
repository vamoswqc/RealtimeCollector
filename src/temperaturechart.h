#pragma once

#include <QMap>
#include <QPointF>
#include <QVector>
#include <QWidget>

struct WeatherSample;

class TemperatureChart : public QWidget
{
public:
    explicit TemperatureChart(QWidget *parent = nullptr);
    void appendSample(const WeatherSample &sample);
    void clear();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QMap<QString, QVector<QPointF>> seriesByCity_;
};

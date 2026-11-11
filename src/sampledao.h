#pragma once

#include "collector.h"

#include <QVector>

struct SampleFilter
{
    QString city;
    QDate from;
    QDate to;
    QString status;

    bool matches(const WeatherSample &sample) const;
};

Q_DECLARE_METATYPE(SampleFilter)

class SampleDao : public QObject
{
    Q_OBJECT

public:
    explicit SampleDao(const QString &databasePath);
    ~SampleDao() override;

public slots:
    void initialize();
    void insertSample(WeatherSample sample);
    void insertManualSample(WeatherSample sample);
    void querySamples(const SampleFilter &filter, bool reportEmpty);
    void updateSample(const WeatherSample &sample);
    void deleteSample(qint64 id);
    void changeDatabase(const QString &path, const SampleFilter &filter);
    void close();

signals:
    void databaseReady(const QVector<WeatherSample> &samples);
    void databaseOpenFailed(const QString &error);
    void sampleInserted(const WeatherSample &sample);
    void queryFinished(const QVector<WeatherSample> &samples, const SampleFilter &filter, bool reportEmpty);
    void recordsChanged();
    void operationFailed(const QString &error);
    void databaseChanged(const QString &path, const QVector<WeatherSample> &samples, const SampleFilter &filter);
    void databaseChangeFailed(const QString &error, bool previousDatabaseAvailable);
    void logMessage(const QString &message);

private:
    bool openDatabase(QString &error);
    bool loadSamples(const SampleFilter &filter, QVector<WeatherSample> &samples, QString &error);
    void writeSample(WeatherSample sample, bool manual);
    QString databasePath_;
    bool connectionAdded_ = false;
};

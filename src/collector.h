#pragma once

#include <QDateTime>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>
#include <QUrl>

class QNetworkReply;

struct WeatherSample
{
    qint64 id = 0;
    QUrl source;
    QString city;
    QString cityCode;
    double temperature = 0;
    double humidity = 0;
    QString windDirection;
    QString windForce;
    QDateTime collectedAt;
    QString status = QStringLiteral("OK");
};

Q_DECLARE_METATYPE(WeatherSample)

class Collector : public QObject
{
    Q_OBJECT

public:
    explicit Collector(QObject *parent = nullptr);
    void configure(const QUrl &url, const QString &cityCode, int seconds);
    void start();
    void stop();
    void collectNow();

signals:
    void sampleReady(const WeatherSample &sample);
    void logMessage(const QString &message);
    void stateChanged(bool active, const QString &state);

private:
    bool isActive() const;
    void requestSample();
    void replyFinished();
    void retryOrStop(const QString &reason);
    void finishRound();
    void cancelPending();

    QNetworkAccessManager network_;
    QTimer intervalTimer_;
    QTimer retryTimer_;
    QTimer timeoutTimer_;
    QNetworkReply *reply_ = nullptr;
    QUrl url_;
    QString cityCode_;
    int retryCount_ = 0;
    bool continuous_ = false;
    bool oneShot_ = false;
    bool timedOut_ = false;
};

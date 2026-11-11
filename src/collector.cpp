#include "collector.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QtGlobal>

namespace {
constexpr int RetryDelayMs[] = {1000, 2000, 4000};
constexpr int MaxRetries = 3;
constexpr int RequestTimeoutMs = 10000;

QString fieldText(const QJsonValue &value)
{
    if (value.isString())
        return value.toString().trimmed();
    if (value.isDouble())
        return QString::number(value.toDouble(), 'g', 15);
    return {};
}

bool parseWeather(const QByteArray &body, const QString &cityCode, WeatherSample &sample)
{
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(body, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return false;

    const auto node = document.object().value(QStringLiteral("weatherinfo"));
    if (!node.isObject())
        return false;
    const auto weather = node.toObject();
    sample.city = fieldText(weather.value(QStringLiteral("city")));
    sample.cityCode = fieldText(weather.value(QStringLiteral("cityid")));
    sample.windDirection = fieldText(weather.value(QStringLiteral("WD")));
    sample.windForce = fieldText(weather.value(QStringLiteral("WS")));

    bool validTemperature = false;
    bool validHumidity = false;
    sample.temperature = fieldText(weather.value(QStringLiteral("temp"))).toDouble(&validTemperature);
    QString humidity = fieldText(weather.value(QStringLiteral("SD")));
    if (humidity.endsWith('%'))
        humidity.chop(1);
    sample.humidity = humidity.toDouble(&validHumidity);

    return !sample.city.isEmpty() && sample.cityCode == cityCode
        && !sample.windDirection.isEmpty() && !sample.windForce.isEmpty()
        && validTemperature && qIsFinite(sample.temperature)
        && validHumidity && sample.humidity >= 0 && sample.humidity <= 100;
}
}

Collector::Collector(QObject *parent) : QObject(parent)
{
    intervalTimer_.setInterval(60000);
    retryTimer_.setSingleShot(true);
    retryTimer_.setTimerType(Qt::PreciseTimer);
    timeoutTimer_.setSingleShot(true);
    timeoutTimer_.setInterval(RequestTimeoutMs);
    connect(&intervalTimer_, &QTimer::timeout, this, &Collector::requestSample);
    connect(&retryTimer_, &QTimer::timeout, this, &Collector::requestSample);
    connect(&timeoutTimer_, &QTimer::timeout, this, [this] {
        if (reply_) {
            timedOut_ = true;
            reply_->abort();
        }
    });
}

void Collector::configure(const QUrl &url, const QString &cityCode, int seconds)
{
    const bool sourceChanged = url_ != url || cityCode_ != cityCode;
    url_ = url;
    cityCode_ = cityCode;
    const int interval = seconds * 1000;
    if (intervalTimer_.interval() != interval)
        intervalTimer_.setInterval(interval);
    if (sourceChanged && isActive()) {
        cancelPending();
        emit stateChanged(true, tr("采集中"));
        requestSample();
    }
}

bool Collector::isActive() const
{
    return continuous_ || oneShot_;
}

void Collector::start()
{
    if (isActive())
        return;
    continuous_ = true;
    intervalTimer_.start();
    emit stateChanged(true, tr("采集中"));
    emit logMessage(tr("启动定时采集，间隔 %1 秒。").arg(intervalTimer_.interval() / 1000));
    requestSample();
}

void Collector::stop()
{
    if (!isActive())
        return;
    continuous_ = false;
    oneShot_ = false;
    intervalTimer_.stop();
    cancelPending();
    emit stateChanged(false, tr("已停止"));
    emit logMessage(tr("停止采集。"));
}

void Collector::collectNow()
{
    if (reply_ || retryTimer_.isActive()) {
        emit logMessage(tr("已有采集请求或重试在进行。"));
        return;
    }
    if (!continuous_) {
        oneShot_ = true;
        emit stateChanged(true, tr("采集中"));
    }
    emit logMessage(tr("立即采集。"));
    requestSample();
}

void Collector::requestSample()
{
    if (!isActive() || reply_ || retryTimer_.isActive())
        return;

    QNetworkRequest request(url_);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("RealtimeCollector/1.0"));
    timedOut_ = false;
    reply_ = network_.get(request);
    connect(reply_, &QNetworkReply::finished, this, &Collector::replyFinished);
    timeoutTimer_.start();
}

void Collector::replyFinished()
{
    timeoutTimer_.stop();
    auto *finished = reply_;
    reply_ = nullptr;
    finished->deleteLater();
    if (finished->error() != QNetworkReply::NoError) {
        retryOrStop(timedOut_ ? tr("请求超时") : finished->errorString());
        return;
    }

    WeatherSample sample;
    sample.source = finished->url();
    sample.collectedAt = QDateTime::currentDateTime();
    if (!parseWeather(finished->readAll(), cityCode_, sample)) {
        emit logMessage(tr("PARSE_ERR：响应中缺少有效天气字段，等待下一轮。"));
        finishRound();
        return;
    }

    emit sampleReady(sample);
    emit logMessage(tr("采集成功：%1 %2℃ 湿度 %3% %4 %5")
                        .arg(sample.city, QString::number(sample.temperature), QString::number(sample.humidity),
                             sample.windDirection, sample.windForce));
    finishRound();
}

void Collector::retryOrStop(const QString &reason)
{
    if (retryCount_ == MaxRetries) {
        emit logMessage(tr("采集失败：%1。已重试 3 次，停止采集。").arg(reason));
        stop();
        return;
    }
    const int delay = RetryDelayMs[retryCount_++];
    const auto state = tr("重试中 %1/3").arg(retryCount_);
    emit stateChanged(true, state);
    emit logMessage(tr("采集失败：%1；%2，%3 秒后尝试。").arg(reason, state).arg(delay / 1000));
    retryTimer_.start(delay);
}

void Collector::finishRound()
{
    retryCount_ = 0;
    oneShot_ = false;
    emit stateChanged(continuous_, continuous_ ? tr("采集中") : tr("已停止"));
}

void Collector::cancelPending()
{
    retryTimer_.stop();
    timeoutTimer_.stop();
    retryCount_ = 0;
    if (reply_) {
        auto *pending = reply_;
        reply_ = nullptr;
        disconnect(pending, nullptr, this, nullptr);
        pending->abort();
        pending->deleteLater();
    }
}

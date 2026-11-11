#include "sampledao.h"

#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace {
const QString ConnectionName = QStringLiteral("weather-sample-writer");
const QString TimestampFormat = QStringLiteral("yyyy-MM-dd HH:mm:ss");

void bindSample(QSqlQuery &query, const WeatherSample &sample)
{
    query.bindValue(QStringLiteral(":source"), sample.source.toString(QUrl::RemoveUserInfo));
    query.bindValue(QStringLiteral(":city"), sample.city);
    query.bindValue(QStringLiteral(":city_code"), sample.cityCode);
    query.bindValue(QStringLiteral(":temp"), sample.temperature);
    query.bindValue(QStringLiteral(":humidity"), sample.humidity);
    query.bindValue(QStringLiteral(":direction"), sample.windDirection);
    query.bindValue(QStringLiteral(":force"), sample.windForce);
    query.bindValue(QStringLiteral(":collected_at"), sample.collectedAt.toString(TimestampFormat));
    query.bindValue(QStringLiteral(":status"), sample.status);
}
}

bool SampleFilter::matches(const WeatherSample &sample) const
{
    const auto date = sample.collectedAt.date();
    return (city.isEmpty() || city == sample.city)
        && (!from.isValid() || date >= from)
        && (!to.isValid() || date <= to)
        && (status.isEmpty() || status == sample.status);
}

SampleDao::SampleDao(const QString &databasePath) : databasePath_(databasePath)
{
}

SampleDao::~SampleDao()
{
    close();
}

bool SampleDao::openDatabase(QString &error)
{
    if (!connectionAdded_) {
        auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), ConnectionName);
        database.setDatabaseName(databasePath_);
        database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=1500"));
        connectionAdded_ = true;
    }

    auto database = QSqlDatabase::database(ConnectionName, false);
    if (database.isOpen())
        return true;
    if (!database.open()) {
        error = database.lastError().text();
        return false;
    }

    QFile schema(QStringLiteral(":/sql/t_sample.sql"));
    if (!schema.open(QIODevice::ReadOnly | QIODevice::Text)) {
        error = schema.errorString();
        database.close();
        return false;
    }
    const auto statements = QString::fromUtf8(schema.readAll());
    for (const QString &part : statements.split(';')) {
        const QString statement = part.trimmed();
        if (statement.isEmpty())
            continue;
        QSqlQuery query(database);
        if (!query.exec(statement)) {
            error = query.lastError().text();
            query.finish();
            database.close();
            return false;
        }
    }
    return true;
}

void SampleDao::initialize()
{
    QString error;
    QVector<WeatherSample> samples;
    if (!openDatabase(error) || !loadSamples({}, samples, error)) {
        emit logMessage(tr("DB_ERR：打开数据库失败：%1").arg(error));
        emit databaseOpenFailed(tr("数据库路径：%1\n%2").arg(databasePath_, error));
        return;
    }
    emit logMessage(tr("SQLite 已连接：%1，已有 %2 条记录。").arg(databasePath_).arg(samples.size()));
    emit databaseReady(samples);
}

bool SampleDao::loadSamples(const SampleFilter &filter, QVector<WeatherSample> &samples, QString &error)
{
    QSqlQuery query(QSqlDatabase::database(ConnectionName, false));
    if (!query.prepare(QStringLiteral("SELECT id, source, city, city_code, temp, humidity, "
                                      "wind_direction, wind_force, collected_at, status FROM t_sample "
                                      "WHERE collected_at >= :from AND collected_at <= :to "
                                      "AND (:cityAny = 1 OR city = :city) "
                                      "AND (:statusAny = 1 OR status = :status) ORDER BY id"))) {
        error = query.lastError().text();
        return false;
    }
    query.bindValue(QStringLiteral(":from"), filter.from.isValid()
                    ? filter.from.toString(Qt::ISODate) + QStringLiteral(" 00:00:00")
                    : QStringLiteral("0001-01-01 00:00:00"));
    query.bindValue(QStringLiteral(":to"), filter.to.isValid()
                    ? filter.to.toString(Qt::ISODate) + QStringLiteral(" 23:59:59")
                    : QStringLiteral("9999-12-31 23:59:59"));
    query.bindValue(QStringLiteral(":cityAny"), filter.city.isEmpty() ? 1 : 0);
    query.bindValue(QStringLiteral(":city"), filter.city);
    query.bindValue(QStringLiteral(":statusAny"), filter.status.isEmpty() ? 1 : 0);
    query.bindValue(QStringLiteral(":status"), filter.status);
    if (!query.exec()) {
        error = query.lastError().text();
        return false;
    }
    while (query.next()) {
        WeatherSample sample;
        sample.id = query.value(0).toLongLong();
        sample.source = QUrl(query.value(1).toString());
        sample.city = query.value(2).toString();
        sample.cityCode = query.value(3).toString();
        sample.temperature = query.value(4).toDouble();
        sample.humidity = query.value(5).toDouble();
        sample.windDirection = query.value(6).toString();
        sample.windForce = query.value(7).toString();
        sample.collectedAt = QDateTime::fromString(query.value(8).toString(), TimestampFormat);
        sample.status = query.value(9).toString();
        samples.append(sample);
    }
    return true;
}

void SampleDao::insertSample(WeatherSample sample)
{
    writeSample(sample, false);
}

void SampleDao::insertManualSample(WeatherSample sample)
{
    writeSample(sample, true);
}

void SampleDao::writeSample(WeatherSample sample, bool manual)
{
    const auto reportError = [this, manual](const QString &message) {
        emit logMessage(message);
        if (manual)
            emit operationFailed(message);
    };
    QString error;
    const bool reconnecting = !QSqlDatabase::database(ConnectionName, false).isOpen();
    if (!openDatabase(error)) {
        reportError(tr("DB_ERR：重连失败：%1").arg(error));
        return;
    }
    if (reconnecting)
        emit logMessage(tr("SQLite 已重新连接。"));

    auto database = QSqlDatabase::database(ConnectionName, false);
    if (!database.transaction()) {
        reportError(tr("DB_ERR：无法开启事务：%1").arg(database.lastError().text()));
        database.close();
        return;
    }

    {
        QSqlQuery query(database);
        if (!query.prepare(QStringLiteral(
                "INSERT INTO t_sample (source, city, city_code, temp, humidity, wind_direction, wind_force, "
                "collected_at, status) VALUES (:source, :city, :city_code, :temp, :humidity, :direction, "
                ":force, :collected_at, :status)"))) {
            error = query.lastError().text();
        } else {
            bindSample(query, sample);
            if (query.exec())
                sample.id = query.lastInsertId().toLongLong();
            else
                error = query.lastError().text();
        }
    }

    if (error.isEmpty() && !database.commit())
        error = database.lastError().text();
    if (!error.isEmpty()) {
        const bool rolledBack = database.rollback();
        reportError(tr("DB_ERR：%1；%2").arg(error, rolledBack ? tr("已回滚") : tr("回滚失败，关闭连接")));
        database.close();
        return;
    }
    emit logMessage((manual ? tr("补录成功：记录 #%1，%2。") : tr("入库成功：记录 #%1，%2。"))
                        .arg(sample.id).arg(sample.city));
    emit sampleInserted(sample);
}

void SampleDao::querySamples(const SampleFilter &filter, bool reportEmpty)
{
    QString error;
    QVector<WeatherSample> samples;
    if (!openDatabase(error) || !loadSamples(filter, samples, error)) {
        emit operationFailed(tr("查询失败：%1").arg(error));
        return;
    }
    emit queryFinished(samples, filter, reportEmpty);
}

void SampleDao::updateSample(const WeatherSample &sample)
{
    QString error;
    if (!openDatabase(error)) {
        emit operationFailed(tr("修改失败：%1").arg(error));
        return;
    }
    QSqlQuery query(QSqlDatabase::database(ConnectionName, false));
    if (!query.prepare(QStringLiteral("UPDATE t_sample SET source=:source, city=:city, city_code=:city_code, "
                                      "temp=:temp, humidity=:humidity, wind_direction=:direction, wind_force=:force, "
                                      "collected_at=:collected_at, status=:status WHERE id=:id"))) {
        emit operationFailed(tr("修改失败：%1").arg(query.lastError().text()));
        return;
    }
    bindSample(query, sample);
    query.bindValue(QStringLiteral(":id"), sample.id);
    if (!query.exec() || query.numRowsAffected() != 1) {
        emit operationFailed(query.lastError().isValid() ? tr("修改失败：%1").arg(query.lastError().text())
                                                         : tr("修改失败：记录已不存在。"));
        return;
    }
    emit logMessage(tr("修改成功：记录 #%1。").arg(sample.id));
    emit recordsChanged();
}

void SampleDao::deleteSample(qint64 id)
{
    QString error;
    if (!openDatabase(error)) {
        emit operationFailed(tr("删除失败：%1").arg(error));
        return;
    }
    QSqlQuery query(QSqlDatabase::database(ConnectionName, false));
    if (!query.prepare(QStringLiteral("DELETE FROM t_sample WHERE id=:id"))) {
        emit operationFailed(tr("删除失败：%1").arg(query.lastError().text()));
        return;
    }
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec() || query.numRowsAffected() != 1) {
        emit operationFailed(query.lastError().isValid() ? tr("删除失败：%1").arg(query.lastError().text())
                                                         : tr("删除失败：记录已不存在。"));
        return;
    }
    emit logMessage(tr("删除成功：记录 #%1。").arg(id));
    emit recordsChanged();
}

void SampleDao::changeDatabase(const QString &path, const SampleFilter &filter)
{
    const QString previousPath = databasePath_;
    const auto selectFile = [this](const QString &file) {
        auto database = QSqlDatabase::database(ConnectionName, false);
        database.close();
        database.setDatabaseName(file);
        databasePath_ = file;
    };

    selectFile(path);
    QString error;
    QVector<WeatherSample> samples;
    if (!openDatabase(error) || !loadSamples(filter, samples, error)) {
        selectFile(previousPath);
        QString recoveryError;
        const bool restored = openDatabase(recoveryError);
        QString message = tr("无法切换到 %1\n%2").arg(path, error);
        if (!restored)
            message += tr("\n原数据库也无法连接：%1").arg(recoveryError);
        emit logMessage(tr("DB_ERR：切换数据库失败：%1").arg(error));
        emit databaseChangeFailed(message, restored);
        return;
    }
    emit logMessage(tr("已切换 SQLite：%1。").arg(path));
    emit databaseChanged(path, samples, filter);
}

void SampleDao::close()
{
    if (!connectionAdded_)
        return;
    QSqlDatabase::database(ConnectionName, false).close();
    QSqlDatabase::removeDatabase(ConnectionName);
    connectionAdded_ = false;
}

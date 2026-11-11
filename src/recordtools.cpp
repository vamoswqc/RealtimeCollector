#include "mainwindow.h"
#include "temperaturechart.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTableWidget>
#include <QtGlobal>

namespace {
const QString TimeFormat = QStringLiteral("yyyy-MM-dd HH:mm:ss");
const QStringList StatusValues{QStringLiteral("OK"), QStringLiteral("PARSE_ERR"), QStringLiteral("DB_ERR")};

bool readSample(const QStringList &values, WeatherSample &sample)
{
    sample.city = values.at(1);
    sample.cityCode = values.at(2);
    sample.source = QUrl(values.at(3), QUrl::StrictMode);
    bool temperatureOk = false;
    bool humidityOk = false;
    sample.temperature = values.at(4).toDouble(&temperatureOk);
    sample.humidity = values.at(5).toDouble(&humidityOk);
    sample.windDirection = values.at(6);
    sample.windForce = values.at(7);
    sample.collectedAt = QDateTime::fromString(values.at(8), TimeFormat);
    sample.status = values.at(9);

    static const QRegularExpression cityCodePattern(QStringLiteral("^[0-9]{9}$"));
    return !sample.city.isEmpty() && cityCodePattern.match(sample.cityCode).hasMatch()
        && sample.source.isValid() && !sample.source.host().isEmpty()
        && (sample.source.scheme() == QStringLiteral("http") || sample.source.scheme() == QStringLiteral("https"))
        && temperatureOk && qIsFinite(sample.temperature)
        && humidityOk && sample.humidity >= 0 && sample.humidity <= 100
        && !sample.windDirection.isEmpty() && !sample.windForce.isEmpty()
        && sample.collectedAt.isValid() && sample.collectedAt.toString(TimeFormat) == values.at(8)
        && StatusValues.contains(sample.status);
}

QString invalidRecordMessage()
{
    return QObject::tr("请填全字段。城市代码为 9 位数字，来源为 HTTP(S) 地址，温度和湿度填数字，"
                       "湿度在 0 到 100 之间，时间格式为 yyyy-MM-dd HH:mm:ss，"
                       "状态为 OK、PARSE_ERR 或 DB_ERR。");
}

QString csvCell(QString value)
{
    value.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QLatin1Char('"') + value + QLatin1Char('"');
}
}

void MainWindow::showQueryDialog()
{
    if (!databaseReady_) {
        QMessageBox::information(this, tr("查询天气数据"), tr("数据库尚未连接。"));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("组合查询"));
    auto *layout = new QFormLayout(&dialog);
    auto *city = new QLineEdit(activeFilter_.city, &dialog);
    auto *from = new QLineEdit(activeFilter_.from.toString(Qt::ISODate), &dialog);
    auto *to = new QLineEdit(activeFilter_.to.toString(Qt::ISODate), &dialog);
    from->setPlaceholderText(tr("yyyy-MM-dd，可留空"));
    to->setPlaceholderText(from->placeholderText());
    auto *status = new QComboBox(&dialog);
    status->addItem(tr("全部"), QString());
    for (const auto &value : StatusValues)
        status->addItem(value, value);
    status->setCurrentIndex(qMax(0, status->findData(activeFilter_.status)));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel |
                                         QDialogButtonBox::Reset, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("查询"));
    buttons->button(QDialogButtonBox::Reset)->setText(tr("清空条件"));
    layout->addRow(tr("城市"), city);
    layout->addRow(tr("开始日期"), from);
    layout->addRow(tr("结束日期"), to);
    layout->addRow(tr("状态"), status);
    layout->addRow(buttons);
    connect(buttons->button(QDialogButtonBox::Reset), &QPushButton::clicked, &dialog, [=] {
        city->clear();
        from->clear();
        to->clear();
        status->setCurrentIndex(0);
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto fromText = from->text().trimmed();
        const auto toText = to->text().trimmed();
        SampleFilter filter{city->text().trimmed(), QDate::fromString(fromText, Qt::ISODate),
                            QDate::fromString(toText, Qt::ISODate), status->currentData().toString()};
        if ((!fromText.isEmpty() && filter.from.toString(Qt::ISODate) != fromText)
            || (!toText.isEmpty() && filter.to.toString(Qt::ISODate) != toText)
            || (filter.from.isValid() && filter.to.isValid() && filter.from > filter.to)) {
            QMessageBox::warning(&dialog, tr("日期无效"), tr("请按 yyyy-MM-dd 填写，开始日期不能晚于结束日期。"));
            return;
        }
        requestSamples(filter, true);
        dialog.accept();
    });
    dialog.exec();
}

void MainWindow::requestSamples(const SampleFilter &filter, bool reportEmpty)
{
    requestedFilter_ = filter;
    QMetaObject::invokeMethod(dao_, [dao = dao_, filter, reportEmpty] {
        dao->querySamples(filter, reportEmpty);
    }, Qt::QueuedConnection);
}

void MainWindow::displaySamples(const QVector<WeatherSample> &samples, const SampleFilter &filter, bool reportEmpty)
{
    activeFilter_ = filter;
    records_->clearSelection();
    records_->setUpdatesEnabled(false);
    records_->setRowCount(0);
    temperatureChart_->clear();
    for (const auto &sample : samples)
        appendSample(sample);
    records_->setUpdatesEnabled(true);
    fillRecordFields();

    QStringList criteria;
    if (!filter.city.isEmpty())
        criteria << tr("城市 %1").arg(filter.city);
    if (filter.from.isValid())
        criteria << tr("从 %1").arg(filter.from.toString(Qt::ISODate));
    if (filter.to.isValid())
        criteria << tr("至 %1").arg(filter.to.toString(Qt::ISODate));
    if (!filter.status.isEmpty())
        criteria << tr("状态 %1").arg(filter.status);
    listBox_->setTitle(tr("天气数据列表（%1）").arg(criteria.isEmpty() ? tr("全部记录") : criteria.join(tr("，"))));
    if (reportEmpty && samples.isEmpty())
        QMessageBox::information(this, tr("查询天气数据"), tr("没有符合条件的记录。"));
}

void MainWindow::modifyRecord()
{
    if (!requireSelectedRecord())
        return;
    const int row = records_->selectedItems().first()->row();
    QStringList values;
    for (const auto *field : fields_)
        values.append(field->text().trimmed());
    WeatherSample sample;
    sample.id = recordText(row, 0).toLongLong();
    if (!readSample(values, sample)) {
        QMessageBox::warning(this, tr("修改记录"), invalidRecordMessage());
        return;
    }
    QMetaObject::invokeMethod(dao_, [dao = dao_, sample] { dao->updateSample(sample); }, Qt::QueuedConnection);
}

void MainWindow::removeRecord()
{
    if (!requireSelectedRecord())
        return;
    const int row = records_->selectedItems().first()->row();
    const qint64 id = recordText(row, 0).toLongLong();
    if (QMessageBox::question(this, tr("确认删除"), tr("确定删除记录 #%1 吗？").arg(id),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QMetaObject::invokeMethod(dao_, [dao = dao_, id] { dao->deleteSample(id); }, Qt::QueuedConnection);
}

void MainWindow::supplementRecord()
{
    if (!databaseReady_) {
        QMessageBox::information(this, tr("补录天气数据"), tr("数据库尚未连接。"));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("补录天气数据"));
    dialog.setMinimumWidth(510);
    auto *layout = new QFormLayout(&dialog);
    QList<QLineEdit *> editors;
    for (int column = 1; column < records_->columnCount(); ++column) {
        auto *editor = new QLineEdit(&dialog);
        editors.append(editor);
        layout->addRow(records_->horizontalHeaderItem(column)->text(), editor);
    }
    editors.at(1)->setText(cityCode_);
    editors.at(2)->setText(collectionUrl().toString(QUrl::RemoveUserInfo));
    editors.at(7)->setText(QDateTime::currentDateTime().toString(TimeFormat));
    editors.at(8)->setText(QStringLiteral("OK"));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    layout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        QStringList values{QString()};
        for (const auto *editor : editors)
            values.append(editor->text().trimmed());
        WeatherSample sample;
        if (!readSample(values, sample)) {
            QMessageBox::warning(&dialog, tr("补录天气数据"), invalidRecordMessage());
            return;
        }
        if (QMessageBox::question(&dialog, tr("确认补录"), tr("确认保存这条 %1 天气记录吗？").arg(sample.city),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        QMetaObject::invokeMethod(dao_, [dao = dao_, sample] { dao->insertManualSample(sample); }, Qt::QueuedConnection);
        dialog.accept();
    });
    dialog.exec();
}

void MainWindow::exportRecords()
{
    if (!records_->rowCount()) {
        QMessageBox::information(this, tr("导出天气数据"), tr("当前没有可导出的天气记录。"));
        return;
    }
    const QString fileName = QFileDialog::getSaveFileName(this, tr("导出天气数据"), QStringLiteral("天气数据.csv"),
                                                        tr("CSV 文件 (*.csv)"));
    if (fileName.isEmpty())
        return;
    QSaveFile file(fileName);
    bool ok = file.open(QIODevice::WriteOnly);
    if (ok) {
        const QByteArray bom("\xEF\xBB\xBF", 3);
        ok = file.write(bom) == bom.size();
        for (int row = -1; ok && row < records_->rowCount(); ++row) {
            QStringList cells;
            for (int column = 0; column < records_->columnCount(); ++column) {
                cells.append(csvCell(row < 0 ? records_->horizontalHeaderItem(column)->text()
                                             : recordText(row, column)));
            }
            const auto line = (cells.join(',') + QStringLiteral("\r\n")).toUtf8();
            ok = file.write(line) == line.size();
        }
    }
    if (!ok || !file.commit()) {
        QMessageBox::warning(this, tr("导出天气数据"), tr("保存失败：%1").arg(file.errorString()));
        return;
    }
    appendLog(tr("导出当前查询结果：%1 条。").arg(records_->rowCount()));
    QMessageBox::information(this, tr("导出天气数据"), tr("已导出 %1 条记录。").arg(records_->rowCount()));
}

void MainWindow::showStatistics()
{
    const int count = records_->rowCount();
    if (!count) {
        QMessageBox::information(this, tr("数据统计"), tr("当前没有可统计的天气记录。"));
        return;
    }

    double minimum = recordText(0, 4).toDouble();
    double maximum = minimum;
    double temperatureSum = 0;
    double humiditySum = 0;
    int success = 0;
    int parseErrors = 0;
    int databaseErrors = 0;
    for (int row = 0; row < count; ++row) {
        const double temperature = recordText(row, 4).toDouble();
        minimum = qMin(minimum, temperature);
        maximum = qMax(maximum, temperature);
        temperatureSum += temperature;
        humiditySum += recordText(row, 5).toDouble();
        const QString status = recordText(row, 9);
        success += status == QStringLiteral("OK");
        parseErrors += status == QStringLiteral("PARSE_ERR");
        databaseErrors += status == QStringLiteral("DB_ERR");
    }
    QMessageBox::information(this, tr("数据统计"),
        tr("当前筛选结果：%1 条\n平均温度：%2 ℃\n最高温度：%3 ℃\n最低温度：%4 ℃\n"
           "平均湿度：%5%\n成功：%6 条\n失败：%7 条（PARSE_ERR %8 条，DB_ERR %9 条）")
            .arg(count).arg(temperatureSum / count, 0, 'f', 2).arg(maximum, 0, 'f', 2)
            .arg(minimum, 0, 'f', 2).arg(humiditySum / count, 0, 'f', 2)
            .arg(success).arg(parseErrors + databaseErrors).arg(parseErrors).arg(databaseErrors));
}

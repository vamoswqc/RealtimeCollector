#include "mainwindow.h"
#include "collector.h"
#include "temperaturechart.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTableWidget>
#include <QTabWidget>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextEdit>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>

namespace {
const QString DefaultSource = QStringLiteral("https://www.weather.com.cn/data/sk/{city}.html");
const QString DefaultCityCode = QStringLiteral("101010100");

QUrl resolveSource(QString source, const QString &cityCode)
{
    return QUrl(source.replace(QStringLiteral("{city}"), cityCode), QUrl::StrictMode);
}
}

MainWindow::MainWindow(const QString &databasePath, QWidget *parent)
    : QMainWindow(parent), databasePath_(databasePath)
{
    setWindowTitle(QApplication::applicationName());
    resize(1180, 680);
    setMinimumSize(960, 580);

    auto *start = new QAction(style()->standardIcon(QStyle::SP_MediaPlay), tr("启动采集"), this);
    auto *stop = new QAction(style()->standardIcon(QStyle::SP_MediaStop), tr("停止采集"), this);
    auto *query = new QAction(style()->standardIcon(QStyle::SP_FileDialogContentsView), tr("查询天气数据"), this);
    auto *exportCsv = new QAction(style()->standardIcon(QStyle::SP_DialogSaveButton), tr("导出天气数据"), this);
    auto *statistics = new QAction(style()->standardIcon(QStyle::SP_FileDialogDetailedView), tr("数据统计"), this);
    auto *collectNow = new QAction(tr("立即采集"), this);
    auto *supplement = new QAction(tr("补录天气数据"), this);
    auto *settingsAction = new QAction(style()->standardIcon(QStyle::SP_FileDialogDetailedView), tr("参数设置"), this);
    start->setEnabled(false);
    collectNow->setEnabled(false);
    stop->setEnabled(false);

    auto *fileMenu = menuBar()->addMenu(tr("文件"));
    fileMenu->addAction(exportCsv);
    fileMenu->addAction(settingsAction);
    fileMenu->addSeparator();
    fileMenu->addAction(tr("退出（隐藏到托盘）"), this, &QWidget::close);
    auto *dataMenu = menuBar()->addMenu(tr("数据"));
    dataMenu->addActions({start, stop, collectNow, query, statistics, supplement});
    auto *helpMenu = menuBar()->addMenu(tr("帮助"));
    helpMenu->addAction(tr("关于"), this, [this] {
        QMessageBox::about(this, tr("关于天气数据采集程序"),
                           tr("天气数据采集程序\n版本：%1\n作者：万淇丞\n学号：2024141460543\n© 2026 万淇丞")
                               .arg(QApplication::applicationVersion()));
    });

    auto *toolbar = addToolBar(tr("常用功能"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    const QList<QAction *> actions{start, stop, query, exportCsv, statistics};
    toolbar->addActions(actions);
    toolbar->addSeparator();
    toolbar->addAction(settingsAction);

    auto *central = new QWidget(this);
    auto *mainLayout = new QVBoxLayout(central);
    auto *buttonRow = new QHBoxLayout;
    for (QAction *action : actions) {
        auto *button = new QPushButton(action->text(), central);
        button->setEnabled(action->isEnabled());
        connect(button, &QPushButton::clicked, action, &QAction::trigger);
        connect(action, &QAction::changed, button, [action, button] {
            button->setEnabled(action->isEnabled());
        });
        buttonRow->addWidget(button);
    }
    buttonRow->addStretch();
    mainLayout->addLayout(buttonRow);
    setCentralWidget(central);

    auto *splitter = new QSplitter(Qt::Horizontal, central);
    mainLayout->addWidget(splitter, 1);
    auto *logBox = new QGroupBox(tr("采集日志"), splitter);
    auto *logLayout = new QVBoxLayout(logBox);
    log_ = new QTextEdit(logBox);
    log_->setReadOnly(true);
    log_->document()->setMaximumBlockCount(2000);
    logLayout->addWidget(log_);

    const QStringList headers{tr("编号"), tr("城市"), tr("城市代码"), tr("来源"),
                              tr("温度（℃）"), tr("湿度（%）"), tr("风向"), tr("风力"),
                              tr("采集时刻"), tr("状态")};
    auto *right = new QWidget(splitter);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    auto *recordBox = new QGroupBox(tr("记录编辑"), right);
    auto *form = new QGridLayout(recordBox);
    for (int i = 0; i < headers.size(); ++i) {
        auto *edit = new QLineEdit(recordBox);
        edit->setReadOnly(i == 0);
        fields_.append(edit);
        const int column = (i % 2) * 2;
        form->addWidget(new QLabel(headers.at(i), recordBox), i / 2, column);
        form->addWidget(edit, i / 2, column + 1);
    }
    auto *recordActions = new QHBoxLayout;
    recordActions->addStretch();
    auto *modify = new QPushButton(tr("修改"), recordBox);
    auto *remove = new QPushButton(tr("删除"), recordBox);
    auto *detail = new QPushButton(tr("详情"), recordBox);
    for (auto *button : {modify, remove, detail})
        recordActions->addWidget(button);
    form->addLayout(recordActions, (headers.size() + 1) / 2, 0, 1, 4);
    rightLayout->addWidget(recordBox);

    listBox_ = new QGroupBox(tr("天气数据列表"), right);
    auto *listLayout = new QVBoxLayout(listBox_);
    auto *resultTabs = new QTabWidget(listBox_);
    records_ = new QTableWidget(0, headers.size(), resultTabs);
    records_->setHorizontalHeaderLabels(headers);
    records_->setSelectionBehavior(QAbstractItemView::SelectRows);
    records_->setSelectionMode(QAbstractItemView::SingleSelection);
    records_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    records_->setAlternatingRowColors(true);
    records_->verticalHeader()->hide();
    records_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    records_->horizontalHeader()->setMinimumSectionSize(66);
    temperatureChart_ = new TemperatureChart(resultTabs);
    resultTabs->addTab(records_, tr("记录列表"));
    resultTabs->addTab(temperatureChart_, tr("历史趋势图"));
    listLayout->addWidget(resultTabs);
    rightLayout->addWidget(listBox_, 1);
    splitter->setSizes({300, 840});
    splitter->setStretchFactor(1, 1);

    clock_ = new QLabel(this);
    statusBar()->addWidget(clock_);
    const QString user = qEnvironmentVariable("USERNAME", tr("未知"));
    statusBar()->addWidget(new QLabel(tr("当前用户：%1").arg(user), this));
    auto *collectionState = new QLabel(tr("采集状态：已停止"), this);
    statusBar()->addPermanentWidget(collectionState);
    recordCount_ = new QLabel(tr("记录总数：0"), this);
    statusBar()->addPermanentWidget(recordCount_);
    auto *clockTimer = new QTimer(this);
    connect(clockTimer, &QTimer::timeout, this, &MainWindow::updateClock);
    updateClock();
    clockTimer->start(1000);

    connect(records_, &QTableWidget::itemSelectionChanged, this, &MainWindow::fillRecordFields);
    auto refreshCount = [this] { recordCount_->setText(tr("记录总数：%1").arg(records_->rowCount())); };
    connect(records_->model(), &QAbstractItemModel::rowsInserted, this, refreshCount);
    connect(records_->model(), &QAbstractItemModel::rowsRemoved, this, refreshCount);
    connect(detail, &QPushButton::clicked, this, &MainWindow::showRecordDetails);
    connect(modify, &QPushButton::clicked, this, &MainWindow::modifyRecord);
    connect(remove, &QPushButton::clicked, this, &MainWindow::removeRecord);
    const QSettings settings;
    sourceTemplate_ = settings.value(QStringLiteral("collection/url"), DefaultSource).toString();
    cityCode_ = settings.value(QStringLiteral("collection/cityCode"), DefaultCityCode).toString();
    intervalSeconds_ = qBound(10, settings.value(QStringLiteral("collection/interval"), 60).toInt(), 3600);
    collector_ = new Collector(this);
    collector_->configure(collectionUrl(), cityCode_, intervalSeconds_);
    connect(start, &QAction::triggered, collector_, &Collector::start);
    connect(stop, &QAction::triggered, collector_, &Collector::stop);
    connect(collectNow, &QAction::triggered, collector_, &Collector::collectNow);
    connect(settingsAction, &QAction::triggered, this, &MainWindow::editCollectorSettings);
    connect(collector_, &Collector::logMessage, this, &MainWindow::appendLog);
    connect(collector_, &Collector::stateChanged, this, [this, start, stop, collectionState](bool active, const QString &state) {
        collecting_ = active;
        start->setEnabled(databaseReady_ && !active);
        stop->setEnabled(active);
        collectionState->setText(tr("采集状态：%1").arg(state));
    });
    connect(query, &QAction::triggered, this, &MainWindow::showQueryDialog);
    connect(supplement, &QAction::triggered, this, &MainWindow::supplementRecord);
    connect(exportCsv, &QAction::triggered, this, &MainWindow::exportRecords);
    connect(statistics, &QAction::triggered, this, &MainWindow::showStatistics);
    qRegisterMetaType<WeatherSample>();
    qRegisterMetaType<QVector<WeatherSample>>();
    qRegisterMetaType<SampleFilter>();
    databaseThread_ = new QThread(this);
    dao_ = new SampleDao(databasePath_);
    dao_->moveToThread(databaseThread_);
    connect(databaseThread_, &QThread::started, dao_, &SampleDao::initialize);
    connect(databaseThread_, &QThread::finished, dao_, &QObject::deleteLater);
    connect(collector_, &Collector::sampleReady, dao_, &SampleDao::insertSample, Qt::QueuedConnection);
    connect(dao_, &SampleDao::logMessage, this, &MainWindow::appendLog);
    connect(dao_, &SampleDao::sampleInserted, this, [this](const WeatherSample &sample) {
        if (activeFilter_.matches(sample))
            appendSample(sample);
    });
    connect(dao_, &SampleDao::queryFinished, this, &MainWindow::displaySamples);
    connect(dao_, &SampleDao::recordsChanged, this, [this] { requestSamples(requestedFilter_, false); });
    connect(dao_, &SampleDao::operationFailed, this, [this](const QString &error) {
        appendLog(error);
        QMessageBox::warning(this, tr("数据库操作失败"), error);
    });
    connect(dao_, &SampleDao::databaseReady, this, [this, start, collectNow](const QVector<WeatherSample> &samples) {
        displaySamples(samples, {}, false);
        databaseReady_ = true;
        start->setEnabled(true);
        collectNow->setEnabled(true);
    });
    connect(dao_, &SampleDao::databaseChanged, this,
            [this, start, collectNow, collectionState](const QString &path, const QVector<WeatherSample> &samples,
                                                       const SampleFilter &filter) {
        databasePath_ = path;
        databaseReady_ = true;
        start->setEnabled(!collecting_);
        collectNow->setEnabled(true);
        if (!collecting_)
            collectionState->setText(tr("采集状态：已停止"));
        if (filter.city == requestedFilter_.city && filter.from == requestedFilter_.from
            && filter.to == requestedFilter_.to && filter.status == requestedFilter_.status)
            displaySamples(samples, filter, false);
        else
            requestSamples(requestedFilter_, false);
        if (pendingSettings_) {
            const auto settings = *pendingSettings_;
            pendingSettings_.reset();
            applyCollectorSettings(settings);
        }
    });
    connect(dao_, &SampleDao::databaseChangeFailed, this,
            [this, start, collectNow, collectionState](const QString &error, bool previousDatabaseAvailable) {
        pendingSettings_.reset();
        if (!previousDatabaseAvailable) {
            databaseReady_ = false;
            collector_->stop();
            start->setEnabled(false);
            collectNow->setEnabled(false);
            collectionState->setText(tr("采集状态：数据库不可用"));
        }
        QMessageBox::warning(this, tr("参数未保存"), error);
    });
    connect(dao_, &SampleDao::databaseOpenFailed, this, [this, collectionState](const QString &error) {
        collectionState->setText(tr("采集状态：数据库不可用"));
        QMessageBox::critical(this, tr("数据库连接失败"), error);
    });
    appendLog(tr("程序已启动，正在连接 SQLite。"));
    setupTray();
    databaseThread_->start();
}

MainWindow::~MainWindow()
{
    collector_->stop();
    QMetaObject::invokeMethod(dao_, "close", Qt::BlockingQueuedConnection);
    databaseThread_->quit();
    databaseThread_->wait();
}

void MainWindow::setupTray()
{
    const auto icon = style()->standardIcon(QStyle::SP_ComputerIcon);
    setWindowIcon(icon);
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;
    tray_ = new QSystemTrayIcon(icon, this);
    tray_->setToolTip(QApplication::applicationName());
    auto *menu = new QMenu(this);
    menu->addAction(tr("显示主界面"), this, &MainWindow::restoreMainWindow);
    menu->addAction(tr("参数设置"), this, [this] {
        restoreMainWindow();
        editCollectorSettings();
    });
    menu->addAction(tr("退出程序"), this, [this] {
        exiting_ = true;
        tray_->hide();
        appendLog(tr("从托盘退出程序。"));
        QApplication::quit();
    });
    tray_->setContextMenu(menu);
    connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::DoubleClick)
            restoreMainWindow();
    });
    tray_->show();
}

void MainWindow::restoreMainWindow()
{
    if (isHidden() || isMinimized()) {
        if (restoreMaximized_)
            showMaximized();
        else
            showNormal();
    }
    raise();
    activateWindow();
    if (auto *modal = QApplication::activeModalWidget()) {
        modal->raise();
        modal->activateWindow();
    }
    appendLog(tr("已显示主窗口。"));
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && tray_ && isMinimized()) {
        const auto *change = static_cast<QWindowStateChangeEvent *>(event);
        restoreMaximized_ = change->oldState().testFlag(Qt::WindowMaximized);
        QTimer::singleShot(0, this, [this] {
            if (isMinimized() && isVisible()) {
                hide();
                appendLog(tr("窗口已最小化到托盘。"));
            }
        });
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (exiting_ || !tray_) {
        event->accept();
        QApplication::quit();
        return;
    }
    if (!isMinimized())
        restoreMaximized_ = isMaximized();
    event->ignore();
    hide();
    appendLog(tr("窗口已关闭到托盘。"));
}

void MainWindow::updateClock()
{
    clock_->setText(tr("系统时间：%1").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss")));
}

void MainWindow::appendLog(const QString &message)
{
    const QDateTime now = QDateTime::currentDateTime();
    const QString line = QStringLiteral("[%1] %2").arg(now.toString("yyyy-MM-dd HH:mm:ss"), message);
    log_->append(line.toHtmlEscaped());
    log_->moveCursor(QTextCursor::End);

    QDir appDir(QApplication::applicationDirPath());
    if (appDir.mkpath(QStringLiteral("logs"))) {
        QFile file(appDir.filePath(QStringLiteral("logs/collect-%1.log").arg(now.toString("yyyyMMdd"))));
        if (file.open(QIODevice::WriteOnly | QIODevice::Append))
            file.write((line + '\n').toUtf8());
    }
}

QUrl MainWindow::collectionUrl() const
{
    return resolveSource(sourceTemplate_, cityCode_);
}

void MainWindow::editCollectorSettings()
{
    if (settingsDialog_) {
        settingsDialog_->raise();
        settingsDialog_->activateWindow();
        return;
    }
    if (pendingSettings_) {
        QMessageBox::information(this, tr("参数设置"), tr("数据库正在切换，请稍候。"));
        return;
    }
    QDialog dialog(this);
    QScopedValueRollback<QDialog *> activeDialog(settingsDialog_, &dialog);
    dialog.setWindowTitle(tr("参数设置"));
    dialog.setMinimumWidth(560);
    auto *layout = new QFormLayout(&dialog);
    auto *interval = new QSpinBox(&dialog);
    interval->setRange(10, 3600);
    interval->setValue(intervalSeconds_);
    auto *url = new QLineEdit(sourceTemplate_, &dialog);
    auto *city = new QLineEdit(cityCode_, &dialog);
    auto *database = new QLineEdit(QDir::toNativeSeparators(databasePath_), &dialog);
    auto *browse = new QPushButton(tr("浏览…"), &dialog);
    auto *databaseRow = new QHBoxLayout;
    databaseRow->addWidget(database, 1);
    databaseRow->addWidget(browse);
    auto *hint = new QLabel(tr("可在接口地址中用 {city} 代替城市代码。"), &dialog);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    layout->addRow(tr("采集间隔（秒）"), interval);
    layout->addRow(tr("接口地址"), url);
    layout->addRow(tr("城市代码"), city);
    layout->addRow(tr("数据库路径"), databaseRow);
    layout->addRow(hint);
    layout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(browse, &QPushButton::clicked, &dialog, [&] {
        const auto path = QFileDialog::getSaveFileName(&dialog, tr("选择或新建 SQLite 数据库"),
            database->text(), tr("SQLite 数据库 (*.sqlite *.db);;所有文件 (*)"), nullptr,
            QFileDialog::DontConfirmOverwrite);
        if (!path.isEmpty())
            database->setText(QDir::toNativeSeparators(path));
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const QString newCity = city->text().trimmed();
        const QUrl resolved = resolveSource(url->text().trimmed(), newCity);
        static const QRegularExpression cityPattern(QStringLiteral("^[0-9]{9}$"));
        if (!cityPattern.match(newCity).hasMatch() || !resolved.isValid() || resolved.host().isEmpty()
            || (resolved.scheme() != QStringLiteral("http") && resolved.scheme() != QStringLiteral("https"))
            || database->text().trimmed().isEmpty()) {
            QMessageBox::warning(&dialog, tr("参数设置"), tr("请填写有效的 HTTP(S) 地址、9 位城市代码和数据库文件路径。"));
            return;
        }
        const QDir appDir(QApplication::applicationDirPath());
        const auto path = QDir::cleanPath(appDir.absoluteFilePath(QDir::fromNativeSeparators(database->text().trimmed())));
        const CollectorSettings settings{url->text().trimmed(), newCity, path, interval->value()};
        if (path != databasePath_ || !databaseReady_) {
            pendingSettings_ = settings;
            appendLog(tr("正在切换数据库：%1。").arg(path));
            QMetaObject::invokeMethod(dao_, [dao = dao_, path, filter = requestedFilter_] {
                dao->changeDatabase(path, filter);
            }, Qt::QueuedConnection);
        } else {
            applyCollectorSettings(settings);
        }
        dialog.accept();
    });
    dialog.exec();
}

void MainWindow::applyCollectorSettings(const CollectorSettings &values)
{
    sourceTemplate_ = values.source;
    cityCode_ = values.cityCode;
    intervalSeconds_ = values.intervalSeconds;
    collector_->configure(collectionUrl(), cityCode_, intervalSeconds_);

    QSettings settings;
    settings.setValue(QStringLiteral("collection/url"), sourceTemplate_);
    settings.setValue(QStringLiteral("collection/cityCode"), cityCode_);
    settings.setValue(QStringLiteral("collection/interval"), intervalSeconds_);
    settings.setValue(QStringLiteral("collection/database"), values.databasePath);
    settings.sync();
    if (settings.status() == QSettings::NoError) {
        appendLog(tr("参数已保存，采集间隔 %1 秒，城市代码 %2，数据库 %3。")
                      .arg(intervalSeconds_).arg(cityCode_, databasePath_));
    } else {
        appendLog(tr("参数已生效，但无法保存到本机配置。"));
        QMessageBox::warning(this, tr("参数保存失败"), tr("本次运行已应用参数，重启后可能无法保留。"));
    }
}

void MainWindow::appendSample(const WeatherSample &sample)
{
    const int row = records_->rowCount();
    const QStringList cells{
        QString::number(sample.id), sample.city, sample.cityCode, sample.source.host(),
        QString::number(sample.temperature), QString::number(sample.humidity),
        sample.windDirection, sample.windForce, sample.collectedAt.toString("yyyy-MM-dd HH:mm:ss"),
        sample.status
    };
    records_->insertRow(row);
    for (int column = 0; column < cells.size(); ++column)
        records_->setItem(row, column, new QTableWidgetItem(cells.at(column)));
    records_->item(row, 3)->setToolTip(sample.source.toDisplayString(QUrl::RemoveUserInfo));
    records_->item(row, 3)->setData(Qt::UserRole, sample.source.toString(QUrl::RemoveUserInfo));
    temperatureChart_->appendSample(sample);
}

QString MainWindow::recordText(int row, int column) const
{
    const auto *cell = records_->item(row, column);
    if (!cell)
        return {};
    return column == 3 ? cell->data(Qt::UserRole).toString() : cell->text();
}

void MainWindow::fillRecordFields()
{
    const auto selected = records_->selectedItems();
    const int row = selected.isEmpty() ? -1 : selected.first()->row();
    for (int column = 0; column < fields_.size(); ++column)
        fields_.at(column)->setText(row < 0 ? QString() : recordText(row, column));
}

bool MainWindow::requireSelectedRecord()
{
    if (!records_->selectedItems().isEmpty())
        return true;
    QMessageBox::information(this, tr("记录操作"), tr("请先在列表中选择一条记录。"));
    return false;
}

void MainWindow::showRecordDetails()
{
    if (!requireSelectedRecord())
        return;
    const int row = records_->selectedItems().first()->row();
    QStringList values;
    for (int column = 0; column < records_->columnCount(); ++column) {
        values.append(tr("%1：%2").arg(records_->horizontalHeaderItem(column)->text(),
                                       recordText(row, column)));
    }
    QMessageBox message(QMessageBox::Information, tr("记录详情"), values.join('\n'), QMessageBox::Ok, this);
    message.setTextFormat(Qt::PlainText);
    message.exec();
}

#pragma once

#include "sampledao.h"

#include <QList>
#include <QMainWindow>
#include <optional>

class QAction;
class QCloseEvent;
class QDialog;
class QGroupBox;
class QLabel;
class QLineEdit;
class QTableWidget;
class QTextEdit;
class QThread;
class QSystemTrayIcon;
class QUrl;
class Collector;
class SampleDao;
class TemperatureChart;
struct WeatherSample;

class MainWindow : public QMainWindow
{
public:
    explicit MainWindow(const QString &databasePath, QWidget *parent = nullptr);
    ~MainWindow() override;
    void restoreMainWindow();

protected:
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    struct CollectorSettings
    {
        QString source;
        QString cityCode;
        QString databasePath;
        int intervalSeconds;
    };

    void setupTray();
    void applyCollectorSettings(const CollectorSettings &settings);
    void updateClock();
    void appendLog(const QString &message);
    void fillRecordFields();
    void showRecordDetails();
    bool requireSelectedRecord();
    void editCollectorSettings();
    void appendSample(const WeatherSample &sample);
    QUrl collectionUrl() const;
    QString recordText(int row, int column) const;
    void showQueryDialog();
    void requestSamples(const SampleFilter &filter, bool reportEmpty);
    void displaySamples(const QVector<WeatherSample> &samples, const SampleFilter &filter, bool reportEmpty);
    void modifyRecord();
    void removeRecord();
    void supplementRecord();
    void exportRecords();
    void showStatistics();

    QTextEdit *log_;
    QTableWidget *records_;
    TemperatureChart *temperatureChart_;
    QGroupBox *listBox_;
    QList<QLineEdit *> fields_;
    QLabel *clock_;
    QLabel *recordCount_;
    Collector *collector_;
    QThread *databaseThread_;
    SampleDao *dao_;
    bool databaseReady_ = false;
    bool collecting_ = false;
    SampleFilter activeFilter_;
    SampleFilter requestedFilter_;
    QString sourceTemplate_;
    QString cityCode_;
    int intervalSeconds_ = 60;
    QString databasePath_;
    QSystemTrayIcon *tray_ = nullptr;
    QDialog *settingsDialog_ = nullptr;
    bool restoreMaximized_ = false;
    bool exiting_ = false;
    std::optional<CollectorSettings> pendingSettings_;
};

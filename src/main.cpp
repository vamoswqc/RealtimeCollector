#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMessageBox>
#include <QSettings>
#include <QSharedMemory>
#include <QStandardPaths>
#include <QThread>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
bool notifyRunningWindow(const QString &serverName)
{
    QElapsedTimer timer;
    timer.start();
    do {
        QLocalSocket socket;
        socket.connectToServer(serverName);
        if (socket.state() == QLocalSocket::ConnectedState || socket.waitForConnected(150)) {
#ifdef Q_OS_WIN
            ULONG processId = 0;
            if (GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(socket.socketDescriptor()), &processId))
                AllowSetForegroundWindow(processId);
#endif
            socket.write("S", 1);
            if (socket.bytesToWrite() == 0 || socket.waitForBytesWritten(300))
                return true;
        }
        QThread::msleep(50);
    } while (timer.elapsed() < 2000);
    return false;
}
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("WQC"));
    app.setApplicationName(QStringLiteral("天气数据采集程序"));
    app.setApplicationVersion(QStringLiteral("1.0"));
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption databaseOption(QStringLiteral("database"), QStringLiteral("SQLite database path."),
                                             QStringLiteral("file"));
    parser.addOption(databaseOption);
    parser.process(app);

    const auto userLocation = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const QString instanceName = QStringLiteral("WQC-RealtimeCollector-")
        + QString::fromLatin1(QCryptographicHash::hash(userLocation.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
    QSharedMemory instanceOwner(instanceName + QStringLiteral("-owner"));
    if (!instanceOwner.create(1)) {
        if (instanceOwner.error() == QSharedMemory::AlreadyExists && notifyRunningWindow(instanceName))
            return 0;
        QMessageBox::critical(nullptr, app.applicationName(),
                              QStringLiteral("无法取得单实例控制或唤醒已有窗口。\n%1").arg(instanceOwner.errorString()));
        return 1;
    }

    QLocalServer activationServer;
    activationServer.setSocketOptions(QLocalServer::UserAccessOption);
    if (!activationServer.listen(instanceName)) {
        QMessageBox::critical(nullptr, app.applicationName(),
                              QStringLiteral("无法建立本地激活通道。\n%1").arg(activationServer.errorString()));
        return 1;
    }

    const QString defaultPath = QDir(app.applicationDirPath()).filePath(QStringLiteral("weather.sqlite"));
    const QString path = parser.isSet(databaseOption) ? parser.value(databaseOption)
        : QSettings().value(QStringLiteral("collection/database"), defaultPath).toString();
    MainWindow window(QDir::current().absoluteFilePath(path));
    QObject::connect(&activationServer, &QLocalServer::newConnection, &window, [&] {
        while (auto *client = activationServer.nextPendingConnection()) {
            const auto activate = [client, &window] {
                if (client->readAll() == QByteArray("S", 1)) {
                    window.restoreMainWindow();
                    client->disconnectFromServer();
                }
            };
            QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
            QObject::connect(client, &QLocalSocket::readyRead, &window, activate);
            if (client->bytesAvailable() > 0)
                activate();
        }
    });
    window.show();
    return app.exec();
}

#pragma once

#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <functional>

struct DeviceConfig {
    QString backend;
    QString ledPath;
    QString sensorProgram;
    QString simulationMode;
    int timeoutMs;
};

struct Reply {
    QJsonObject result;
    int code = 0;
    QString message;
    static Reply error(int code, const QString &message) { return {{}, code, message}; }
};

class Devices : public QObject {
public:
    explicit Devices(DeviceConfig config);
    QString backend() const { return config_.backend; }
    Reply led(bool write, bool value);
    void readSensor(QObject *owner, std::function<void(Reply)> complete);
    void cancelFor(QObject *owner);
    void shutdown();
    bool sensorRunning() const { return child_.state() != QProcess::NotRunning; }

private:
    void collectOutput();
    void fail(int code, const QString &message);
    void finish(int exitCode, QProcess::ExitStatus status);
    DeviceConfig config_;
    bool simLed_ = false;
    QProcess child_;
    QTimer deadline_;
    QObject *owner_ = nullptr; // RpcServer cancels the request when its socket disconnects.
    std::function<void(Reply)> callback_;
    QByteArray output_;
    QByteArray diagnostic_;
};

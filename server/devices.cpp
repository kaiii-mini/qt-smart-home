#include "devices.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <cmath>
#include <utility>

namespace {
constexpr int maxHelperBytes = 8192;
constexpr int busy = -32001;
constexpr int timeout = -32002;
constexpr int hardware = -32003;
}

Devices::Devices(DeviceConfig config) : config_(std::move(config)) {
    deadline_.setSingleShot(true);
    deadline_.setTimerType(Qt::PreciseTimer);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        fail(timeout, QStringLiteral("Sensor deadline exceeded"));
    });
    child_.setStandardInputFile(QProcess::nullDevice());
    connect(&child_, &QProcess::readyReadStandardOutput, this, [this] { collectOutput(); });
    connect(&child_, &QProcess::readyReadStandardError, this, [this] { collectOutput(); });
    connect(&child_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(hardware, QStringLiteral("Unable to start sensor helper"));
    });
    connect(&child_, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &Devices::finish);
}

Reply Devices::led(bool write, bool value) {
    if (config_.backend == QStringLiteral("sim")) {
        if (write) simLed_ = value;
        return {{{QStringLiteral("on"), simLed_}}, 0, {}};
    }
    QFile file(config_.ledPath);
    if (!file.open((write ? QIODevice::WriteOnly : QIODevice::ReadOnly) | QIODevice::ExistingOnly))
        return Reply::error(hardware, QStringLiteral("Cannot open LED brightness"));
    if (write) {
        const QByteArray bytes = value ? "1\n" : "0\n";
        if (file.write(bytes) != bytes.size() || !file.flush())
            return Reply::error(hardware, QStringLiteral("Cannot write LED brightness"));
    } else {
        bool ok = false;
        const int brightness = file.readLine(64).trimmed().toInt(&ok);
        if (!ok || brightness < 0)
            return Reply::error(hardware, QStringLiteral("Invalid LED brightness"));
        value = brightness > 0;
    }
    return {{{QStringLiteral("on"), value}}, 0, {}};
}

void Devices::readSensor(QObject *owner, std::function<void(Reply)> complete) {
    if (sensorRunning() || callback_) {
        complete(Reply::error(busy, QStringLiteral("Sensor busy")));
        return;
    }
    owner_ = owner;
    callback_ = std::move(complete);
    diagnostic_.clear();
    output_.clear();
    deadline_.start(config_.timeoutMs);
    if (config_.backend == QStringLiteral("sim"))
        child_.start(QCoreApplication::applicationFilePath(),
                     {QStringLiteral("--simulate-sensor"), config_.simulationMode});
    else
        child_.start(config_.sensorProgram, QStringList{});
}

void Devices::collectOutput() {
    const QByteArray out = child_.readAllStandardOutput();
    const QByteArray err = child_.readAllStandardError();
    if (!callback_) return;
    if (output_.size() + diagnostic_.size() + out.size() + err.size() > maxHelperBytes) {
        fail(hardware, QStringLiteral("Sensor helper output too large"));
        return;
    }
    output_ += out;
    diagnostic_ += err;
}

void Devices::fail(int code, const QString &message) {
    auto notify = std::move(callback_);
    callback_ = {};
    owner_ = nullptr;
    deadline_.stop();
    if (sensorRunning()) child_.kill();
    if (notify) notify(Reply::error(code, message));
}

void Devices::finish(int exitCode, QProcess::ExitStatus status) {
    deadline_.stop();
    collectOutput();
    auto notify = std::move(callback_);
    callback_ = {};
    owner_ = nullptr;
    if (!notify) return; // A timeout or disconnect already settled this read.
    if (exitCode != 0 || status != QProcess::NormalExit) {
        qWarning() << "Sensor helper failed" << exitCode << diagnostic_.left(256);
        notify(Reply::error(hardware, QStringLiteral("Sensor helper failed")));
        return;
    }
    const QJsonObject data = QJsonDocument::fromJson(output_).object();
    const auto t = data.value(QStringLiteral("temperature_c"));
    const auto rh = data.value(QStringLiteral("humidity_pct"));
    if (!t.isDouble() || !rh.isDouble() || !std::isfinite(t.toDouble())
        || !std::isfinite(rh.toDouble()) || rh.toDouble() < 0 || rh.toDouble() > 100) {
        notify(Reply::error(hardware, QStringLiteral("Invalid sensor sample")));
        return;
    }
    notify({{{QStringLiteral("temperature_c"), t}, {QStringLiteral("humidity_pct"), rh}}, 0, {}});
}

void Devices::cancelFor(QObject *owner) {
    if (owner_ == owner) shutdown();
}

void Devices::shutdown() {
    callback_ = {};
    owner_ = nullptr;
    deadline_.stop();
    if (sensorRunning()) child_.kill();
}

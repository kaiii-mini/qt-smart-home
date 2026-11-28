#include "panel.h"

#include <QApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QLabel>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QSpinBox>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QTreeWidget>
#include <functional>

namespace {
bool until(const std::function<bool()> &predicate)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < 1800) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    return predicate();
}

QJsonObject readRequest(QTcpSocket *peer)
{
    if (!until([peer] { return peer->canReadLine(); }))
        return {};
    return QJsonDocument::fromJson(peer->readLine()).object();
}

QByteArray reply(const QJsonObject &request, const QJsonObject &result)
{
    return QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", request.value("id")},
                                     {"result", result}}).toJson(QJsonDocument::Compact) + '\n';
}

int fail(const char *message)
{
    qCritical() << message;
    return 1;
}

int testSimulation(const QString &program)
{
    QProcess service;
    service.start(program, {"--backend", "sim", "--port", "0"});
    if (!service.waitForStarted(3000) || !until([&] { return service.canReadLine(); }))
        return fail("Simulated device service did not start");
    const auto words = service.readLine().trimmed().split(' ');
    if (words.size() != 3 || words.first() != "LISTENING" || words.last().toUShort() == 0)
        return fail("Invalid service readiness message");
    HomePanel panel;
    panel.resize(800, 480);
    panel.show();
    panel.setEndpoint(QStringLiteral("127.0.0.1"), words.last().toUShort(), true);
    const auto *backend = panel.findChild<QLabel *>("backend");
    auto *ledOn = panel.findChild<QPushButton *>("ledOn");
    const auto *ledState = panel.findChild<QLabel *>("ledState");
    auto *readSensor = panel.findChild<QPushButton *>("readSensor");
    const auto *history = panel.findChild<QTreeWidget *>("history");
    if (!until([&] { return backend->text() == QStringLiteral("模拟设备") && ledOn->isEnabled(); }))
        return fail("Real GUI/server handshake failed");
    ledOn->click();
    readSensor->click();
    if (!until([&] { return history->topLevelItemCount() == 1 &&
                            ledState->text() == QStringLiteral("已点亮"); }))
        return fail("No confirmed LED state or sensor sample from the real service");
    if (history->topLevelItem(0)->text(1) != "23.5" || history->topLevelItem(0)->text(2) != "48.0")
        return fail("Temperature or humidity decoded incorrectly");
    const auto image = qEnvironmentVariable("HOME_PANEL_SCREENSHOT");
    if (!image.isEmpty()) {
        panel.resize(800, 555); // Use the desktop panel size for the README.
        QCoreApplication::processEvents();
        if (!panel.grab().save(image, "PNG"))
            return fail("Could not save requested screenshot");
    }
    panel.findChild<QPushButton *>("connectButton")->click();
    service.kill();
    if (!service.waitForFinished(2000))
        return fail("Test service cleanup timed out");
    qInfo() << "GUI with real simulated service passed";
    return 0;
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (app.arguments().size() == 2)
        return testSimulation(app.arguments().at(1));
    QTcpServer mock;
    if (!mock.listen(QHostAddress::LocalHost, 0))
        return fail("Could not start a loopback mock");
    HomePanel panel;
    panel.resize(800, 480);
    panel.show();
    auto *connectButton = panel.findChild<QPushButton *>("connectButton");
    auto *readSensor = panel.findChild<QPushButton *>("readSensor");
    auto *ledOn = panel.findChild<QPushButton *>("ledOn");
    auto *ledState = panel.findChild<QLabel *>("ledState");
    auto *history = panel.findChild<QTreeWidget *>("history");
    panel.findChild<QSpinBox *>("port")->setValue(mock.serverPort());
    connectButton->click();
    if (!until([&mock] { return mock.hasPendingConnections(); }))
        return fail("Panel did not connect");
    auto *peer = mock.nextPendingConnection();
    const auto status = readRequest(peer);
    const auto light = readRequest(peer);
    if (status.value("method") != "system.status" || light.value("method") != "led.get")
        return fail("Panel did not query initial state");
    // Coalesce replies in reverse order to check ID correlation.
    peer->write(reply(light, {{"on", false}}) + reply(status, {{"backend", "sim"}}));
    if (!until([&] { return ledOn->isEnabled() && ledState->text() == QStringLiteral("已熄灭"); }))
        return fail("Initial LED state was not confirmed");
    readSensor->click();
    const auto sample = readRequest(peer);
    if (sample.value("method") != "sensor.read" || readSensor->isEnabled() || !ledOn->isEnabled())
        return fail("Pending sensor request must leave LED available");
    ledOn->click();
    const auto on = readRequest(peer);
    if (on.value("method") != "led.set" || !on.value("params").toObject().value("on").toBool())
        return fail("Invalid LED request");
    peer->write(reply(on, {{"on", true}}));
    if (!until([&] { return ledState->text() == QStringLiteral("已点亮"); }))
        return fail("LED response blocked by pending sample");
    // A maximum-size payload remains valid even if its LF arrives separately.
    auto frame = reply(sample, {{"temperature_c", 21.4}, {"humidity_pct", 64.2}});
    frame.chop(1);
    frame = frame.leftJustified(16 * 1024, ' ');
    peer->write(frame);
    peer->flush();
    QCoreApplication::processEvents();
    if (history->topLevelItemCount() != 0)
        return fail("Partial frame was applied");
    peer->write("\n");
    if (!until([&] { return history->topLevelItemCount() == 1 && readSensor->isEnabled(); }))
        return fail("Sensor response was not delivered");
    if (history->topLevelItem(0)->text(1) != "21.4")
        return fail("Wrong sample value");
    readSensor->click();
    const auto failed = readRequest(peer);
    const QJsonObject timeout{{"jsonrpc", "2.0"}, {"id", failed.value("id")},
                              {"error", QJsonObject{{"code", -32002}, {"message", "deadline"}}}};
    peer->write(QJsonDocument(timeout).toJson(QJsonDocument::Compact) + '\n');
    if (!until([&] { return readSensor->isEnabled() && history->topLevelItemCount() == 1 &&
                            panel.findChild<QLabel *>("sampleState")->text().contains(QStringLiteral("超时")) &&
                            panel.findChild<QLabel *>("temperature")->text() == QStringLiteral("— °C") &&
                            panel.findChild<QLabel *>("humidity")->text() == QStringLiteral("— %"); }))
        return fail("Sensor error should be visible without a fabricated sample");
    peer->disconnectFromHost();
    if (!until([&] { return !readSensor->isEnabled() && ledState->text() == QStringLiteral("状态未知"); }))
        return fail("Panel retained a live state after disconnect");
    qInfo() << "Panel loopback smoke test passed";
    return 0;
}

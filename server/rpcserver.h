#pragma once

#include "devices.h"
#include <QSet>
#include <QTcpServer>
#include <QTcpSocket>

class RpcServer : public QObject {
public:
    explicit RpcServer(DeviceConfig config);
    bool listen(const QHostAddress &host, quint16 port);
    quint16 port() const { return listener_.serverPort(); }
    QString errorString() const { return listener_.errorString(); }
    void shutdown();
    bool sensorRunning() const { return devices_.sensorRunning(); }

private:
    void acceptClients();
    void readFrames(QTcpSocket *socket);
    void dispatch(QTcpSocket *socket, const QByteArray &frame);
    static void respond(QTcpSocket *socket, const QJsonValue &id, const Reply &reply);
    Devices devices_;
    QTcpServer listener_;
    QSet<QTcpSocket *> clients_;
};

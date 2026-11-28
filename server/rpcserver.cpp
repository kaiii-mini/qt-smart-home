#include "rpcserver.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <cmath>
#include <utility>

namespace {
constexpr qint64 maxFrame = 16 * 1024; // payload excluding the LF delimiter
constexpr qint64 maxQueuedOutput = 64 * 1024;
constexpr int maxClients = 64;

bool validId(const QJsonValue &id) {
    if (id.isString()) return true;
    if (!id.isDouble()) return false;
    const double number = id.toDouble();
    return std::floor(number) == number && std::abs(number) <= 9007199254740991.0;
}
}

RpcServer::RpcServer(DeviceConfig config) : devices_(std::move(config)) {
    connect(&listener_, &QTcpServer::newConnection, this, &RpcServer::acceptClients);
}

bool RpcServer::listen(const QHostAddress &host, quint16 port) {
    return listener_.listen(host, port);
}

void RpcServer::acceptClients() {
    while (auto *socket = listener_.nextPendingConnection()) {
        if (clients_.size() >= maxClients) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        clients_.insert(socket);
        socket->setReadBufferSize(maxFrame + 2);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readFrames(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            devices_.cancelFor(socket);
            clients_.remove(socket);
            socket->deleteLater();
        });
        readFrames(socket);
    }
}

void RpcServer::readFrames(QTcpSocket *socket) {
    while (socket->state() == QAbstractSocket::ConnectedState) {
        if (socket->canReadLine()) {
            const QByteArray frame = socket->readLine(maxFrame + 2);
            if (frame.endsWith('\n') && frame.size() - 1 <= maxFrame) {
                dispatch(socket, frame);
                continue;
            }
        } else if (socket->bytesAvailable() <= maxFrame) {
            return;
        }
        respond(socket, QJsonValue::Null, Reply::error(-32600, QStringLiteral("Frame too large")));
        socket->disconnectFromHost();
        return;
    }
}

void RpcServer::respond(QTcpSocket *socket, const QJsonValue &id, const Reply &reply) {
    if (socket->state() != QAbstractSocket::ConnectedState) return;
    QJsonObject message{{"jsonrpc", "2.0"}, {"id", id}};
    if (reply.code)
        message.insert("error", QJsonObject{{"code", reply.code}, {"message", reply.message}});
    else
        message.insert("result", reply.result);
    const QByteArray bytes = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
    if (socket->bytesToWrite() + bytes.size() > maxQueuedOutput) {
        socket->abort();
        return;
    }
    socket->write(bytes);
}

void RpcServer::dispatch(QTcpSocket *socket, const QByteArray &frame) {
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(frame, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        // QJsonDocument accepts only object/array roots. A scalar such as null
        // is well-formed JSON but an invalid RPC request.
        const auto wrapped = QJsonDocument::fromJson('[' + frame + ']').array();
        const auto error = wrapped.size() == 1
            ? Reply::error(-32600, QStringLiteral("Invalid request"))
            : Reply::error(-32700, QStringLiteral("Parse error"));
        respond(socket, QJsonValue::Null, error);
        return;
    }
    const auto request = document.object();
    const auto id = request.value("id");
    if (!document.isObject() || request.value("jsonrpc").toString() != QStringLiteral("2.0")
        || !request.value("method").isString() || (!id.isUndefined() && !validId(id))) {
        respond(socket, QJsonValue::Null, Reply::error(-32600, QStringLiteral("Invalid request")));
        return;
    }
    auto complete = [peer = QPointer<QTcpSocket>(socket), id](const Reply &reply) {
        if (peer && !id.isUndefined()) respond(peer, id, reply);
    };
    const auto method = request.value("method").toString();
    const auto params = request.value("params");
    const auto args = params.toObject();
    if (!params.isUndefined() && !params.isObject()) {
        complete(Reply::error(-32602, QStringLiteral("Expected named parameters")));
        return;
    }
    if (method == QStringLiteral("led.set")) {
        if (args.size() != 1 || !args.value("on").isBool())
            complete(Reply::error(-32602, QStringLiteral("Expected boolean 'on'")));
        else
            complete(devices_.led(true, args.value("on").toBool()));
        return;
    }
    if (method != QStringLiteral("led.get") && method != QStringLiteral("sensor.read")
        && method != QStringLiteral("system.status")) {
        complete(Reply::error(-32601, QStringLiteral("Method not found")));
        return;
    }
    if (!args.isEmpty()) {
        complete(Reply::error(-32602, QStringLiteral("Expected empty parameters")));
        return;
    }
    if (method == QStringLiteral("system.status"))
        complete({{{"backend", devices_.backend()}}, 0, {}});
    else if (method == QStringLiteral("led.get"))
        complete(devices_.led(false, false));
    else
        devices_.readSensor(socket, std::move(complete));
}

void RpcServer::shutdown() {
    listener_.close();
    const auto peers = clients_;
    for (auto *socket : peers) socket->abort();
    devices_.shutdown();
}

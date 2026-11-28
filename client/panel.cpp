#include "panel.h"

#include <QCheckBox>
#include <QDateTime>
#include <QFrame>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTcpSocket>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
constexpr int MaxFrame = 16 * 1024;
constexpr int MaxSamples = 100;
constexpr int RpcDeadlineMs = 10000;

QLabel *label(const QString &text, const char *name = nullptr)
{
    auto *item = new QLabel(text);
    item->setTextFormat(Qt::PlainText);
    if (name)
        item->setObjectName(QLatin1String(name));
    return item;
}

QVBoxLayout *card(QBoxLayout *row, const QString &title)
{
    auto *box = new QFrame;
    box->setObjectName("card");
    auto *layout = new QVBoxLayout(box);
    layout->setContentsMargins(15, 11, 15, 11);
    layout->setSpacing(8);
    layout->addWidget(label(title, "section"));
    row->addWidget(box, 1);
    return layout;
}

QString remoteError(const QJsonObject &error)
{
    switch (error.value("code").toInt()) {
    case -32001: return QStringLiteral("传感器正忙，请稍后重试");
    case -32002: return QStringLiteral("设备服务读取超时，请检查传感器");
    case -32003: return QStringLiteral("设备 I/O 异常：%1").arg(error.value("message").toString().left(120));
    default: return QStringLiteral("服务返回错误：%1").arg(error.value("message").toString().left(120));
    }
}
}

HomePanel::HomePanel(QWidget *parent)
    : QWidget(parent), socket_(new QTcpSocket(this)), connectionTimer_(new QTimer(this)),
      sampleTimer_(new QTimer(this))
{
    buildUi();
    clock_.start();
    socket_->setReadBufferSize(MaxFrame + 2);
    connectionTimer_->setSingleShot(true);
    connect(connectionTimer_, &QTimer::timeout, this, [this] {
        markOffline(QStringLiteral("连接超时，请检查地址、端口和服务状态"));
    });
    connect(socket_, &QTcpSocket::connected, this, &HomePanel::onConnected);
    connect(socket_, &QTcpSocket::readyRead, this, &HomePanel::receiveFrames);
    connect(socket_, &QTcpSocket::disconnected, this, [this] {
        if (online_ || connecting_)
            markOffline(QStringLiteral("连接已关闭；设备状态待重新确认"));
    });
    auto socketError = [this](QAbstractSocket::SocketError) {
        if (online_ || connecting_)
            markOffline(QStringLiteral("连接中断：%1").arg(socket_->errorString()));
    };
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    connect(socket_, &QAbstractSocket::errorOccurred, this, socketError);
#else
    connect(socket_, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::error),
            this, socketError);
#endif
    auto *watch = new QTimer(this);
    connect(watch, &QTimer::timeout, this, &HomePanel::tick);
    watch->start(250);
    connect(sampleTimer_, &QTimer::timeout, this, [this] {
        if (online_ && !isPending("sensor.read"))
            sendRequest("sensor.read");
    });
    connect(autoRead_, &QCheckBox::toggled, this, [this](bool enabled) {
        if (enabled && online_)
            sampleTimer_->start(5000);
        else
            sampleTimer_->stop();
    });
    connect(connectButton_, &QPushButton::clicked, this, &HomePanel::connectOrStop);
    connect(ledOn_, &QPushButton::clicked, this, [this] { sendRequest("led.set", {{"on", true}}); });
    connect(ledOff_, &QPushButton::clicked, this, [this] { sendRequest("led.set", {{"on", false}}); });
    connect(readSensor_, &QPushButton::clicked, this, [this] { sendRequest("sensor.read"); });
    updateControls();
}

HomePanel::~HomePanel()
{
    socket_->disconnect(this);
    socket_->abort();
}

void HomePanel::setEndpoint(const QString &host, quint16 port, bool autoConnect)
{
    host_->setText(host);
    port_->setValue(port);
    if (autoConnect)
        QTimer::singleShot(0, this, &HomePanel::connectOrStop);
}

void HomePanel::buildUi()
{
    setWindowTitle(QStringLiteral("智能家居 · 设备控制台"));
    resize(800, 555);
    setMinimumSize(460, 300);
    setStyleSheet(QStringLiteral(R"(
        QWidget { font-size:14px; color:#1c3536; }
        QWidget#surface, QScrollArea { background:#f3f6f4; border:0; }
        QFrame#card { background:#ffffff; border:1px solid #d6e1da; border-radius:9px; }
        QLabel#title { font-size:25px; font-weight:700; }
        QLabel#section { color:#385951; font-weight:600; }
        QLabel#temperature, QLabel#humidity, QLabel#ledState { font-size:22px; font-weight:600; }
        QLabel#connectionState { color:#285950; font-weight:600; }
        QLabel#feedback, QLabel#sampleState { color:#3c5a53; }
        QPushButton, QLineEdit, QSpinBox { border:1px solid #bdcdc5; border-radius:5px;
                                           background:white; padding:5px 9px; }
        QPushButton:enabled:hover { background:#e4f1eb; }
        QPushButton:disabled { color:#81948e; background:#eef2f0; }
        QPushButton#connectButton { background:#225949; color:white; border-color:#225949; }
        QTreeWidget { background:white; alternate-background-color:#f7faf8; border:0; }
        QHeaderView::section { background:#eef4f0; border:0; padding:4px; }
    )"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto *surface = new QWidget;
    surface->setObjectName("surface");
    auto *page = new QVBoxLayout(surface);
    page->setContentsMargins(18, 14, 18, 12);
    page->setSpacing(10);
    auto *header = new QHBoxLayout;
    header->addWidget(label(QStringLiteral("设备控制台"), "title"));
    header->addStretch();
    backend_ = label(QString(), "backend");
    connectionState_ = label(QStringLiteral("未连接"), "connectionState");
    header->addWidget(backend_);
    header->addSpacing(10);
    header->addWidget(connectionState_);
    page->addLayout(header);

    auto *connection = new QHBoxLayout;
    connection->addWidget(label(QStringLiteral("地址")));
    host_ = new QLineEdit(QStringLiteral("127.0.0.1"));
    host_->setObjectName("host");
    host_->setAccessibleName(QStringLiteral("设备服务地址"));
    host_->setMaxLength(253);
    connection->addWidget(host_, 1);
    connection->addWidget(label(QStringLiteral("端口")));
    port_ = new QSpinBox;
    port_->setObjectName("port");
    port_->setRange(1, 65535);
    port_->setValue(8765);
    connection->addWidget(port_);
    connectButton_ = new QPushButton;
    connectButton_->setObjectName("connectButton");
    connection->addWidget(connectButton_);
    page->addLayout(connection);

    auto *devices = new QHBoxLayout;
    auto *light = card(devices, QStringLiteral("照明 · LED"));
    ledState_ = label(QStringLiteral("状态未知"), "ledState");
    light->addWidget(ledState_);
    auto *actions = new QHBoxLayout;
    ledOn_ = new QPushButton(QStringLiteral("开灯"));
    ledOff_ = new QPushButton(QStringLiteral("关灯"));
    ledOn_->setObjectName("ledOn");
    ledOff_->setObjectName("ledOff");
    actions->addWidget(ledOn_);
    actions->addWidget(ledOff_);
    light->addLayout(actions);
    auto *environment = card(devices, QStringLiteral("环境 · 温度 / 相对湿度"));
    auto *values = new QHBoxLayout;
    temperature_ = label(QStringLiteral("— °C"), "temperature");
    humidity_ = label(QStringLiteral("— %"), "humidity");
    values->addWidget(temperature_);
    values->addWidget(humidity_);
    environment->addLayout(values);
    sampleState_ = label(QStringLiteral("等待读取"), "sampleState");
    sampleState_->setWordWrap(true);
    environment->addWidget(sampleState_);
    auto *sampleControls = new QHBoxLayout;
    readSensor_ = new QPushButton(QStringLiteral("采集一次"));
    readSensor_->setObjectName("readSensor");
    autoRead_ = new QCheckBox(QStringLiteral("每 5 秒"));
    autoRead_->setObjectName("autoRead");
    sampleControls->addWidget(readSensor_);
    sampleControls->addWidget(autoRead_);
    environment->addLayout(sampleControls);
    page->addLayout(devices);

    auto *samplesRow = new QHBoxLayout;
    auto *samples = card(samplesRow, QStringLiteral("最近采样记录"));
    history_ = new QTreeWidget;
    history_->setObjectName("history");
    history_->setRootIsDecorated(false);
    history_->setAlternatingRowColors(true);
    history_->setHeaderLabels({QStringLiteral("接收时间"), QStringLiteral("温度 (°C)"),
                               QStringLiteral("湿度 (%RH)")});
    history_->header()->setSectionResizeMode(QHeaderView::Stretch);
    history_->setMinimumHeight(95);
    samples->addWidget(history_);
    page->addLayout(samplesRow, 1);
    feedback_ = label(QStringLiteral("输入设备服务地址并连接"), "feedback");
    feedback_->setWordWrap(true);
    page->addWidget(feedback_);
    scroll->setWidget(surface);
    outer->addWidget(scroll);
}

void HomePanel::connectOrStop()
{
    if (online_ || connecting_) {
        markOffline(QStringLiteral("已断开连接"));
        return;
    }
    if (host_->text().trimmed().isEmpty()) {
        feedback_->setText(QStringLiteral("请输入主机名或 IP 地址"));
        host_->setFocus();
        return;
    }
    connecting_ = true;
    connectionState_->setText(QStringLiteral("连接中"));
    feedback_->setText(QStringLiteral("正在建立 TCP 连接…"));
    updateControls();
    connectionTimer_->start(5000);
    socket_->connectToHost(host_->text().trimmed(), static_cast<quint16>(port_->value()));
}

void HomePanel::onConnected()
{
    connectionTimer_->stop();
    connecting_ = false;
    online_ = true;
    history_->clear();
    connectionState_->setText(QStringLiteral("已连接"));
    feedback_->setText(QStringLiteral("正在查询设备状态"));
    updateControls();
    sendRequest("system.status");
    sendRequest("led.get");
}

void HomePanel::markOffline(const QString &reason)
{
    online_ = false;
    connecting_ = false;
    connectionTimer_->stop();
    pending_.clear();
    socket_->abort();
    autoRead_->setChecked(false);
    connectionState_->setText(QStringLiteral("未连接"));
    backend_->clear();
    ledState_->setText(QStringLiteral("状态未知"));
    temperature_->setText(QStringLiteral("— °C"));
    humidity_->setText(QStringLiteral("— %"));
    sampleState_->setText(QStringLiteral("等待读取"));
    feedback_->setText(reason);
    updateControls();
}

bool HomePanel::isPending(const QString &method) const
{
    for (const auto &request : pending_)
        if (request.method == method)
            return true;
    return false;
}

void HomePanel::updateControls()
{
    host_->setEnabled(!online_ && !connecting_);
    port_->setEnabled(!online_ && !connecting_);
    connectButton_->setText(online_ ? QStringLiteral("断开") :
                            connecting_ ? QStringLiteral("取消") : QStringLiteral("连接"));
    const bool ledReady = online_ && !isPending("led.set") && !isPending("led.get");
    ledOn_->setEnabled(ledReady);
    ledOff_->setEnabled(ledReady);
    readSensor_->setEnabled(online_ && !isPending("sensor.read"));
    readSensor_->setText(isPending("sensor.read") ? QStringLiteral("采集中…") : QStringLiteral("采集一次"));
    autoRead_->setEnabled(online_);
}

void HomePanel::sendRequest(const QString &method, const QJsonObject &params)
{
    if (!online_ || isPending(method))
        return;
    const auto id = QString::number(nextId_++);
    const QJsonObject message{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}};
    const auto frame = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
    pending_.insert(id, {method, clock_.elapsed() + RpcDeadlineMs});
    if (socket_->write(frame) != frame.size()) {
        markOffline(QStringLiteral("请求发送失败；请重新连接并确认设备状态"));
        return;
    }
    updateControls();
}

void HomePanel::receiveFrames()
{
    while (online_ && socket_->canReadLine()) {
        const auto frame = socket_->readLine(MaxFrame + 2);
        if (!frame.endsWith('\n') || frame.size() - 1 > MaxFrame) {
            markOffline(QStringLiteral("服务响应超过长度限制"));
            return;
        }
        const auto doc = QJsonDocument::fromJson(frame);
        if (!doc.isObject()) {
            markOffline(QStringLiteral("服务返回了无效的 JSON 帧"));
            return;
        }
        processResponse(doc.object());
    }
    if (online_ && socket_->bytesAvailable() > MaxFrame)
        markOffline(QStringLiteral("服务响应超过长度限制"));
}

void HomePanel::processResponse(const QJsonObject &response)
{
    const QString id = response.value("id").toString();
    if (response.value("jsonrpc").toString() != "2.0" || id.isEmpty()) {
        markOffline(QStringLiteral("收到无效的 JSON-RPC 响应"));
        return;
    }
    if (!pending_.contains(id))
        return; // A response may arrive after the local request deadline.
    const auto method = pending_.take(id).method;
    const auto result = response.value("result").toObject();
    if (response.contains("error")) {
        reportFailure(method, remoteError(response.value("error").toObject()));
    } else if (method == "system.status" && result.value("backend").isString()) {
        const QString backend = result.value("backend").toString();
        if (backend == "sim" || backend == "linux")
            backend_->setText(backend == "sim" ? QStringLiteral("模拟设备") : QStringLiteral("Linux 设备"));
        else
            reportFailure(method, QStringLiteral("服务返回未知设备类型"));
    } else if (method.startsWith("led.") && result.value("on").isBool()) {
        ledState_->setText(result.value("on").toBool() ? QStringLiteral("已点亮") : QStringLiteral("已熄灭"));
        feedback_->setText(QStringLiteral("已确认照明状态"));
    } else if (method == "sensor.read" && result.value("temperature_c").isDouble() &&
               result.value("humidity_pct").isDouble()) {
        const auto t = QString::number(result.value("temperature_c").toDouble(), 'f', 1);
        const auto h = QString::number(result.value("humidity_pct").toDouble(), 'f', 1);
        temperature_->setText(t + QStringLiteral(" °C"));
        humidity_->setText(h + QStringLiteral(" %"));
        const auto receivedAt = QDateTime::currentDateTime().toString("HH:mm:ss");
        sampleState_->setText(QStringLiteral("最近更新 %1").arg(receivedAt));
        auto *sample = new QTreeWidgetItem({receivedAt, t, h});
        history_->insertTopLevelItem(0, sample);
        if (history_->topLevelItemCount() > MaxSamples)
            delete history_->takeTopLevelItem(MaxSamples);
        feedback_->setText(QStringLiteral("温湿度采集成功"));
    } else {
        reportFailure(method, QStringLiteral("服务响应缺少预期字段"));
    }
    updateControls();
}

void HomePanel::reportFailure(const QString &method, const QString &reason)
{
    if (method.startsWith("led."))
        ledState_->setText(QStringLiteral("状态未知"));
    if (method == "sensor.read") {
        temperature_->setText(QStringLiteral("— °C"));
        humidity_->setText(QStringLiteral("— %"));
        sampleState_->setText(reason);
    }
    feedback_->setText(method + QStringLiteral(" · ") + reason);
}

void HomePanel::tick()
{
    const auto now = clock_.elapsed();
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (it->deadlineMs > now) {
            ++it;
            continue;
        }
        const QString method = it->method;
        it = pending_.erase(it);
        reportFailure(method, QStringLiteral("客户端等待超时；请检查服务并重试"));
        updateControls();
    }
}

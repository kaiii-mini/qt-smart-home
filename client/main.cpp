#include "panel.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDebug>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName("home_panel");
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Qt 智能家居设备控制台"));
    parser.addHelpOption();
    parser.addOption({QStringLiteral("host"), QStringLiteral("设备服务地址"), "address", "127.0.0.1"});
    parser.addOption({QStringLiteral("port"), QStringLiteral("设备服务端口"), "port", "8765"});
    parser.addOption(QCommandLineOption(QStringLiteral("connect"), QStringLiteral("启动后自动连接")));
    parser.process(app);
    bool ok = false;
    const int port = parser.value("port").toInt(&ok);
    const QString host = parser.value("host").trimmed();
    if (!ok || port < 1 || port > 65535 || host.isEmpty() || host.size() > 253) {
        qCritical() << "Invalid endpoint. Use --host ADDRESS --port PORT (1..65535).";
        return 2;
    }
    HomePanel panel;
    panel.setEndpoint(host, static_cast<quint16>(port), parser.isSet("connect"));
    panel.show();
    return app.exec();
}

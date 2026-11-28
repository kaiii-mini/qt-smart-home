#include "rpcserver.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <csignal>
#include <cstdio>
#include <cstdlib>

namespace {
volatile std::sig_atomic_t shutdownRequested = 0;
void requestShutdown(int) { shutdownRequested = 1; }

int simulateSensor(QCoreApplication &app, const QString &mode) {
    if (mode == QStringLiteral("timeout")) {
        // Longer than every accepted server deadline. Also bounds lifetime
        // when the service itself is force-stopped outside normal cleanup.
        QTimer::singleShot(65000, &app, [&app] { app.exit(3); });
        return app.exec();
    }
    if (mode == QStringLiteral("error")) {
        std::fputs("Simulated sensor failure\n", stderr);
        return 3;
    }
    QTimer::singleShot(50, &app, [&app] {
        std::puts("{\"temperature_c\":23.5,\"humidity_pct\":48.0}");
        std::fflush(stdout);
        app.quit();
    });
    return app.exec();
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("home_server");
    const auto rawArgs = app.arguments();
    if (rawArgs.size() == 3 && rawArgs.at(1) == QStringLiteral("--simulate-sensor"))
        return simulateSensor(app, rawArgs.at(2));

    QCommandLineParser parser;
    parser.setApplicationDescription("Smart home device service (JSON-RPC over newline-delimited TCP)");
    parser.addHelpOption();
    parser.addOption({QStringLiteral("host"), "Listen address", "address", "127.0.0.1"});
    parser.addOption({QStringLiteral("port"), "Listen port (0 chooses a free port)", "port", "8765"});
    parser.addOption({QStringLiteral("backend"), "Device backend: sim or linux", "backend", "sim"});
    parser.addOption({QStringLiteral("sim-mode"), "Simulated sensor: normal, timeout or error", "mode", "normal"});
    parser.addOption({QStringLiteral("led-path"), "Linux LED class brightness file", "path"});
    parser.addOption({QStringLiteral("sensor-program"), "Sensor helper executable", "path"});
    parser.addOption({QStringLiteral("timeout-ms"), "Sensor deadline (1..60000 ms)", "ms", "1500"});
    parser.process(app);
    bool portOk = false, timeoutOk = false;
    const int port = parser.value("port").toInt(&portOk);
    const int deadline = parser.value("timeout-ms").toInt(&timeoutOk);
    QHostAddress host;
    DeviceConfig config{parser.value("backend"), parser.value("led-path"),
                        parser.value("sensor-program"), parser.value("sim-mode"), deadline};
    if (!parser.positionalArguments().isEmpty() || !host.setAddress(parser.value("host"))
        || !portOk || port < 0 || port > 65535 || !timeoutOk || deadline < 1 || deadline > 60000
        || (config.backend != "sim" && config.backend != "linux")
        || (config.backend == "linux" && (config.ledPath.isEmpty() || config.sensorProgram.isEmpty()))
        || !QStringList{"normal", "error", "timeout"}.contains(config.simulationMode)) {
        std::fputs("Invalid arguments. Linux backend needs --led-path and --sensor-program. See --help.\n", stderr);
        return 2;
    }
    RpcServer server(config);
    if (!server.listen(host, static_cast<quint16>(port))) {
        std::fprintf(stderr, "Listen failed: %s\n", qPrintable(server.errorString()));
        return 1;
    }
    // Signal handlers only set a flag. All Qt operations remain on the event-loop thread.
    std::signal(SIGINT, requestShutdown);
    std::signal(SIGTERM, requestShutdown);
#ifdef SIGBREAK
    std::signal(SIGBREAK, requestShutdown);
#endif
    QTimer shutdownCheck;
    QElapsedTimer stopping;
    QObject::connect(&shutdownCheck, &QTimer::timeout, &app, [&] {
        if (!shutdownRequested) return;
        if (!stopping.isValid()) {
            stopping.start();
            server.shutdown();
        }
        if (!server.sensorRunning()) {
            app.quit();
        } else if (stopping.elapsed() > 1500) {
            // A Linux task in uninterruptible driver I/O may not reap after SIGKILL.
            // Avoid Qt waiting in the QProcess destructor on this exceptional path.
            std::fputs("Sensor helper has not exited after kill; terminating service\n", stderr);
            std::fflush(stderr);
            std::_Exit(2);
        }
    });
    shutdownCheck.start(25);
    std::printf("LISTENING %s %u\n", qPrintable(host.toString()), static_cast<unsigned>(server.port()));
    std::fflush(stdout);
    return app.exec();
}

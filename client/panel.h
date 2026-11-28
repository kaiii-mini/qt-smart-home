#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTcpSocket;
class QTimer;
class QTreeWidget;

class HomePanel final : public QWidget {
public:
    explicit HomePanel(QWidget *parent = nullptr);
    ~HomePanel() override;
    void setEndpoint(const QString &host, quint16 port, bool autoConnect);

private:
    struct Request {
        QString method;
        qint64 deadlineMs;
    };

    void buildUi();
    void connectOrStop();
    void onConnected();
    void markOffline(const QString &reason);
    void receiveFrames();
    void processResponse(const QJsonObject &response);
    void sendRequest(const QString &method, const QJsonObject &params = {});
    void tick();
    void updateControls();
    void reportFailure(const QString &method, const QString &reason);
    bool isPending(const QString &method) const;

    QTcpSocket *socket_;
    QTimer *connectionTimer_;
    QTimer *sampleTimer_;
    QLabel *connectionState_;
    QLabel *backend_;
    QLineEdit *host_;
    QSpinBox *port_;
    QPushButton *connectButton_;
    QLabel *ledState_;
    QPushButton *ledOn_;
    QPushButton *ledOff_;
    QLabel *temperature_;
    QLabel *humidity_;
    QLabel *sampleState_;
    QPushButton *readSensor_;
    QCheckBox *autoRead_;
    QLabel *feedback_;
    QTreeWidget *history_;
    QElapsedTimer clock_;
    QHash<QString, Request> pending_;
    quint64 nextId_ = 1;
    bool connecting_ = false;
    bool online_ = false;
};

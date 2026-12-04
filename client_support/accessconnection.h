#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QTcpSocket>
#include <QTimer>

class AccessConnection : public QObject
{
    Q_OBJECT

public:
    explicit AccessConnection(QObject *parent = nullptr);
    ~AccessConnection() override;
    void start(const QString &host, quint16 port);
    void stop();
    bool isOnline() const;
    QString send(const QJsonObject &request);

signals:
    void statusChanged(bool online, const QString &message);
    void replyReceived(const QJsonObject &reply);

private:
    void connectSocket();
    void retry(const QString &message);
    void onRead();

    QTcpSocket socket_;
    QTimer reconnect_;
    QTimer heartbeat_;
    QTimer connectTimeout_;
    QElapsedTimer lastPong_;
    QByteArray buffer_;
    QString host_;
    quint16 port_ = 0;
    bool active_ = false;
};

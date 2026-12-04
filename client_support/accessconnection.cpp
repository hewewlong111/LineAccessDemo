#include "accessconnection.h"
#include "protocol.h"

#include <QUuid>

AccessConnection::AccessConnection(QObject *parent) : QObject(parent)
{
    reconnect_.setSingleShot(true);
    reconnect_.setInterval(2000);
    connectTimeout_.setSingleShot(true);
    connectTimeout_.setInterval(5000);
    heartbeat_.setInterval(5000);
    socket_.setReadBufferSize(wire::MaxBodySize + 4);

    connect(&reconnect_, &QTimer::timeout, this, &AccessConnection::connectSocket);
    connect(&connectTimeout_, &QTimer::timeout, this, [this] {
        retry(QStringLiteral("连接超时，正在重试"));
    });
    connect(&socket_, &QTcpSocket::connected, this, [this] {
        connectTimeout_.stop();
        reconnect_.stop();
        buffer_.clear();
        lastPong_.start();
        heartbeat_.start();
        emit statusChanged(true, QStringLiteral("已连接 %1:%2").arg(host_).arg(port_));
    });
    connect(&socket_, &QTcpSocket::disconnected, this, [this] {
        retry(QStringLiteral("连接已断开，正在重试"));
    });
    connect(&socket_, &QTcpSocket::errorOccurred, this, [this] {
        retry(QStringLiteral("连接失败，正在重试（%1）").arg(socket_.errorString()));
    });
    connect(&socket_, &QTcpSocket::readyRead, this, &AccessConnection::onRead);
    connect(&heartbeat_, &QTimer::timeout, this, [this] {
        if (lastPong_.hasExpired(15000)) {
            retry(QStringLiteral("心跳超时，正在重试"));
            return;
        }
        send({{QStringLiteral("op"), QStringLiteral("ping")}});
    });
}

AccessConnection::~AccessConnection()
{
    disconnect(&socket_, nullptr, this, nullptr);
    socket_.abort();
}

void AccessConnection::start(const QString &host, quint16 port)
{
    active_ = false;
    reconnect_.stop();
    heartbeat_.stop();
    connectTimeout_.stop();
    socket_.abort();
    buffer_.clear();
    host_ = host.trimmed();
    port_ = port;
    active_ = !host_.isEmpty() && port_ != 0;
    if (active_)
        connectSocket();
    else
        emit statusChanged(false, QStringLiteral("请填写服务器地址和端口"));
}

void AccessConnection::stop()
{
    active_ = false;
    reconnect_.stop();
    heartbeat_.stop();
    connectTimeout_.stop();
    socket_.abort();
    buffer_.clear();
    emit statusChanged(false, QStringLiteral("已断开连接"));
}

bool AccessConnection::isOnline() const
{
    return socket_.state() == QAbstractSocket::ConnectedState && !reconnect_.isActive();
}

QString AccessConnection::send(const QJsonObject &request)
{
    if (!isOnline())
        return {};

    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QJsonObject message = request;
    message.insert(QStringLiteral("id"), id);
    const QByteArray frame = wire::encode(message);
    if (frame.isEmpty())
        return {};
    if (socket_.write(frame) != frame.size()) {
        retry(QStringLiteral("发送失败，正在重试"));
        return {};
    }
    return id;
}

void AccessConnection::connectSocket()
{
    if (!active_)
        return;
    emit statusChanged(false, QStringLiteral("正在连接 %1:%2…").arg(host_).arg(port_));
    connectTimeout_.start();
    socket_.connectToHost(host_, port_);
}

void AccessConnection::retry(const QString &message)
{
    if (!active_ || reconnect_.isActive())
        return;
    heartbeat_.stop();
    connectTimeout_.stop();
    reconnect_.start();
    socket_.abort();
    buffer_.clear();
    emit statusChanged(false, message);
}

void AccessConnection::onRead()
{
    buffer_.append(socket_.readAll());
    QList<QJsonObject> messages;
    QString error;
    if (!wire::take(buffer_, messages, error)) {
        retry(error);
        return;
    }
    for (const auto &reply : messages) {
        if (reply.value(QStringLiteral("op")).toString() == QStringLiteral("ping")) {
            if (reply.value(QStringLiteral("ok")).toBool())
                lastPong_.restart();
            continue;
        }
        emit replyReceived(reply);
    }
}

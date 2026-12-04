#include "protocol.h"
#include "store.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDebug>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <cmath>

namespace {
constexpr int MaxClients = 64;
constexpr int SocketIdleMs = 90000;
constexpr qint64 MaxPendingBytes = 2 * wire::MaxBodySize;

bool readText(const QJsonObject &object, const QString &key, qsizetype maxLength,
              bool required, QString &text)
{
    const QJsonValue value = object.value(key);
    if (!value.isString() && !(value.isUndefined() && !required))
        return false;

    const QString trimmed = value.toString().trimmed();
    text = trimmed.isEmpty() ? QStringLiteral("") : trimmed;
    return text.size() <= maxLength && !text.contains(QChar::Null) && (!required || !text.isEmpty());
}

QJsonObject errorReply(QJsonObject reply, const QString &message)
{
    reply["ok"] = false;
    reply["message"] = message;
    return reply;
}

QJsonObject handleRequest(Store &store, double threshold, const QJsonObject &request)
{
    QString op;
    QString id;
    const bool validOp = readText(request, "op", 32, true, op);
    const bool validId = readText(request, "id", 64, true, id);
    QJsonObject reply{{"op", op}, {"id", id}, {"ok", true}};
    const QString dbError = QStringLiteral("数据库操作失败，请检查服务端日志");
    if (!validId || !validOp)
        return errorReply(reply, QStringLiteral("请求编号或操作无效"));

    if (op == "ping")
        return reply;

    if (op == "enroll") {
        Person person;
        FaceVector feature;
        if (!readText(request, "employeeNo", 64, true, person.employeeNo)
            || !readText(request, "name", 80, true, person.name)
            || !readText(request, "department", 80, false, person.department)
            || !readText(request, "workstation", 64, false, person.workstation))
            return errorReply(reply, QStringLiteral("请填写有效的工号、姓名及可选的部门和工位"));
        if (!decodeFeature(request.value("feature"), feature))
            return errorReply(reply, QStringLiteral("人脸特征无效"));
        if (!store.enroll(person, feature))
            return errorReply(reply, dbError);

        reply["message"] = QStringLiteral("录入成功");
        return reply;
    }

    if (op == "verify") {
        QString workstation;
        FaceVector feature;
        if (!readText(request, "workstation", 64, false, workstation))
            return errorReply(reply, QStringLiteral("工位编号无效"));
        if (!decodeFeature(request.value("feature"), feature))
            return errorReply(reply, QStringLiteral("人脸特征无效"));

        QJsonObject record;
        if (!store.verify(feature, threshold, workstation, record))
            return errorReply(reply, dbError);
        for (auto it = record.constBegin(); it != record.constEnd(); ++it)
            reply.insert(it.key(), it.value());

        if (record.value("granted").toBool())
            reply["message"] = QStringLiteral("通行通过");
        else if (!record.value("employeeNo").toString().isEmpty())
            reply["message"] = QStringLiteral("无此工位权限");
        else
            reply["message"] = QStringLiteral("未找到匹配人员");
        return reply;
    }

    if (op == "history") {
        QString employeeNo;
        if (!readText(request, "employeeNo", 64, false, employeeNo))
            return errorReply(reply, QStringLiteral("工号无效"));
        const QJsonValue requestedLimit = request.value("limit");
        int limit = 50;
        if (!requestedLimit.isUndefined()) {
            limit = requestedLimit.toInt();
            if (limit < 1 || limit > 200)
                return errorReply(reply, QStringLiteral("记录条数须为 1 到 200 的整数"));
        }

        QJsonArray rows;
        if (!store.history(employeeNo, limit, rows))
            return errorReply(reply, dbError);
        reply["rows"] = rows;
        return reply;
    }

    return errorReply(reply, QStringLiteral("未知操作"));
}

class Session final : public QObject {
public:
    Session(QTcpSocket *socket, Store &store, double threshold)
        : QObject(socket), socket_(socket), store_(store), threshold_(threshold)
    {
        socket_->setReadBufferSize(MaxPendingBytes);
        idleTimer_.setSingleShot(true);
        idleTimer_.setInterval(SocketIdleMs);
        connect(&idleTimer_, &QTimer::timeout, socket_, &QTcpSocket::abort);
        connect(socket_, &QTcpSocket::readyRead, this, [this] { receive(); });

        idleTimer_.start();
        if (socket_->bytesAvailable() > 0)
            receive();
    }

private:
    void receive()
    {
        idleTimer_.start();
        pending_.append(socket_->readAll());
        QList<QJsonObject> requests;
        QString error;
        if (!wire::take(pending_, requests, error)) {
            qWarning().noquote() << "关闭无效连接：" << error;
            socket_->abort();
            return;
        }
        for (const QJsonObject &request : requests) {
            if (socket_->bytesToWrite() >= MaxPendingBytes) {
                socket_->abort();
                return;
            }
            const QByteArray frame = wire::encode(handleRequest(store_, threshold_, request));
            if (frame.isEmpty() || socket_->write(frame) != frame.size()) {
                socket_->abort();
                return;
            }
        }
    }

    QTcpSocket *socket_;
    Store &store_;
    double threshold_;
    QByteArray pending_;
    QTimer idleTimer_;
};
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName("access_server");
    app.setApplicationVersion("1.0");

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("产线人员身份核验与门禁管理服务端"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption address("address", QStringLiteral("监听 IP 地址"), "ip", "127.0.0.1");
    const QCommandLineOption port("port", QStringLiteral("监听 TCP 端口"), "port",
                                  QString::number(wire::DefaultPort));
    const QCommandLineOption database("db", QStringLiteral("SQLite 数据库文件路径"), "path",
                                      "line-access.sqlite");
    const QCommandLineOption threshold("threshold", QStringLiteral("SFace 余弦相似度阈值"), "value",
                                       "0.363");
    const QCommandLineOption mysql("mysql", QStringLiteral("启用 MySQL，密码读取 LINE_ACCESS_MYSQL_PASSWORD"));
    const QCommandLineOption mysqlHost("mysql-host", QStringLiteral("MySQL 服务器地址"), "host", "127.0.0.1");
    const QCommandLineOption mysqlPort("mysql-port", QStringLiteral("MySQL 服务器端口"), "port", "3306");
    const QCommandLineOption mysqlDatabase("mysql-database", QStringLiteral("已建好的 MySQL 数据库名"),
                                           "database", "line_access");
    const QCommandLineOption mysqlUser("mysql-user", QStringLiteral("MySQL 用户名"), "user", "root");
    parser.addOptions({address, port, database, threshold, mysql, mysqlHost, mysqlPort, mysqlDatabase, mysqlUser});
    parser.process(app);

    bool portOk = false;
    bool mysqlPortOk = false;
    bool thresholdOk = false;
    const quint16 listenPort = parser.value(port).toUShort(&portOk);
    const quint16 mysqlListenPort = parser.value(mysqlPort).toUShort(&mysqlPortOk);
    const double scoreThreshold = parser.value(threshold).toDouble(&thresholdOk);
    QHostAddress listenAddress;
    if (!listenAddress.setAddress(parser.value(address)) || !portOk || listenPort == 0
        || !thresholdOk || !std::isfinite(scoreThreshold) || scoreThreshold < -1.0 || scoreThreshold > 1.0
        || (parser.isSet(mysql) && (!mysqlPortOk || mysqlListenPort == 0))) {
        qCritical().noquote() << "监听地址、端口或相似度阈值无效，可运行 access_server --help 查看参数。";
        return 1;
    }

    DatabaseConfig config;
    config.mysql = parser.isSet(mysql);
    config.path = parser.value(database);
    config.host = parser.value(mysqlHost);
    config.port = mysqlListenPort;
    config.database = parser.value(mysqlDatabase);
    config.user = parser.value(mysqlUser);
    config.password = qEnvironmentVariable("LINE_ACCESS_MYSQL_PASSWORD");

    Store store;
    if (!store.open(config))
        return 1;

    int connected = 0;
    QTcpServer listener;
    listener.setMaxPendingConnections(MaxClients);
    QObject::connect(&listener, &QTcpServer::newConnection, &listener, [&] {
        while (listener.hasPendingConnections()) {
            QTcpSocket *socket = listener.nextPendingConnection();
            if (connected >= MaxClients) {
                socket->abort();
                socket->deleteLater();
                continue;
            }

            ++connected;
            QObject::connect(socket, &QTcpSocket::disconnected, socket, [socket, &connected] {
                --connected;
                socket->deleteLater();
            });
            new Session(socket, store, scoreThreshold);
        }
    });

    if (!listener.listen(listenAddress, listenPort)) {
        qCritical().noquote() << "无法监听 TCP 端口：" << listener.errorString();
        return 1;
    }
    qInfo().noquote() << "服务已启动，监听" << listener.serverAddress().toString()
                      << "端口" << listener.serverPort()
                      << "数据库" << (config.mysql ? "MySQL " + config.database : "SQLite " + config.path);
    return app.exec();
}

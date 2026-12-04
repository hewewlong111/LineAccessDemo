#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>

namespace wire {
inline constexpr quint16 DefaultPort = 45454;
inline constexpr quint32 MaxBodySize = 1024 * 1024;

QByteArray encode(const QJsonObject &message);
bool take(QByteArray &buffer, QList<QJsonObject> &messages, QString &error);
}

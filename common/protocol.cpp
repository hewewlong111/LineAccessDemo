#include "protocol.h"

#include <QJsonDocument>
#include <QtEndian>

namespace wire {
namespace {
constexpr qsizetype HeaderSize = sizeof(quint32);
}

QByteArray encode(const QJsonObject &message)
{
    const QByteArray body = QJsonDocument(message).toJson(QJsonDocument::Compact);
    if (body.size() > MaxBodySize)
        return {};

    QByteArray frame(HeaderSize, Qt::Uninitialized);
    qToBigEndian(static_cast<quint32>(body.size()), frame.data());
    frame.append(body);
    return frame;
}

bool take(QByteArray &buffer, QList<QJsonObject> &messages, QString &error)
{
    qsizetype offset = 0;
    while (buffer.size() - offset >= HeaderSize) {
        const auto size = qFromBigEndian<quint32>(buffer.constData() + offset);
        if (size == 0 || size > MaxBodySize) {
            error = QStringLiteral("报文长度超出范围");
            return false;
        }
        const qsizetype frameSize = HeaderSize + size;
        if (buffer.size() - offset < frameSize)
            break;

        const auto body = QByteArray::fromRawData(buffer.constData() + offset + HeaderSize, size);
        const auto doc = QJsonDocument::fromJson(body);
        if (!doc.isObject()) {
            error = QStringLiteral("报文内容不是 JSON 对象");
            return false;
        }
        messages.append(doc.object());
        offset += frameSize;
    }
    if (offset > 0)
        buffer.remove(0, offset);
    return true;
}
}

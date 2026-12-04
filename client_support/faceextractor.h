#pragma once

#include <QImage>
#include <QJsonArray>
#include <QString>
#include <memory>

class FaceExtractor
{
public:
    FaceExtractor();
    ~FaceExtractor();

    bool load(const QString &modelDir, QString &error);
    bool isReady() const;
    QJsonArray extract(const QImage &image, QString &error);

private:
    struct Models;
    std::unique_ptr<Models> models_;
};

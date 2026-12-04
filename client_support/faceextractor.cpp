#include "faceextractor.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <opencv2/imgproc.hpp>
#include <opencv2/objdetect/face.hpp>
#include <cmath>
#include <vector>

namespace {
const auto DetectorFile = QStringLiteral("face_detection_yunet_2023mar.onnx");
const auto RecognizerFile = QStringLiteral("face_recognition_sface_2021dec.onnx");

std::vector<uchar> readModel(const QDir &directory, const QString &name, QString &error)
{
    QFile file(directory.filePath(name));
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("无法读取模型 %1（%2）").arg(file.fileName(), file.errorString());
        return {};
    }
    const QByteArray data = file.readAll();
    if (data.size() < 1024) {
        error = QStringLiteral("模型文件不完整：%1").arg(file.fileName());
        return {};
    }
    return {data.cbegin(), data.cend()};
}
}

struct FaceExtractor::Models
{
    cv::Ptr<cv::FaceDetectorYN> detector;
    cv::Ptr<cv::FaceRecognizerSF> recognizer;
};

FaceExtractor::FaceExtractor() = default;
FaceExtractor::~FaceExtractor() = default;

bool FaceExtractor::load(const QString &modelDir, QString &error)
{
    error.clear();
    models_.reset();
    const QDir directory(modelDir);
    const auto detectorData = readModel(directory, DetectorFile, error);
    if (detectorData.empty())
        return false;
    const auto recognizerData = readModel(directory, RecognizerFile, error);
    if (recognizerData.empty())
        return false;

    try {
        auto models = std::make_unique<Models>();
        models->detector = cv::FaceDetectorYN::create("onnx", detectorData, {}, {320, 320});
        models->recognizer = cv::FaceRecognizerSF::create("onnx", recognizerData, {});
        models_ = std::move(models);
        return true;
    } catch (const cv::Exception &exception) {
        qWarning().noquote() << exception.what();
        error = QStringLiteral("无法初始化人脸模型，请检查 ONNX 文件与 OpenCV 版本");
        return false;
    }
}

bool FaceExtractor::isReady() const
{
    return models_ != nullptr;
}

QJsonArray FaceExtractor::extract(const QImage &image, QString &error)
{
    error.clear();
    if (!models_ || image.isNull()) {
        error = QStringLiteral("请确认人脸模型已加载，并提供有效图像");
        return {};
    }

    QImage resized = image;
    constexpr int MaxSide = 640;
    if (image.width() > MaxSide || image.height() > MaxSide)
        resized = image.scaled(MaxSide, MaxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    auto color = resized.convertToFormat(QImage::Format_BGR888);
    const cv::Mat source(color.height(), color.width(), CV_8UC3, color.bits(), color.bytesPerLine());

    try {
        cv::Mat faces;
        models_->detector->setInputSize(source.size());
        models_->detector->detect(source, faces);
        if (faces.rows != 1) {
            error = faces.empty() ? QStringLiteral("未检测到人脸，请正对摄像头或换一张清晰的照片")
                                  : QStringLiteral("检测到多张人脸，请确保画面中只有一张脸");
            return {};
        }

        cv::Mat aligned;
        cv::Mat feature;
        models_->recognizer->alignCrop(source, faces.row(0), aligned);
        models_->recognizer->feature(aligned, feature);
        if (feature.type() != CV_32FC1 || feature.total() != 128 || !cv::checkRange(feature)) {
            error = QStringLiteral("模型返回了无效的人脸特征");
            return {};
        }

        const double length = cv::norm(feature);
        if (!std::isfinite(length) || length <= 0.0) {
            error = QStringLiteral("模型返回了无效的人脸特征");
            return {};
        }

        QJsonArray result;
        const auto values = feature.reshape(1, 1);
        for (int index = 0; index < values.cols; ++index)
            result.append(values.at<float>(0, index) / length);
        return result;
    } catch (const cv::Exception &exception) {
        qWarning().noquote() << exception.what();
        error = QStringLiteral("提取人脸特征失败，请尝试清晰的正脸图像");
        return {};
    }
}

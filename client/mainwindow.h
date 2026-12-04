#pragma once

#include "accessconnection.h"
#include "faceextractor.h"

#include <QFutureWatcher>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QMainWindow>
#include <QMediaCaptureSession>
#include <QTimer>
#include <QVideoFrame>

#include <memory>

class CameraImageView;
class QCamera;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTabWidget;
class QTableWidget;
class QVideoWidget;

class MainWindow final : public QMainWindow
{
public:
    explicit MainWindow(QWidget *parent = nullptr);

private:
    enum class FaceOperation { Load, Enroll, Verify };

    struct FaceResult {
        QJsonArray feature;
        QString error;
    };

    QWidget *buildHeader();
    QWidget *buildCapturePanel();
    QWidget *buildEnrollmentPage();
    QWidget *buildVerificationPage();
    QWidget *buildHistoryPage();

    void connectToServer();
    void updateControls();
    void onConnectionStatus(bool online, const QString &message);
    void onReply(const QJsonObject &reply);

    void toggleCamera();
    void startCamera();
    void stopCamera();
    void importImage();
    QImage currentImage() const;

    void loadFaceModels();
    void beginEnrollment();
    void beginVerification();
    void extractFeature(FaceOperation operation, const QJsonObject &request);
    void onFaceFinished();

    void requestHistory();
    void showHistory(const QJsonArray &rows);
    void showVerification(const QJsonObject &reply);
    void showDoorState(bool unlocked);

    AccessConnection m_connection;
    QMediaCaptureSession m_captureSession;
    QCamera *m_camera = nullptr;
    QVideoFrame m_cameraFrame;
    QImage m_importedImage;

    std::shared_ptr<FaceExtractor> m_extractor;
    QFutureWatcher<FaceResult> m_faceWatcher;
    FaceOperation m_faceOperation = FaceOperation::Load;
    QJsonObject m_faceRequest;
    QString m_faceRequestId;
    QString m_historyRequestId;
    int m_connectionEpoch = 0;
    int m_faceConnectionEpoch = 0;
    bool m_faceWorking = false;
    bool m_modelsReady = false;
    QTimer m_liveTimer;
    QTimer m_doorTimer;

    QTabWidget *m_tabs = nullptr;
    QLineEdit *m_host = nullptr;
    QSpinBox *m_port = nullptr;
    QLabel *m_connectionStatus = nullptr;
    QLabel *m_modelStatus = nullptr;
    QLabel *m_captureStatus = nullptr;
    QStackedWidget *m_captureStack = nullptr;
    CameraImageView *m_imageView = nullptr;
    QVideoWidget *m_videoView = nullptr;
    QPushButton *m_cameraButton = nullptr;

    QLineEdit *m_employeeNo = nullptr;
    QLineEdit *m_name = nullptr;
    QLineEdit *m_department = nullptr;
    QLineEdit *m_enrollWorkstation = nullptr;
    QPushButton *m_enrollButton = nullptr;
    QLabel *m_enrollStatus = nullptr;

    QPushButton *m_verifyButton = nullptr;
    QLineEdit *m_verifyWorkstation = nullptr;
    QCheckBox *m_liveCheck = nullptr;
    QLabel *m_verifyStatus = nullptr;
    QLabel *m_verifiedPerson = nullptr;
    QLabel *m_verifyDetails = nullptr;
    QLabel *m_doorStatus = nullptr;

    QLineEdit *m_historyEmployeeNo = nullptr;
    QPushButton *m_historyButton = nullptr;
    QTableWidget *m_historyTable = nullptr;
    QLabel *m_historyStatus = nullptr;
};

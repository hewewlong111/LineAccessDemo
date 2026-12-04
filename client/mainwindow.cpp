#include "mainwindow.h"

#include "protocol.h"

#include <QCamera>
#include <QCameraDevice>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHeaderView>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QMediaDevices>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVideoSink>
#include <QVideoWidget>
#include <QtConcurrentRun>

namespace {

const auto Stylesheet = R"(
    QMainWindow, QWidget#root { background: #eef2f3; color: #182b32; }
    QFrame#header, QFrame#capturePanel, QTabWidget::pane {
        background: #ffffff; border: 1px solid #d6e1e2; border-radius: 10px;
    }
    QScrollArea, QWidget#formPage, QWidget#historyPage { background: #ffffff; border: 0; }
    QLabel { color: #20343c; }
    QLabel#appTitle { font-size: 23px; font-weight: 700; }
    QLabel#sectionTitle { font-size: 17px; font-weight: 700; }
    QLabel#resultTitle { font-size: 24px; font-weight: 700; }
    QLabel[muted="true"], QLabel[tone="muted"] { color: #52656c; }
    QLabel[tone="success"] { color: #0d694f; }
    QLabel[tone="error"] { color: #ad3129; }
    QLabel#door {
        border-radius: 7px; border: 1px solid #d5e1e4; background: #f2f6f7;
        padding: 8px 12px; font-weight: 700;
    }
    QLabel#door[tone="success"] { background: #e7f5ee; border-color: #b5d9ca; }
    QLineEdit, QSpinBox {
        background: #ffffff; color: #192e34; border: 1px solid #bacbce;
        border-radius: 6px; min-height: 22px; padding: 4px 7px;
        selection-background-color: #126956; selection-color: white;
    }
    QLineEdit:focus, QSpinBox:focus { border-color: #167965; }
    QPushButton {
        background: #ffffff; color: #223f45; border: 1px solid #b9cdcf;
        border-radius: 6px; min-height: 22px; padding: 5px 11px;
    }
    QPushButton:hover { background: #edf6f4; border-color: #6ba99a; }
    QPushButton:pressed { background: #d8ebe6; }
    QPushButton:focus { border-color: #0d6555; }
    QPushButton[primary="true"] { background: #126956; color: #ffffff; border-color: #126956; }
    QPushButton[primary="true"]:hover { background: #0c5747; }
    QPushButton[primary="true"]:focus { border: 1px solid #17312c; }
    QPushButton:disabled, QPushButton[primary="true"]:disabled {
        background: #edf1f2; color: #65777b; border-color: #d6e0e1;
    }
    QTabWidget::pane { top: -1px; }
    QTabBar::tab {
        color: #465e64; background: #e6eeee; border: 1px solid #d6e1e2;
        border-top-left-radius: 6px; border-top-right-radius: 6px;
        padding: 8px 12px; margin-right: 3px;
    }
    QTabBar::tab:selected { color: #0d5d4b; background: #ffffff; border-bottom-color: #ffffff; }
    QTabBar::tab:focus { border-top-color: #0d6555; }
    QSplitter::handle { background: transparent; }
    QSplitter::handle:hover { background: #c9dadb; }
    QTableWidget {
        background: #ffffff; alternate-background-color: #f6f9f9; color: #20343c;
        border: 1px solid #d6e1e2; gridline-color: #e3ebeb;
        selection-background-color: #d4ece5; selection-color: #1a302c;
    }
    QHeaderView::section {
        background: #ebf2f1; color: #26444b; padding: 6px 5px;
        border: 0; border-right: 1px solid #d6e1e2; border-bottom: 1px solid #d6e1e2;
    }
)";

QLabel *plainLabel(const QString &text = {})
{
    auto *label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    return label;
}

QLabel *statusLabel(const QString &text)
{
    auto *label = plainLabel(text);
    label->setWordWrap(true);
    label->setProperty("tone", "muted");
    return label;
}

void setStatus(QLabel *label, const QString &text, const QString &tone = QStringLiteral("muted"))
{
    label->setText(text);
    if (label->property("tone").toString() == tone)
        return;
    label->setProperty("tone", tone);
    label->style()->unpolish(label);
    label->style()->polish(label);
}

QPushButton *primaryButton(const QString &text)
{
    auto *button = new QPushButton(text);
    button->setProperty("primary", true);
    return button;
}

QScrollArea *scrollPage(QWidget *page)
{
    auto *scroll = new QScrollArea;
    scroll->setWidget(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    return scroll;
}

QString shownTime(const QJsonValue &value)
{
    const QString timestamp = value.toString();
    const QDateTime parsed = QDateTime::fromString(timestamp, Qt::ISODateWithMs);
    if (parsed.isValid())
        return parsed.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    return timestamp;
}

QString shownScore(const QJsonValue &value)
{
    return value.isDouble() ? QString::number(value.toDouble(), 'f', 3) : QString{};
}

QString orDash(const QString &text)
{
    return text.isEmpty() ? QStringLiteral("—") : text;
}

QString replyMessage(const QJsonObject &reply, const QString &fallback)
{
    const QString message = reply.value(QStringLiteral("message")).toString();
    return message.isEmpty() ? fallback : message;
}

} // namespace

class CameraImageView final : public QWidget
{
public:
    CameraImageView()
    {
        setMinimumSize(230, 190);
        setAccessibleName(QStringLiteral("采集画面预览"));
    }

    void setImage(const QImage &image)
    {
        m_image = image;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(QStringLiteral("#14292f")));

        if (m_image.isNull()) {
            painter.setPen(QColor(QStringLiteral("#d5e5e7")));
            painter.drawText(rect().adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap,
                             QStringLiteral("启动摄像头或导入一张人脸图片"));
            return;
        }

        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const QSize preview = m_image.size().scaled(size(), Qt::KeepAspectRatio);
        const QRect target(QPoint((width() - preview.width()) / 2,
                                  (height() - preview.height()) / 2), preview);
        painter.drawImage(target, m_image);
    }

private:
    QImage m_image;
};

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), m_extractor(std::make_shared<FaceExtractor>())
{
    setWindowTitle(QStringLiteral("产线人员身份核验与门禁管理"));
    setMinimumSize(780, 530);
    resize(1080, 690);

    auto *root = new QWidget;
    root->setObjectName(QStringLiteral("root"));
    auto *layout = new QVBoxLayout(root);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);
    layout->addWidget(buildHeader());

    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(buildCapturePanel());

    m_tabs = new QTabWidget;
    m_tabs->addTab(scrollPage(buildEnrollmentPage()), QStringLiteral("人脸录入"));
    m_tabs->addTab(scrollPage(buildVerificationPage()), QStringLiteral("实时核验"));
    m_tabs->addTab(buildHistoryPage(), QStringLiteral("出入记录"));
    splitter->addWidget(m_tabs);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    splitter->setSizes({435, 595});
    layout->addWidget(splitter, 1);

    setCentralWidget(root);
    setStyleSheet(QString::fromUtf8(Stylesheet));

    m_liveTimer.setInterval(4000);
    m_doorTimer.setSingleShot(true);
    m_doorTimer.setInterval(3000);
    connect(&m_doorTimer, &QTimer::timeout, this, [this] { showDoorState(false); });
    connect(&m_liveTimer, &QTimer::timeout, this, [this] {
        if (m_verifyButton->isEnabled())
            beginVerification();
    });
    connect(m_liveCheck, &QCheckBox::toggled, this, [this](bool enabled) {
        if (enabled) {
            m_liveTimer.start();
            if (m_verifyButton->isEnabled())
                beginVerification();
        } else {
            m_liveTimer.stop();
        }
    });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (index != 1)
            m_liveCheck->setChecked(false);
        if (index == 2 && m_connection.isOnline())
            requestHistory();
    });

    connect(&m_connection, &AccessConnection::statusChanged, this, &MainWindow::onConnectionStatus);
    connect(&m_connection, &AccessConnection::replyReceived, this, &MainWindow::onReply);
    connect(&m_faceWatcher, &QFutureWatcher<FaceResult>::finished, this, &MainWindow::onFaceFinished);
    updateControls();
    QTimer::singleShot(0, this, &MainWindow::loadFaceModels);
    QTimer::singleShot(0, this, &MainWindow::connectToServer);
}

QWidget *MainWindow::buildHeader()
{
    auto *header = new QFrame;
    header->setObjectName(QStringLiteral("header"));

    auto *layout = new QVBoxLayout(header);
    layout->setContentsMargins(16, 11, 16, 11);
    layout->setSpacing(8);
    auto *title = plainLabel(QStringLiteral("产线人员身份核验与门禁管理"));
    title->setObjectName(QStringLiteral("appTitle"));
    layout->addWidget(title);

    auto *network = new QHBoxLayout;
    network->setSpacing(8);
    auto *hostLabel = plainLabel(QStringLiteral("服务器"));
    m_host = new QLineEdit(QStringLiteral("127.0.0.1"));
    m_host->setMaximumWidth(200);
    m_host->setMaxLength(253);
    hostLabel->setBuddy(m_host);
    auto *portLabel = plainLabel(QStringLiteral("端口"));
    m_port = new QSpinBox;
    m_port->setRange(1, 65535);
    m_port->setValue(wire::DefaultPort);
    m_port->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_port->setMaximumWidth(78);
    portLabel->setBuddy(m_port);
    auto *connectButton = new QPushButton(QStringLiteral("连接"));
    m_connectionStatus = statusLabel(QStringLiteral("服务器未连接"));

    network->addWidget(hostLabel);
    network->addWidget(m_host);
    network->addWidget(portLabel);
    network->addWidget(m_port);
    network->addWidget(connectButton);
    network->addWidget(m_connectionStatus, 1);
    layout->addLayout(network);

    connect(connectButton, &QPushButton::clicked, this, &MainWindow::connectToServer);
    connect(m_host, &QLineEdit::returnPressed, this, &MainWindow::connectToServer);
    return header;
}

QWidget *MainWindow::buildCapturePanel()
{
    auto *panel = new QFrame;
    panel->setObjectName(QStringLiteral("capturePanel"));
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(9);

    auto *title = plainLabel(QStringLiteral("采集画面"));
    title->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(title);

    m_captureStack = new QStackedWidget;
    m_imageView = new CameraImageView;
    m_videoView = new QVideoWidget;
    m_videoView->setAspectRatioMode(Qt::KeepAspectRatio);
    m_videoView->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_videoView->setAccessibleName(QStringLiteral("摄像头实时画面"));
    m_captureStack->addWidget(m_imageView);
    m_captureStack->addWidget(m_videoView);
    layout->addWidget(m_captureStack, 1);

    auto *actions = new QHBoxLayout;
    m_cameraButton = new QPushButton(QStringLiteral("启动摄像头"));
    auto *importButton = new QPushButton(QStringLiteral("导入图片"));
    actions->addWidget(m_cameraButton);
    actions->addWidget(importButton);
    actions->addStretch();
    layout->addLayout(actions);

    m_captureStatus = statusLabel(QStringLiteral("等待采集"));
    m_modelStatus = statusLabel(QStringLiteral("正在初始化人脸模型…"));
    layout->addWidget(m_captureStatus);
    layout->addWidget(m_modelStatus);

    m_camera = new QCamera(this);
    m_captureSession.setCamera(m_camera);
    m_captureSession.setVideoOutput(m_videoView);
    connect(m_cameraButton, &QPushButton::clicked, this, &MainWindow::toggleCamera);
    connect(importButton, &QPushButton::clicked, this, &MainWindow::importImage);
    connect(m_camera, &QCamera::errorOccurred, this, [this](QCamera::Error, const QString &message) {
        stopCamera();
        setStatus(m_captureStatus, QStringLiteral("摄像头无法启动 · %1").arg(message), QStringLiteral("error"));
    });
    connect(m_videoView->videoSink(), &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
        if (!m_camera->isActive() || m_captureStack->currentWidget() != m_videoView)
            return;
        const bool hadFrame = m_cameraFrame.isValid();
        m_cameraFrame = frame;
        if (hadFrame == frame.isValid())
            return;
        setStatus(m_captureStatus, frame.isValid() ? QStringLiteral("摄像头预览中") : QStringLiteral("等待摄像头画面…"));
        updateControls();
    });
    return panel;
}

QWidget *MainWindow::buildEnrollmentPage()
{
    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("formPage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(14, 15, 14, 14);
    layout->setSpacing(12);

    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setSpacing(8);
    m_employeeNo = new QLineEdit;
    m_name = new QLineEdit;
    m_department = new QLineEdit;
    m_enrollWorkstation = new QLineEdit;
    m_employeeNo->setMaxLength(64);
    m_name->setMaxLength(80);
    m_department->setMaxLength(80);
    m_enrollWorkstation->setMaxLength(64);
    m_employeeNo->setPlaceholderText(QStringLiteral("输入工号"));
    m_enrollWorkstation->setPlaceholderText(QStringLiteral("留空表示仅通行通用门禁"));
    form->addRow(QStringLiteral("工号"), m_employeeNo);
    form->addRow(QStringLiteral("姓名"), m_name);
    form->addRow(QStringLiteral("部门"), m_department);
    form->addRow(QStringLiteral("授权工位"), m_enrollWorkstation);
    layout->addLayout(form);

    m_enrollButton = primaryButton(QStringLiteral("保存人脸信息"));
    layout->addWidget(m_enrollButton, 0, Qt::AlignLeft);
    m_enrollStatus = statusLabel(QStringLiteral("请填写人员信息，并在左侧准备单人正脸画面。"));
    layout->addWidget(m_enrollStatus);
    layout->addStretch();
    connect(m_enrollButton, &QPushButton::clicked, this, &MainWindow::beginEnrollment);
    return page;
}

QWidget *MainWindow::buildVerificationPage()
{
    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("formPage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(14, 15, 14, 14);
    layout->setSpacing(10);

    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_verifyWorkstation = new QLineEdit;
    m_verifyWorkstation->setMaxLength(64);
    m_verifyWorkstation->setPlaceholderText(QStringLiteral("留空核验通用门禁"));
    form->addRow(QStringLiteral("核验工位"), m_verifyWorkstation);
    layout->addLayout(form);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(10);
    m_verifyButton = primaryButton(QStringLiteral("核验当前画面"));
    m_liveCheck = new QCheckBox(QStringLiteral("每 4 秒自动核验"));
    m_liveCheck->setToolTip(QStringLiteral("摄像头预览时可启用。每次提交均保存核验记录。"));
    actions->addWidget(m_verifyButton);
    actions->addWidget(m_liveCheck);
    actions->addStretch();
    layout->addLayout(actions);

    m_verifyStatus = statusLabel(QStringLiteral("等待核验"));
    m_verifyStatus->setObjectName(QStringLiteral("resultTitle"));
    m_verifiedPerson = statusLabel({});
    m_verifiedPerson->hide();
    m_verifyDetails = statusLabel({});
    m_verifyDetails->hide();
    layout->addWidget(m_verifyStatus);
    layout->addWidget(m_verifiedPerson);
    layout->addWidget(m_verifyDetails);

    m_doorStatus = statusLabel(QStringLiteral("模拟门禁 · 已锁定"));
    m_doorStatus->setObjectName(QStringLiteral("door"));
    layout->addWidget(m_doorStatus);
    layout->addStretch();
    connect(m_verifyButton, &QPushButton::clicked, this, &MainWindow::beginVerification);
    return page;
}

QWidget *MainWindow::buildHistoryPage()
{
    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("historyPage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(14, 15, 14, 14);
    layout->setSpacing(9);

    auto *filter = new QHBoxLayout;
    auto *employeeLabel = plainLabel(QStringLiteral("工号"));
    m_historyEmployeeNo = new QLineEdit;
    m_historyEmployeeNo->setMaxLength(64);
    m_historyEmployeeNo->setPlaceholderText(QStringLiteral("留空查询全部人员"));
    employeeLabel->setBuddy(m_historyEmployeeNo);
    m_historyButton = primaryButton(QStringLiteral("查询"));
    filter->addWidget(employeeLabel);
    filter->addWidget(m_historyEmployeeNo, 1);
    filter->addWidget(m_historyButton);
    layout->addLayout(filter);

    m_historyTable = new QTableWidget(0, 7);
    m_historyTable->setHorizontalHeaderLabels({QStringLiteral("核验时间"), QStringLiteral("工号"),
                                              QStringLiteral("姓名"), QStringLiteral("部门"),
                                              QStringLiteral("工位"), QStringLiteral("结果"),
                                              QStringLiteral("相似度")});
    m_historyTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_historyTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_historyTable->setAlternatingRowColors(true);
    m_historyTable->setShowGrid(false);
    m_historyTable->verticalHeader()->setVisible(false);
    m_historyTable->horizontalHeader()->setMaximumSectionSize(210);
    m_historyTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    layout->addWidget(m_historyTable, 1);
    m_historyStatus = statusLabel(QStringLiteral("查询最近 100 条出入记录。"));
    layout->addWidget(m_historyStatus);

    connect(m_historyButton, &QPushButton::clicked, this, &MainWindow::requestHistory);
    connect(m_historyEmployeeNo, &QLineEdit::returnPressed, this, &MainWindow::requestHistory);
    return page;
}

void MainWindow::connectToServer()
{
    const QString host = m_host->text().trimmed();
    if (host.isEmpty()) {
        setStatus(m_connectionStatus, QStringLiteral("请输入服务器地址"), QStringLiteral("error"));
        m_host->setFocus();
        return;
    }
    m_connection.start(host, static_cast<quint16>(m_port->value()));
}

void MainWindow::updateControls()
{
    const bool online = m_connection.isOnline();
    const bool cameraFrame = m_camera->isActive() && m_cameraFrame.isValid();
    const bool captureReady = cameraFrame || !m_importedImage.isNull();
    const bool faceReady = online && m_modelsReady && captureReady
        && !m_faceWorking && m_faceRequestId.isEmpty();

    m_enrollButton->setEnabled(faceReady);
    m_verifyButton->setEnabled(faceReady);
    m_historyButton->setEnabled(online && m_historyRequestId.isEmpty());
    const bool liveAvailable = online && m_modelsReady && cameraFrame;
    if (!liveAvailable)
        m_liveCheck->setChecked(false);
    m_liveCheck->setEnabled(liveAvailable);
}

void MainWindow::onConnectionStatus(bool online, const QString &message)
{
    setStatus(m_connectionStatus, message, online ? QStringLiteral("success") : QStringLiteral("muted"));
    if (!online) {
        ++m_connectionEpoch;
        if (!m_faceRequestId.isEmpty()) {
            auto *label = m_faceOperation == FaceOperation::Enroll ? m_enrollStatus : m_verifyStatus;
            setStatus(label, QStringLiteral("连接已断开，未收到处理结果。"), QStringLiteral("error"));
            m_faceRequestId.clear();
        }
        if (!m_historyRequestId.isEmpty()) {
            setStatus(m_historyStatus, QStringLiteral("查询中断，请重试。"), QStringLiteral("error"));
            m_historyRequestId.clear();
        }
        showDoorState(false);
    }
    updateControls();
    if (online && m_tabs->currentIndex() == 2)
        requestHistory();
}

void MainWindow::onReply(const QJsonObject &reply)
{
    const QString id = reply.value(QStringLiteral("id")).toString();
    const bool ok = reply.value(QStringLiteral("ok")).toBool();
    if (!id.isEmpty() && id == m_faceRequestId) {
        m_faceRequestId.clear();
        if (m_faceOperation == FaceOperation::Enroll) {
            setStatus(m_enrollStatus, replyMessage(reply, ok ? QStringLiteral("人员及人脸特征已保存")
                                                            : QStringLiteral("录入失败")),
                      ok ? QStringLiteral("success") : QStringLiteral("error"));
        } else if (ok) {
            showVerification(reply);
            if (m_tabs->currentIndex() == 2)
                requestHistory();
        } else {
            setStatus(m_verifyStatus, replyMessage(reply, QStringLiteral("核验失败")), QStringLiteral("error"));
            showDoorState(false);
        }
    } else if (!id.isEmpty() && id == m_historyRequestId) {
        m_historyRequestId.clear();
        if (ok)
            showHistory(reply.value(QStringLiteral("rows")).toArray());
        else
            setStatus(m_historyStatus, replyMessage(reply, QStringLiteral("查询失败")), QStringLiteral("error"));
    }
    updateControls();
}

void MainWindow::toggleCamera()
{
    if (m_captureStack->currentWidget() == m_videoView) {
        stopCamera();
        return;
    }
    startCamera();
}

void MainWindow::startCamera()
{
    const QCameraDevice device = QMediaDevices::defaultVideoInput();
    if (device.isNull()) {
        setStatus(m_captureStatus, QStringLiteral("未检测到摄像头，可以导入图片完成演示。"), QStringLiteral("error"));
        return;
    }

    m_cameraFrame = {};
    m_importedImage = {};
    m_imageView->setImage({});
    m_camera->setCameraDevice(device);
    m_captureStack->setCurrentWidget(m_videoView);
    m_cameraButton->setText(QStringLiteral("停止摄像头"));
    setStatus(m_captureStatus, QStringLiteral("正在启动摄像头…"));
    m_camera->start();
    updateControls();
}

void MainWindow::stopCamera()
{
    m_captureStack->setCurrentWidget(m_imageView);
    m_camera->stop();
    m_cameraFrame = {};
    m_cameraButton->setText(QStringLiteral("启动摄像头"));
    setStatus(m_captureStatus, QStringLiteral("等待采集"));
    updateControls();
}

void MainWindow::importImage()
{
    const QString filename = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择人脸图片"), {}, QStringLiteral("图片 (*.jpg *.jpeg *.png *.bmp *.webp)"));
    if (filename.isEmpty())
        return;

    QImageReader reader(filename);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    constexpr int MaximumSide = 1400;
    if (size.width() > MaximumSide || size.height() > MaximumSide)
        reader.setScaledSize(size.scaled(MaximumSide, MaximumSide, Qt::KeepAspectRatio));
    const QImage image = reader.read();
    if (image.isNull()) {
        setStatus(m_captureStatus, QStringLiteral("图片读取失败 · %1").arg(reader.errorString()), QStringLiteral("error"));
        return;
    }

    stopCamera();
    m_importedImage = image;
    m_imageView->setImage(image);
    setStatus(m_captureStatus, QStringLiteral("已导入 · %1").arg(QFileInfo(filename).fileName()));
    updateControls();
}

QImage MainWindow::currentImage() const
{
    if (m_camera->isActive())
        return m_cameraFrame.toImage();
    return m_importedImage;
}

void MainWindow::loadFaceModels()
{
    QString modelDirectory = qEnvironmentVariable("LINE_ACCESS_MODELS");
    if (modelDirectory.isEmpty())
        modelDirectory = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("models"));
    m_faceWorking = true;
    updateControls();
    m_faceWatcher.setFuture(QtConcurrent::run([extractor = m_extractor, modelDirectory] {
        FaceResult result;
        if (!extractor->load(modelDirectory, result.error) && result.error.isEmpty())
            result.error = QStringLiteral("无法加载人脸模型");
        return result;
    }));
}

void MainWindow::beginEnrollment()
{
    const QString employeeNo = m_employeeNo->text().trimmed();
    const QString name = m_name->text().trimmed();
    const QString department = m_department->text().trimmed();
    if (employeeNo.isEmpty() || name.isEmpty() || department.isEmpty()) {
        setStatus(m_enrollStatus, QStringLiteral("请填写工号、姓名和部门。"), QStringLiteral("error"));
        return;
    }

    extractFeature(FaceOperation::Enroll, {
        {QStringLiteral("op"), QStringLiteral("enroll")},
        {QStringLiteral("employeeNo"), employeeNo},
        {QStringLiteral("name"), name},
        {QStringLiteral("department"), department},
        {QStringLiteral("workstation"), m_enrollWorkstation->text().trimmed()}
    });
}

void MainWindow::beginVerification()
{
    m_verifiedPerson->hide();
    m_verifyDetails->hide();
    extractFeature(FaceOperation::Verify, {
        {QStringLiteral("op"), QStringLiteral("verify")},
        {QStringLiteral("workstation"), m_verifyWorkstation->text().trimmed()}
    });
}

void MainWindow::extractFeature(FaceOperation operation, const QJsonObject &request)
{
    if (m_faceWorking || !m_faceRequestId.isEmpty() || !m_modelsReady || !m_connection.isOnline())
        return;
    auto *label = operation == FaceOperation::Enroll ? m_enrollStatus : m_verifyStatus;
    const QImage image = currentImage();
    if (image.isNull()) {
        setStatus(label, QStringLiteral("无法读取当前画面，请稍后重试。"), QStringLiteral("error"));
        return;
    }

    m_faceWorking = true;
    m_faceOperation = operation;
    m_faceConnectionEpoch = m_connectionEpoch;
    m_faceRequest = request;
    setStatus(label, QStringLiteral("正在提取人脸特征…"));
    updateControls();
    m_faceWatcher.setFuture(QtConcurrent::run([extractor = m_extractor, image] {
        FaceResult result;
        result.feature = extractor->extract(image, result.error);
        return result;
    }));
}

void MainWindow::onFaceFinished()
{
    m_faceWorking = false;
    const FaceResult result = m_faceWatcher.result();
    if (m_faceOperation == FaceOperation::Load) {
        m_modelsReady = result.error.isEmpty();
        setStatus(m_modelStatus, m_modelsReady ? QStringLiteral("人脸模型已就绪") : result.error,
                  m_modelsReady ? QStringLiteral("success") : QStringLiteral("error"));
    } else {
        auto *label = m_faceOperation == FaceOperation::Enroll ? m_enrollStatus : m_verifyStatus;
        if (result.feature.isEmpty()) {
            setStatus(label, result.error.isEmpty() ? QStringLiteral("未取得有效的人脸特征") : result.error,
                      QStringLiteral("error"));
        } else if (m_faceConnectionEpoch != m_connectionEpoch) {
            setStatus(label, QStringLiteral("服务器连接已改变，请重试。"), QStringLiteral("error"));
        } else {
            m_faceRequest.insert(QStringLiteral("feature"), result.feature);
            m_faceRequestId = m_connection.send(m_faceRequest);
            if (m_faceRequestId.isEmpty())
                setStatus(label, QStringLiteral("无法发送请求，请检查服务器连接。"), QStringLiteral("error"));
            else
                setStatus(label, QStringLiteral("等待服务器处理…"));
        }
        m_faceRequest = {};
    }
    updateControls();
}

void MainWindow::requestHistory()
{
    if (!m_historyRequestId.isEmpty() || !m_connection.isOnline())
        return;

    m_historyRequestId = m_connection.send({
        {QStringLiteral("op"), QStringLiteral("history")},
        {QStringLiteral("employeeNo"), m_historyEmployeeNo->text().trimmed()},
        {QStringLiteral("limit"), 100}
    });
    if (m_historyRequestId.isEmpty())
        setStatus(m_historyStatus, QStringLiteral("无法发送查询，请检查服务器连接。"), QStringLiteral("error"));
    else
        setStatus(m_historyStatus, QStringLiteral("正在查询…"));
    updateControls();
}

void MainWindow::showHistory(const QJsonArray &rows)
{
    m_historyTable->setUpdatesEnabled(false);
    m_historyTable->clearContents();
    m_historyTable->setRowCount(rows.size());
    for (int rowIndex = 0; rowIndex < rows.size(); ++rowIndex) {
        const QJsonObject row = rows.at(rowIndex).toObject();
        const bool granted = row.value(QStringLiteral("granted")).toBool();
        const QString workstation = row.value(QStringLiteral("workstation")).toString();
        const QStringList fields{
            shownTime(row.value(QStringLiteral("timestamp"))),
            row.value(QStringLiteral("employeeNo")).toString(),
            row.value(QStringLiteral("name")).toString(),
            row.value(QStringLiteral("department")).toString(),
            workstation.isEmpty() ? QStringLiteral("通用门禁") : workstation,
            granted ? QStringLiteral("通过") : QStringLiteral("拒绝"),
            shownScore(row.value(QStringLiteral("score")))
        };
        for (int column = 0; column < fields.size(); ++column) {
            auto *item = new QTableWidgetItem(orDash(fields.at(column)));
            item->setToolTip(item->text());
            if (column == 5) {
                item->setTextAlignment(Qt::AlignCenter);
                item->setForeground(QColor(granted ? QStringLiteral("#0d694f") : QStringLiteral("#ad3129")));
            }
            m_historyTable->setItem(rowIndex, column, item);
        }
    }
    m_historyTable->setUpdatesEnabled(true);
    setStatus(m_historyStatus, rows.isEmpty() ? QStringLiteral("没有符合条件的记录。")
                                             : QStringLiteral("显示最近 %1 条记录").arg(rows.size()));
}

void MainWindow::showVerification(const QJsonObject &reply)
{
    const bool granted = reply.value(QStringLiteral("granted")).toBool();
    const QString employeeNo = reply.value(QStringLiteral("employeeNo")).toString();
    const QString name = reply.value(QStringLiteral("name")).toString();
    const QString department = reply.value(QStringLiteral("department")).toString();
    const QString workstation = reply.value(QStringLiteral("workstation")).toString();
    const QString score = shownScore(reply.value(QStringLiteral("score")));
    const QString timestamp = shownTime(reply.value(QStringLiteral("timestamp")));

    setStatus(m_verifyStatus, replyMessage(reply, granted ? QStringLiteral("通行通过") : QStringLiteral("通行拒绝")),
              granted ? QStringLiteral("success") : QStringLiteral("error"));
    if (!employeeNo.isEmpty()) {
        setStatus(m_verifiedPerson, QStringLiteral("%1 · %2 · %3").arg(name, employeeNo, department));
        m_verifiedPerson->show();
    }
    QStringList details{workstation.isEmpty() ? QStringLiteral("通用门禁") : workstation};
    if (!score.isEmpty())
        details.append(QStringLiteral("相似度 %1").arg(score));
    if (!timestamp.isEmpty())
        details.append(timestamp);
    setStatus(m_verifyDetails, details.join(QStringLiteral(" · ")));
    m_verifyDetails->show();
    showDoorState(granted);
}

void MainWindow::showDoorState(bool unlocked)
{
    if (unlocked) {
        setStatus(m_doorStatus, QStringLiteral("模拟门禁 · 已解锁"), QStringLiteral("success"));
        m_doorTimer.start();
    } else {
        m_doorTimer.stop();
        setStatus(m_doorStatus, QStringLiteral("模拟门禁 · 已锁定"));
    }
}

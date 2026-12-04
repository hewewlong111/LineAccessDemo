# 产线人员身份核验与门禁管理系统

这是一个用 Qt Widgets、C++、TCP/IP 和 OpenCV 实现的本机门禁演示。客户端从摄像头或图片中检测人脸并提取特征，服务端负责比对、工位授权和记录存储。Windows 运行包使用 SQLite，无需联网或启动数据库服务。

## Windows 一键启动

双击项目目录中的 `Start-LineAccess.cmd`。它会启动 `127.0.0.1:45454` 上的本地服务，然后打开 Qt 客户端。关闭客户端会结束本次启动的服务。数据库和日志会保存在项目的 `data` 文件夹。

1. 在左侧选 **导入图片** 或 **启动摄像头**。画面保留一张清晰正脸。
2. 在 **人脸录入** 填写工号、姓名、部门和选填的授权工位，比如 `A01`。点击 **保存人脸信息**。再次保存相同工号会更新人员资料和人脸特征。
3. 在 **实时核验** 输入 `A01`，点击 **核验当前画面**。匹配成功后，模拟门禁会解锁 3 秒。可试填 `B02` 验证无权限时的拒绝结果。工位留空时核验通用门禁。使用摄像头时可勾选定时核验，每 4 秒检查一次。
4. 在 **出入记录** 查看通过和拒绝的记录。可输入工号筛选，工号留空时显示最近 100 条。未匹配到人员的记录也可在全部记录中查看。

## 在 Qt Creator 中查看和编译

打开根目录的 `CMakeLists.txt`，选择 **Desktop Qt 6.11.1 MSVC 64 位** 套件。项目的 `third_party/opencv` 提供编译所需的 Windows x64 OpenCV SDK 文件。编译后可在构建目录的 `bin` 下找到 `access_server` 和 `access_client`。调试时先启动服务端，再启动客户端。服务端默认在当前工作目录创建 `line-access.sqlite`，可用 `--db` 指定路径。

Linux 服务端需要 C++17、CMake 3.24+ 和 Qt 6.8+ 的 Core、Network、Sql 模块及相应数据库驱动。只编译服务端时无需安装 OpenCV 或 Qt Multimedia。

```sh
cmake -S . -B build -DLINE_ACCESS_BUILD_CLIENT=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/bin/access_server --db line-access.sqlite
```

若在 Linux 上编译客户端，还需要 Qt Widgets、Multimedia、MultimediaWidgets、Concurrent 和 OpenCV 4.10+ 的 `core`、`imgproc`、`dnn`、`objdetect`。需要手动指定 OpenCV 位置时，将 `OpenCV_DIR` 设为含 `OpenCVConfig.cmake` 的目录。

如需尝试 MySQL，先创建数据库并安装与当前 Qt 套件匹配的 QMYSQL 驱动。通过环境变量 `LINE_ACCESS_MYSQL_PASSWORD` 提供密码，再运行下列命令。服务端会自动建表。

```sh
./build/bin/access_server --mysql --mysql-host 127.0.0.1 --mysql-database line_access --mysql-user line_access
```

## 源码导航

| 路径 | 内容 |
| --- | --- |
| `client/` | 摄像头和图片采集、录入、核验、历史查询 |
| `client_support/` | OpenCV 人脸特征提取、TCP 连接、心跳和重连 |
| `common/` | 应用层报文编码和解帧，格式为 4 字节大端长度加 UTF-8 JSON |
| `server/` | 多终端连接处理、人脸特征余弦比对、工位授权、数据库与记录查询 |
| `models/` | YuNet 人脸检测和 SFace 人脸特征模型及许可证 |

数据库包含 `people`、`face_features`、`access_records` 三张业务表。服务端按工号索引查询记录，在内存中对 128 维特征做余弦比对。安装时的构建与联调覆盖 Windows 和 SQLite；Linux、MySQL 和实际摄像头未做本机验证。导入照片也可通过验证，演示仅适合本地测试。实际门禁需要活体检测、终端鉴权、加密传输和门锁驱动。

模型来自 OpenCV Zoo，随项目提供许可文件。OpenCV Windows SDK 的许可证和第三方声明位于 `third_party/opencv`。[YuNet](https://github.com/opencv/opencv_zoo/tree/main/models/face_detection_yunet) · [SFace](https://github.com/opencv/opencv_zoo/tree/main/models/face_recognition_sface) · [OpenCV 4.13.0](https://github.com/opencv/opencv/releases/tag/4.13.0)

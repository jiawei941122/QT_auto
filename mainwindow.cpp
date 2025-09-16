#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <QMessageBox>
#include <QDebug>
#include <QIntValidator>
#include <QTimer>
#include <QPainter>
#include <QJsonDocument>  // 添加这一行
#include <QJsonObject>    // 添加这一行
#include <QJsonArray>
#include <QWindow>
#include <QDir>        // 用于 QDir
#include <windows.h>   // 用于 Windows API 类型如 INPUT
#include <QScreen>
//#include <QTextCodec>  // 添加这行
//#pragma execution_character_set("utf-8")
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , serial(new QSerialPort(this))
    , rotationSerial(new QSerialPort(this))  // 初始化旋转串口
    , currentPosition(0)
    , correctedOriginPosition(0) // 初始化校正后的原点位置
    , initialCorrection(0)
    , correctionInitialized(false) // 初始化标志
    , currentRotationPosition(0) // 初始化旋转位置
    , initialRotationCorrection(0) // 初始化旋转校正值
    , rotationCorrectionInitialized(false) // 初始化旋转校正标志
    , rotationHomeStatusRetryCount(0) // 初始化重试计数器
    , isWaitingForRotationHomeStatus(false) // 初始化等待标志
    , measureProcess(nullptr) // 初始化测量进程
{
    ui->setupUi(this);
    qDebug() << "=== 应用程序启动 ===";
    qDebug() << "应用程序目录:" << QCoreApplication::applicationDirPath();
    qDebug() << "当前工作目录:" << QDir::currentPath();
    qDebug() << "屏幕尺寸:" << QGuiApplication::primaryScreen()->geometry();

    // 添加进程状态监控
    QTimer *processMonitor = new QTimer(this);
    connect(processMonitor, &QTimer::timeout, this, [this]() {
        if (measureProcess && measureProcess->state() == QProcess::Running) {
            qDebug() << "测量进程状态: 运行中, PID:" << measureProcess->processId();
        }
    });
    processMonitor->start(2000);

    // 加载背景图片
    backgroundPixmap.load(":/11.png");
    if (backgroundPixmap.isNull()) {
        qDebug() << "背景图片加载失败！";
    } else {
        qDebug() << "背景图片加载成功，尺寸:" << backgroundPixmap.size();
    }

    // 找到原有的 transparentStyle 字符串，替换为以下内容：
    QString transparentStyle = R"(
        QWidget {
            background: transparent;
        }
        QGroupBox {
            background-color: rgba(255, 255, 255, 0.85);
            border: 2px solid rgba(0, 0, 0, 0.2);
            border-radius: 8px;
        }
        QPushButton {
            background-color: rgba(52, 152, 219, 0.9);
            color: white;
            border: 1px solid rgba(255, 255, 255, 0.7);  /* 增加边框宽度 */
            border-radius: 5px;
            padding: 1px 1px;  /* 内边距 */
            font-size: 12px;    /* 增加字体大小 */
            font-weight: bold;  /* 字体加粗 */
        }
        QPushButton:hover {
            background-color: rgba(41, 128, 185, 0.95);  /* 鼠标悬停时变深蓝色 */
            border: 2px solid rgba(255, 255, 255, 0.9);
        }
        QPushButton:pressed {
            background-color: rgba(31, 97, 141, 0.95);   /* 鼠标点击时变更深蓝色 */
            border: 2px solid rgba(255, 255, 255, 0.8);
        }
        QPushButton:disabled {
            background-color: rgba(149, 165, 166, 0.7);  /* 禁用状态灰色 */
            color: rgba(255, 255, 255, 0.7);
        }
        QLineEdit, QComboBox, QTextEdit {
            background-color: rgba(255, 255, 255, 0.9);
            border: 1px solid rgba(0, 0, 0, 0.2);
            border-radius: 3px;
        }
        QLabel{
            color:red;
                               }
    )";

    this->setStyleSheet(transparentStyle);

    rotationHomeStatusTimer = new QTimer(this);
    connect(rotationHomeStatusTimer, &QTimer::timeout, this, &MainWindow::checkRotationHomeStatus);
    // 设置默认值
    ui->Correction->setText("-15");          // 设置默认平移校正值
    ui->rotationCorrectionInput->setText("3"); // 设置默认旋转校正值
    // 设置输入验证
    ui->pulseInput->setValidator(new QIntValidator(-10000, 10000, this));
    ui->rotationInput->setValidator(new QIntValidator(-360, 360, this)); // 旋转角度输入验证

    // 填充可用串口
    QList<QSerialPortInfo> ports = QSerialPortInfo::availablePorts();
    foreach (const QSerialPortInfo &port, ports) {
        ui->portComboBox->addItem(port.portName());
        ui->rotationPortComboBox->addItem(port.portName()); // 为旋转串口也添加端口
    }

    // 填充常用波特率
    ui->baudrateComboBox->addItems({"9600", "19200", "38400", "57600", "115200"});
    ui->baudrateComboBox->setCurrentText("115200");

    // 填充常用波特率 - 旋转串口
    ui->rotationBaudrateComboBox->addItems({"9600", "19200", "38400", "57600", "115200"});
    ui->rotationBaudrateComboBox->setCurrentText("115200");

    // 连接信号槽
    connect(serial, &QSerialPort::readyRead, this, &MainWindow::readData);
    connect(serial, &QSerialPort::errorOccurred, this, &MainWindow::handleError);
    connect(this, &MainWindow::startAutoRunCompleted, this, &MainWindow::handleAutoRunCompleted);
    // 连接旋转串口的信号槽
    connect(rotationSerial, &QSerialPort::readyRead, this, &MainWindow::readRotationData);
    connect(rotationSerial, &QSerialPort::errorOccurred, this, &MainWindow::handleRotationError);
    connect(this, &MainWindow::startRotationAutoRunCompleted, this, &MainWindow::handleRotationAutoRunCompleted);
    connect(this, &MainWindow::RotationAutoRunzeroCompleted, this, &MainWindow::starthandleAutoRunzero);

    // 创建测量进程
    measureProcess = new QProcess(this);
    connect(measureProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &MainWindow::onMeasurementFinished);
}

void MainWindow::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    if (!backgroundPixmap.isNull()) {
        QPainter painter(this);

        // 缩放图片以适应窗口大小，保持宽高比
        QPixmap scaledPixmap = backgroundPixmap.scaled(
            this->size(),
            Qt::KeepAspectRatioByExpanding,
            Qt::SmoothTransformation
        );

        // 居中显示
        int x = (this->width() - scaledPixmap.width()) / 2;
        int y = (this->height() - scaledPixmap.height()) / 2;

        painter.drawPixmap(x, y, scaledPixmap);
    }
}

MainWindow::~MainWindow()
{
    if (serial->isOpen()) {
        serial->close();
    }
    delete ui;
}

uint16_t MainWindow::calculateCRC(const QByteArray &data)
{
    uint16_t crc = 0xFFFF;
    for (int i = 0; i < data.size(); ++i) {
        crc ^= static_cast<uint8_t>(data[i]);
        for (int j = 0; j < 8; ++j) {
            if (crc & 0x0001) {
                crc = (crc >> 1) ^ 0xA001;
            } else {
                crc >>= 1;
            }
        }
    }
    return crc;
}

QByteArray MainWindow::generateModbusMessage(quint8 address, quint8 functionCode,
                                           quint16 startAddr, quint16 regCount,
                                           const QByteArray &data)
{
    QByteArray message;
    message.append(static_cast<char>(address));
    message.append(static_cast<char>(functionCode));
    message.append(static_cast<char>((startAddr >> 8) & 0xFF));
    message.append(static_cast<char>(startAddr & 0xFF));
    message.append(static_cast<char>((regCount >> 8) & 0xFF));
    message.append(static_cast<char>(regCount & 0xFF));

    if (!data.isEmpty()) {
        message.append(static_cast<char>(data.size()));
        message.append(data);
    }

    uint16_t crc = calculateCRC(message);
    message.append(static_cast<char>(crc & 0xFF));
    message.append(static_cast<char>((crc >> 8) & 0xFF));

    return message;
}

void MainWindow::sendMessage(const QByteArray &message)
{
    if (!serial->isOpen()) {
        QMessageBox::warning(this, "错误", "串口未连接!");
        return;
    }

    QString hexString;
    for (int i = 0; i < message.size(); ++i) {
        hexString += QString("%1 ").arg(static_cast<quint8>(message[i]), 2, 16, QLatin1Char('0')).toUpper();
    }
    appendToLog("发送: " + hexString, true);

    serial->write(message);
}
void MainWindow::appendToLog(const QString &message, bool isSent)
{
    QString formattedMessage;
    if (isSent) {
        formattedMessage = QString("<font color='blue'>%1</font>").arg(message);
    } else {
        formattedMessage = QString("<font color='green'>%1</font>").arg(message);
    }

    ui->logTextEdit->append(formattedMessage);
}
/*void MainWindow::appendToLog(const QString &message, bool isSent)
{
    // 确保使用正确的编码
   // QTextCodec *codec = QTextCodec::codecForName("UTF-8");
   // QString encodedMessage = codec->toUnicode(message.toUtf8());

    QString formattedMessage;
    if (isSent) {
        formattedMessage = QString("<font color='blue'>%1</font>").arg(encodedMessage);
    } else {
        formattedMessage = QString("<font color='green'>%1</font>").arg(encodedMessage);
    }

    ui->logTextEdit->append(formattedMessage);
}*/
void MainWindow::on_connectButton_clicked()
{
    serial->setPortName(ui->portComboBox->currentText());
    serial->setBaudRate(ui->baudrateComboBox->currentText().toInt());
    serial->setDataBits(QSerialPort::Data8);
    serial->setParity(QSerialPort::NoParity);
    serial->setStopBits(QSerialPort::OneStop);
    serial->setFlowControl(QSerialPort::NoFlowControl);

    if (serial->open(QIODevice::ReadWrite)) {
        ui->statusLabel->setText("已连接: " + ui->portComboBox->currentText() +
                               " " + ui->baudrateComboBox->currentText() + "bps");
        appendToLog("串口连接成功", true);
    } else {
        QMessageBox::critical(this, "错误", "无法打开串口!");
    }
}

void MainWindow::on_disconnectButton_clicked()
{
    if (serial->isOpen()) {
        serial->close();
        ui->statusLabel->setText("notconnect");
        appendToLog("Serial port disconnected", true);
    }
}

void MainWindow::readData()
{
    QByteArray data = serial->readAll();
    QString hexString;
    for (int i = 0; i < data.size(); ++i) {
        hexString += QString("%1 ").arg(static_cast<quint8>(data[i]), 2, 16, QLatin1Char('0')).toUpper();
    }
    appendToLog("接收: " + hexString, false);
}

void MainWindow::handleError(QSerialPort::SerialPortError error)
{
    if (error == QSerialPort::ResourceError) {
        QMessageBox::critical(this, "错误", "串口错误: " + serial->errorString());
        serial->close();
        ui->statusLabel->setText("notconnect");
    }
}

void MainWindow::on_clearButton_clicked()
{
    ui->logTextEdit->clear();
}

// 设置回零速度
void MainWindow::on_setHomeSpeedButton_clicked()
{
    QByteArray data;
    data.append(static_cast<char>(0x03));
    data.append(static_cast<char>(0xE8)); // 1000
    data.append(static_cast<char>(0x00));
    data.append(static_cast<char>(0x00));

    QByteArray message = generateModbusMessage(0x01, 0x10, 0x0014, 0x0002, data);
    sendMessage(message);
}

// 回零开启
void MainWindow::on_homeStartButton_clicked()
{
    QByteArray message = generateModbusMessage(0x01, 0x05, 0x0014, 0xFF00);
    sendMessage(message);
}

// 读取回零状态
void MainWindow::on_readHomeStatusButton_clicked()
{
    QByteArray message = generateModbusMessage(0x01, 0x01, 0x0015, 0x0001);
    sendMessage(message);
}

// 设置启动运行速度
void MainWindow::on_setRunSpeedButton_clicked()
{
    QByteArray data;
    data.append(static_cast<char>(0x03));
    data.append(static_cast<char>(0xE8)); // 1000
    data.append(static_cast<char>(0x00));
    data.append(static_cast<char>(0x00));

    QByteArray message = generateModbusMessage(0x01, 0x10, 0x0010, 0x0002, data);
    sendMessage(message);
}

int MainWindow::distanceToPulses(int distanceMm)
{
    const double PULSES_PER_MM = 13.35;
    int pulses = qRound(distanceMm * PULSES_PER_MM) * -1;
    return pulses;
}

// 修改 on_startAutoRunButton_clicked() - 立即生成并发送脉冲设置消息
/*void MainWindow::on_startAutoRunButton_clicked()
{
    // 获取输入的脉冲数
    // 获取相对移动距离并转换为脉冲数
    int distance = ui->pulseInput->text().toInt();
    int relativePulses = distanceToPulses(distance);
    if (ui->pulseInput->text().isEmpty()) {
        QMessageBox::warning(this, "警告", "请输入距离!");
        return;
    }

    // 计算新的绝对位置
    currentPosition += relativePulses;

    // 设置脉冲数 (地址 0x0016)
    QByteArray pulseData;
    int16_t pulse16 = static_cast<int16_t>(currentPosition);
    pulseData.append(static_cast<char>((pulse16 >> 8) & 0xFF));
    pulseData.append(static_cast<char>(pulse16 & 0xFF));
    if(currentPosition >=0 ){
    pulseData.append(static_cast<char>(0x00)); // 第二个参数为0
    pulseData.append(static_cast<char>(0x00));
    }else{
    pulseData.append(static_cast<char>(0xFF));
    pulseData.append(static_cast<char>(0xFF));
    }

    // 生成并立即发送脉冲设置消息
    QByteArray pulseMessage = generateModbusMessage(0x01, 0x10, 0x0016, 0x0002, pulseData);
    sendMessage(pulseMessage);
    appendToLog("The pulse setting message has been sent, please click the Execute All button to start running", true);
    // 自动执行 runStartButton 的功能
        QTimer::singleShot(1000, this, [this]() {
            appendToLog("自动运行...", true);
            on_runStartButton_clicked();
        });
    emit startAutoRunCompleted();
}*/

void MainWindow::on_startAutoRunzeroButton_clicked()
{
    // 获取输入的脉冲数
    // 获取相对移动距离并转换为脉冲数
    int distance = ui->Correction->text().toInt();
    int relativePulses = distanceToPulses(distance);
    if (ui->Correction->text().isEmpty()) {
        QMessageBox::warning(this, "警告", "请输入校正距离!");
        return;
    }

    // 计算新的绝对位置
    currentPosition += relativePulses;

    // 设置脉冲数 (地址 0x0016)
    QByteArray pulseData;
    int16_t pulse16 = static_cast<int16_t>(currentPosition);
    pulseData.append(static_cast<char>((pulse16 >> 8) & 0xFF));
    pulseData.append(static_cast<char>(pulse16 & 0xFF));
    if(currentPosition >=0 ){
    pulseData.append(static_cast<char>(0x00)); // 第二个参数为0
    pulseData.append(static_cast<char>(0x00));
    }else{
    pulseData.append(static_cast<char>(0xFF));
    pulseData.append(static_cast<char>(0xFF));
    }

    // 生成并立即发送脉冲设置消息
    QByteArray pulseMessage = generateModbusMessage(0x01, 0x10, 0x0016, 0x0002, pulseData);
    sendMessage(pulseMessage);
    appendToLog("The pulse setting message has been sent, please click the Execute All button to start running", true);
    // 自动执行 runStartButton 的功能
        QTimer::singleShot(1000, this, [this]() {
            appendToLog("自动运行...", true);
            on_runStartButton_clicked();
        });
    //emit startAutoRunCompleted();
}
// 执行启动
void MainWindow::on_runStartButton_clicked()
{
    QByteArray message;
    message.append(static_cast<char>(0x01));
    message.append(static_cast<char>(0x05));
    message.append(static_cast<char>(0x00));
    message.append(static_cast<char>(0x16));
    message.append(static_cast<char>(0xFF));
    message.append(static_cast<char>(0x00));
    message.append(static_cast<char>(0x6D));
    message.append(static_cast<char>(0xFE));

    sendMessage(message);
}

// 新增函数：处理多个pulseInput的距离转脉冲
int MainWindow::distanceToPulses_deal(const QString &inputName)
{
    QLineEdit *targetInput = nullptr;

    if (inputName == "pulseInput") {
        targetInput = ui->pulseInput;
    } else if (inputName == "pulseInput1") {
        targetInput = ui->pulseInput1;
    } else if (inputName == "pulseInput2") {
        targetInput = ui->pulseInput2;
    }

    // 添加null检查
    if (!targetInput) {
        QMessageBox::warning(this, "警告", "目标输入框不存在!");
        return 0;
    }
    if (targetInput->text().isEmpty()) {
        QMessageBox::warning(this, "警告", "请输入距离!");
        return 0;
    }

    // 不再添加校正值，因为校正值已经在原点设置时处理过了
    int distance = targetInput->text().toInt();
    int relativePulses = distanceToPulses(distance);

    return relativePulses;
}

// 通用的位置移动函数
void MainWindow::moveToPosition(const QString &inputName)
{
    // 获取目标位置的脉冲数（基于校正后的原点）
    int targetPulses = distanceToPulses_deal(inputName);
    //if (targetPulses == 0) {
       // return;
    //}

    // 计算绝对位置（校正原点 + 目标相对位置）
    int absoluteTargetPulses = correctedOriginPosition + targetPulses;
    // 添加范围检查：限制移动距离在0-270mm范围内
    int targetDistanceMm = qRound((absoluteTargetPulses - correctedOriginPosition) / 13.35)* -1;
    if (targetDistanceMm < 0 || targetDistanceMm > 270) {
        QMessageBox::warning(this, "错误", QString("移动距离超出范围! 允许范围: 0-270mm，当前输入: %1mm").arg(targetDistanceMm));
        return;
    }
    // 计算需要移动的相对脉冲数（从当前位置到目标绝对位置）
    int relativeMovement = absoluteTargetPulses - currentPosition;
    qDebug() << "absoluteTargetPulses:" << absoluteTargetPulses << "currentPosition:" << currentPosition << "relativeMovement" <<relativeMovement;

    // 设置脉冲数 (地址 0x0016)
    QByteArray pulseData;
    int16_t pulse16 = static_cast<int16_t>(absoluteTargetPulses);
    pulseData.append(static_cast<char>((pulse16 >> 8) & 0xFF));
    pulseData.append(static_cast<char>(pulse16 & 0xFF));

    if(absoluteTargetPulses >= 0){
        pulseData.append(static_cast<char>(0x00));
        pulseData.append(static_cast<char>(0x00));
    }else{
        pulseData.append(static_cast<char>(0xFF));
        pulseData.append(static_cast<char>(0xFF));
    }

    // 更新当前位置
    currentPosition = absoluteTargetPulses;

    // 生成并立即发送脉冲设置消息
    QByteArray pulseMessage = generateModbusMessage(0x01, 0x10, 0x0016, 0x0002, pulseData);
    sendMessage(pulseMessage);

    appendToLog(QString("已设置目标位置脉冲数: %1 (基于校正原点: %2)")
               .arg(absoluteTargetPulses).arg(correctedOriginPosition), true);

    // 自动执行运行
    QTimer::singleShot(1000, this, [this]() {
        appendToLog("开始移动...", true);
        on_runStartButton_clicked();
    });

    //emit startAutoRunCompleted();//有到计算显示位置，逻辑有问题

    // 更新UI显示
    if (ui->position) {
        int distanceMm = qRound((currentPosition - correctedOriginPosition) / 13.35)* -1;
        ui->position->setText(QString::number(distanceMm));
        appendToLog(QString("当前位置已更新: %1 mm (相对于校正原点)").arg(distanceMm), true);
    }
}

// 原有的on_startAutoRunButton_clicked修改为使用通用函数
void MainWindow::on_startAutoRunButton_clicked()
{
    moveToPosition("pulseInput");
}

// 新增：移动到pulseInput1位置
void MainWindow::on_moveToPosition1Button_clicked()
{
    moveToPosition("pulseInput1");
}

// 新增：移动到pulseInput2位置
void MainWindow::on_moveToPosition2Button_clicked()
{
    moveToPosition("pulseInput2");
}



// 一触即发 on_sendButton_clicked()
/*void MainWindow::on_sendButton_clicked()
{
    // 检查是否已设置脉冲数
    if (ui->pulseInput->text().isEmpty()) {
        QMessageBox::warning(this, "警告", "请先设置距离!");
        return;
    }

    appendToLog("开始执行完整流程...", true);

    // 使用链式延迟执行
    on_setHomeSpeedButton_clicked();
    QTimer::singleShot(1000, this, [this]() {
        appendToLog("回零开启...", true);
        on_homeStartButton_clicked();
        QTimer::singleShot(1000, this, [this]() {
            appendToLog("读取回零状态...", true);
            on_readHomeStatusButton_clicked();
            QTimer::singleShot(1000, this, [this]() {
                appendToLog("设置运行速度...", true);
                on_setRunSpeedButton_clicked();
                QTimer::singleShot(1000, this, [this]() {
                    appendToLog("设置脉冲数...", true);
                    on_startAutoRunButton_clicked();
                    QTimer::singleShot(1000, this, [this]() {
                        appendToLog("开始运行...", true);
                       // on_runStartButton_clicked();
                        //QTimer::singleShot(1000, this, [this]() {
                          //  appendToLog("完整流程执行完成", true);
                       // });
                    });
                });
            });
        });
    });
}
*/
//一触回零
void MainWindow::on_comebackzeroButton_clicked()
{
    // 检查是否已设置脉冲数
    if (ui->Correction->text().isEmpty()) {
        QMessageBox::warning(this, "警告", "请先设置距离!");
        return;
    }

    appendToLog("开始执行完整流程...", true);

    // 使用链式延迟执行
    on_setHomeSpeedButton_clicked();
    QTimer::singleShot(1000, this, [this]() {
        appendToLog("回零开启...", true);
        on_homeStartButton_clicked();
        QTimer::singleShot(1000, this, [this]() {
            appendToLog("读取回零状态...", true);
            on_resetButton_clicked();
            QTimer::singleShot(1000,this,[this](){
            appendToLog("set zero",true);


            on_readHomeStatusButton_clicked();
            QTimer::singleShot(1000, this, [this]() {
                appendToLog("设置运行速度...", true);
                on_setRunSpeedButton_clicked();
                QTimer::singleShot(1000, this, [this]() {
                    appendToLog("设置脉冲数...", true);
                    on_startAutoRunzeroButton_clicked();
                    QTimer::singleShot(1000, this, [this]() {
                        appendToLog("开始运行...", true);
                       /* on_runStartButton_clicked();
                        QTimer::singleShot(1000, this, [this]() {
                            appendToLog("完整流程执行完成", true);
                        });*/
                        QTimer::singleShot(1000, this, [this]() {
                                // 计算校正后的原点位置（当前脉冲数加上校正值对应的脉冲数）
                                //int correctionPulses = distanceToPulses(ui->Correction->text().toInt());
                                //correctedOriginPosition = currentPosition + correctionPulses;
                                correctedOriginPosition = currentPosition ;

                                appendToLog(QString("新的原点位置已设置: %1 脉冲").arg(correctedOriginPosition), true);
                            });
                    });
                });
            });
            });
        });
    });
}
// 处理完成信号的槽函数
void MainWindow::handleAutoRunCompleted()
{
    calculateAndShowPosition(); // 直接调用计算函数
}

// 显示位置
void MainWindow::calculateAndShowPosition()
{
    int distance = ui->pulseInput->text().toInt();

    // 只在第一次使用时从 UI 读取初始值
    if (!correctionInitialized) {
        initialCorrection = ui->Correction->text().toInt();
        correctionInitialized = true; // 标记为已初始化
        qDebug() << "读取初始校正值:" << initialCorrection;
    }

    // 始终使用初始值进行计算，不再读取 UI
    initialCorrection += distance;
    qDebug() << "distance:" << distance << "initialCorrection:" << initialCorrection;

    if (ui->position) {
        ui->position->setText(QString::number(initialCorrection));
        appendToLog("距离计算完成: " + QString::number(initialCorrection), true);
    } else {
        qDebug() << "position widget is null!";
    }
}


// 添加旋转串口错误处理
void MainWindow::handleRotationError(QSerialPort::SerialPortError error)
{
    if (error == QSerialPort::ResourceError) {
        QMessageBox::critical(this, "错误", "旋转串口错误: " + rotationSerial->errorString());
        rotationSerial->close();
        ui->rotationStatusLabel->setText("not_connect");
    }
}

// 旋转串口连接
void MainWindow::on_rotationConnectButton_clicked()
{
    rotationSerial->setPortName(ui->rotationPortComboBox->currentText());
    rotationSerial->setBaudRate(ui->rotationBaudrateComboBox->currentText().toInt());
    rotationSerial->setDataBits(QSerialPort::Data8);
    rotationSerial->setParity(QSerialPort::NoParity);
    rotationSerial->setStopBits(QSerialPort::OneStop);
    rotationSerial->setFlowControl(QSerialPort::NoFlowControl);

    if (rotationSerial->open(QIODevice::ReadWrite)) {
        ui->rotationStatusLabel->setText("已连接 " + ui->rotationPortComboBox->currentText() +
                                       " " + ui->rotationBaudrateComboBox->currentText() + "bps");
        appendToLog("旋转串口连接成功", true);
    } else {
        QMessageBox::critical(this, "错误", "无法打开旋转串口!");
    }
}

// 旋转串口断开
void MainWindow::on_rotationDisconnectButton_clicked()
{
    if (rotationSerial->isOpen()) {
        // 停止所有正在进行的检查
        if (rotationHomeStatusTimer->isActive()) {
            rotationHomeStatusTimer->stop();
        }
        isWaitingForRotationHomeStatus = false;
        rotationHomeStatusRetryCount = 0;

        rotationSerial->close();
        ui->rotationStatusLabel->setText("disconnect");
        appendToLog("rotation is disconnect", true);
    }
}

// 读取旋转串口数据
void MainWindow::readRotationData()
{
    QByteArray data = rotationSerial->readAll();
    QString hexString;
    for (int i = 0; i < data.size(); ++i) {
        hexString += QString("%1 ").arg(static_cast<quint8>(data[i]), 2, 16, QLatin1Char('0')).toUpper();
    }
    appendToLog("旋转接收: " + hexString, false);
    // 检查是否是回零成功的响应
    if (isWaitingForRotationHomeStatus && data.toHex().toUpper() == "010101019048") {
        rotationHomeStatusTimer->stop();
        isWaitingForRotationHomeStatus = false;
        rotationHomeStatusRetryCount = 0;
        appendToLog("back zero success", true);
        //QMessageBox::information(this, "success", "back to zero success completely");
        emit rotationHomeCompleted();
    }
}


// 角度转脉冲函数
int MainWindow::angleToPulses(int angleDegrees)
{
    const double PULSES_PER_DEGREE = 27.7; // 假设1度对应100个脉冲，根据实际设备调整
    int pulses = qRound(angleDegrees * PULSES_PER_DEGREE);
    return pulses;
}

// 刹车开启
void MainWindow::on_setHomeRotationSpeedButton_clicked()
{
    QByteArray message;
    message.append(static_cast<char>(0x01));
    message.append(static_cast<char>(0x05));
    message.append(static_cast<char>(0x00));
    message.append(static_cast<char>(0x00));
    message.append(static_cast<char>(0xFF));
    message.append(static_cast<char>(0x00));
    message.append(static_cast<char>(0x8C));
    message.append(static_cast<char>(0x3A));

    sendRotationMessage(message);
}
// 设置回零旋转速度
void MainWindow::on_setHomeRotationSpeedButton1_clicked()
{
    QByteArray message;
    message.append(static_cast<char>(0x01)); // 01
    message.append(static_cast<char>(0x10)); // 10
    message.append(static_cast<char>(0x00)); // 00
    message.append(static_cast<char>(0x14)); // 14
    message.append(static_cast<char>(0x00)); // 00
    message.append(static_cast<char>(0x02)); // 02
    message.append(static_cast<char>(0x04)); // 04
    message.append(static_cast<char>(0x03)); // 03
    message.append(static_cast<char>(0xE8)); // E8
    message.append(static_cast<char>(0x00)); // 00
    message.append(static_cast<char>(0x00)); // 00
    message.append(static_cast<char>(0x73)); // 73
    message.append(static_cast<char>(0x20)); // 20

    sendRotationMessage(message);
}
// 回零旋转开启
void MainWindow::on_homestartRotationButton_clicked()
{
    QByteArray message;
    message.append(static_cast<char>(0x01)); // 01
    message.append(static_cast<char>(0x05)); // 01
    message.append(static_cast<char>(0x00)); // 00
    message.append(static_cast<char>(0x14)); // 15
    message.append(static_cast<char>(0xFF)); // 00
    message.append(static_cast<char>(0x00)); // 01
    message.append(static_cast<char>(0xCC)); // EC
    message.append(static_cast<char>(0x3E)); // 0E

    sendRotationMessage(message);
}
// 读取回零状态
void MainWindow::on_readrotationHomeStatusButton_clicked()
{
    // 重置状态并开始检查
    rotationHomeStatusRetryCount = 0;
    isWaitingForRotationHomeStatus = true;
    QByteArray message = generateModbusMessage(0x01, 0x01, 0x0015, 0x0001);
    sendRotationMessage(message);
    appendToLog("开始检查回零状态...", true);

    // 启动定时器，每秒检查一次
    rotationHomeStatusTimer->start(3000);
}

// 设置运行旋转速度
void MainWindow::on_setrunspeedRotationButton_clicked()
{
    QByteArray message;
    message.append(static_cast<char>(0x01)); // 01
    message.append(static_cast<char>(0x10)); // 10
    message.append(static_cast<char>(0x00)); // 00
    message.append(static_cast<char>(0x10)); // 10
    message.append(static_cast<char>(0x00)); // 00
    message.append(static_cast<char>(0x02)); // 02
    message.append(static_cast<char>(0x04)); // 04
    message.append(static_cast<char>(0x07)); // 07
    message.append(static_cast<char>(0xD0)); // D0
    message.append(static_cast<char>(0x00)); // 00
    message.append(static_cast<char>(0x00)); // 00
    message.append(static_cast<char>(0xF2)); // F2
    message.append(static_cast<char>(0x2E)); // 2E

    sendRotationMessage(message);
}

// 旋转启动按钮
void MainWindow::on_startRotationAutoRunzeroButton_clicked()
{
    if (ui->rotationCorrectionInput->text().isEmpty()) {
        QMessageBox::warning(this, "警告", "请输入旋转角度!");
        return;
    }

    // 获取旋转角度并转换为脉冲数
    int angle = ui->rotationCorrectionInput->text().toInt();
    int rotationPulses = angleToPulses(angle);

    // 计算新的旋转位置
    currentRotationPosition += rotationPulses;

    // 设置旋转位置
    QByteArray rotationData;
    int16_t rotation16 = static_cast<int16_t>(currentRotationPosition);
    rotationData.append(static_cast<char>((rotation16 >> 8) & 0xFF));
    rotationData.append(static_cast<char>(rotation16 & 0xFF));

    if(currentRotationPosition >= 0){
        rotationData.append(static_cast<char>(0x00));
        rotationData.append(static_cast<char>(0x00));
    }else{
        rotationData.append(static_cast<char>(0xFF));
        rotationData.append(static_cast<char>(0xFF));
    }

    QByteArray rotationMessage = generateModbusMessage(0x01, 0x10, 0x0016, 0x0002, rotationData);
    sendRotationMessage(rotationMessage);
    appendToLog(QString("旋转设置消息已发送，角度: %1° → 脉冲: %2").arg(angle).arg(rotationPulses), true);
    // 自动执行 rotationrunStartButton 的功能
        QTimer::singleShot(1000, this, [this]() {
            appendToLog("自动启动旋转运行...", true);
            on_rotationrunStartButton_clicked();
        });

    emit RotationAutoRunzeroCompleted();
}

// 旋转启动运行
void MainWindow::on_rotationrunStartButton_clicked()
{
    QByteArray message;
    message.append(static_cast<char>(0x01));
    message.append(static_cast<char>(0x05));
    message.append(static_cast<char>(0x00));
    message.append(static_cast<char>(0x16));
    message.append(static_cast<char>(0xFF));
    message.append(static_cast<char>(0x00));
    message.append(static_cast<char>(0x6D));
    message.append(static_cast<char>(0xFE));

    sendRotationMessage(message);
}

// 旋转完成处理
/*void MainWindow::handleRotationAutoRunCompleted()
{
    calculateAndShowRotationPosition();
}*/

// 旋转位置计算和显示
/*void MainWindow::calculateAndShowRotationPosition()
{
    int angle = ui->rotationInput->text().toInt();

    // 只在第一次使用时从UI读取初始旋转校正值
    if (!rotationCorrectionInitialized) {
        initialRotationCorrection = ui->rotationCorrectionInput->text().toInt();
        rotationCorrectionInitialized = true;
        qDebug() << "读取初始旋转校正值:" << initialRotationCorrection;
    }

    // 应用旋转校正
    initialRotationCorrection += angle;

    qDebug() << "angle:" << angle << "initialRotationCorrection:" << initialRotationCorrection;

    if (ui->rotationPosition) {
        ui->rotationPosition->setText(QString::number(initialRotationCorrection));
        appendToLog("旋转角度计算完成: " + QString::number(initialRotationCorrection) + "°", true);
    } else {
        qDebug() << "rotationPosition widget is null!";
    }
}*/

// 发送旋转消息函数
void MainWindow::sendRotationMessage(const QByteArray &message)
{
    if (!rotationSerial->isOpen()) {
        QMessageBox::warning(this, "错误", "旋转串口未连接!");
        return;
    }

    QString hexString;
    for (int i = 0; i < message.size(); ++i) {
        hexString += QString("%1 ").arg(static_cast<quint8>(message[i]), 2, 16, QLatin1Char('0')).toUpper();
    }
    appendToLog("旋转发送 " + hexString, true);

    rotationSerial->write(message);
}

// 新增函数：处理多个rotationInput的角度转脉冲
int MainWindow::angleToPulses_deal(const QString &inputName)
{
    QLineEdit *targetInput = nullptr;

    // 根据输入名称找到对应的QLineEdit
    if (inputName == "rotationInput") {
        targetInput = ui->rotationInput;
    } else if (inputName == "rotationInput1") {
        targetInput = ui->rotationInput1;
    } else if (inputName == "rotationInput2") {
        targetInput = ui->rotationInput2;
    }

    // 添加null检查
    if (!targetInput) {
        QMessageBox::warning(this, "警告", "目标输入框不存在!");
        return 0;
    }
    if (targetInput->text().isEmpty()) {
        QMessageBox::warning(this, "警告", "请输入旋转角度!");
        return 0;
    }

    // 不再添加校正值，因为校正值已经在原点设置时处理过了
    int angle = targetInput->text().toInt();
    int rotationPulses = angleToPulses(angle);

    return rotationPulses;
}

// 通用的旋转位置移动函数
void MainWindow::moveToRotation(const QString &inputName)
{
    // 获取目标位置的脉冲数（基于校正后的旋转原点）
    int targetPulses = angleToPulses_deal(inputName);
    //if (targetPulses == 0) {
       // return;
    //}

    // 计算绝对位置（校正旋转原点 + 目标相对位置）
    int absoluteTargetPulses = correctedRotationOriginPosition + targetPulses;

    // 设置旋转位置
    QByteArray rotationData;
    int16_t rotation16 = static_cast<int16_t>(absoluteTargetPulses);
    rotationData.append(static_cast<char>((rotation16 >> 8) & 0xFF));
    rotationData.append(static_cast<char>(rotation16 & 0xFF));

    if(absoluteTargetPulses >= 0){
        rotationData.append(static_cast<char>(0x00));
        rotationData.append(static_cast<char>(0x00));
    }else{
        rotationData.append(static_cast<char>(0xFF));
        rotationData.append(static_cast<char>(0xFF));
    }

    // 更新当前旋转位置
    currentRotationPosition = absoluteTargetPulses;

    QByteArray rotationMessage = generateModbusMessage(0x01, 0x10, 0x0016, 0x0002, rotationData);
    sendRotationMessage(rotationMessage);

    appendToLog(QString("已设置旋转目标位置脉冲数: %1 (基于校正旋转原点: %2)")
               .arg(absoluteTargetPulses).arg(correctedRotationOriginPosition), true);

    // 自动执行旋转运行
    QTimer::singleShot(1000, this, [this]() {
        appendToLog("开始旋转移动...", true);
        on_rotationrunStartButton_clicked();
    });

    //emit startRotationAutoRunCompleted();

    // 更新UI显示
    if (ui->rotationPosition) {
        int angleDegrees = qRound((currentRotationPosition - correctedRotationOriginPosition) / 27.7);
        ui->rotationPosition->setText(QString::number(angleDegrees));
        appendToLog(QString("当前旋转角度已更新: %1° (相对于校正旋转原点)").arg(angleDegrees), true);
    }
}

// 修改原有的旋转启动按钮
void MainWindow::on_startRotationAutoRunButton_clicked()
{
    moveToRotation("rotationInput");
}

// 新增：移动到rotationInput1位置
void MainWindow::on_moveToRotation1Button_clicked()
{
    moveToRotation("rotationInput1");
}

// 新增：移动到rotationInput2位置
void MainWindow::on_moveToRotation2Button_clicked()
{
    moveToRotation("rotationInput2");
}

// 修改旋转完成处理函数
void MainWindow::handleRotationAutoRunCompleted()
{
    calculateAndShowRotationPosition();
}

// 修改旋转位置计算和显示函数
void MainWindow::calculateAndShowRotationPosition()
{
    int angle = ui->rotationInput->text().toInt();

    // 只在第一次使用时从UI读取初始旋转校正值
    if (!rotationCorrectionInitialized) {
        initialRotationCorrection = ui->rotationCorrectionInput->text().toInt();
        rotationCorrectionInitialized = true;
        qDebug() << "读取初始旋转校正值:" << initialRotationCorrection;
    }

    // 应用旋转校正
    initialRotationCorrection += angle;

    qDebug() << "angle:" << angle << "initialRotationCorrection:" << initialRotationCorrection;

    if (ui->rotationPosition) {
        ui->rotationPosition->setText(QString::number(initialRotationCorrection));
        appendToLog("旋转角度计算完成: " + QString::number(initialRotationCorrection) + "°", true);
    } else {
        qDebug() << "rotationPosition widget is null!";
    }
}

// 修改旋转回零流程，设置校正后的旋转原点位置
// 在on_rotationSendButton_clicked()或相应的回零完成信号处理中添加：
// 在rotationHomeCompleted信号处理中添加设置旋转原点的代码
// 连接回零完成信号到后续操作
void MainWindow::on_rotationcomebackzeroButton_clicked()
{
    if (ui->rotationCorrectionInput->text().isEmpty()) {
        QMessageBox::warning(this, "警告", "请先设置校正角度!");
        return;
    }
    currentRotationPosition = 0;
    appendToLog("开始执行校正完整流程...", true);

    // 连接回零完成信号到后续操作
    connect(this, &MainWindow::rotationHomeCompleted, this, [this]() {
        // 断开信号连接，避免重复执行
        disconnect(this, &MainWindow::rotationHomeCompleted, nullptr, nullptr);

        QTimer::singleShot(100, this, [this]() {
            appendToLog("回零成功，设置运行速度...", true);
            on_setrunspeedRotationButton_clicked();
            QTimer::singleShot(100, this, [this]() {
                appendToLog("启动自动运行...", true);
                on_startRotationAutoRunzeroButton_clicked();

                QTimer::singleShot(1000, this, [this]() {
                    correctedRotationOriginPosition = currentRotationPosition;
                    // 重置旋转位置显示为0
                    if (ui->rotationPosition) {
                        ui->rotationPosition->setText("0");
                    }
                    appendToLog("旋转流程执行完成", true);
                });
            });
        });
    });

    // 使用链式延迟执行旋转流程
    on_setHomeRotationSpeedButton_clicked();
    QTimer::singleShot(100, this, [this]() {
        appendToLog("刹车开启...", true);
        on_setHomeRotationSpeedButton1_clicked();
        QTimer::singleShot(100, this, [this]() {
            appendToLog("设置旋转回零速度...", true);
            on_homestartRotationButton_clicked();
            QTimer::singleShot(1000, this, [this]() {
                appendToLog("回零开启，等待回零完成...", true);
                on_readrotationHomeStatusButton_clicked();
            });
        });
    });
}
// 修改resetCorrections函数，重置旋转原点位置
void MainWindow::resetCorrections()
{
    // 重置平移校正值
    currentPosition = 0;
    initialCorrection = ui->Correction->text().toInt(); // 重新从UI读取初始值
    correctionInitialized = true;

    // 重置旋转校正值
    currentRotationPosition = 0;
    initialRotationCorrection = ui->rotationCorrectionInput->text().toInt(); // 重新从UI读取初始值
    rotationCorrectionInitialized = true;

    // 重置原点位置
    correctedOriginPosition = 0;
    correctedRotationOriginPosition = 0;

    // 更新UI显示
    if (ui->position) {
        ui->position->setText("0");
    }
    if (ui->rotationPosition) {
        ui->rotationPosition->setText("0");
    }

    appendToLog("Calibration values ​​and origin positions have been reset", true);
    qDebug() << "Corrections reset - initialCorrection:" << initialCorrection
             << "initialRotationCorrection:" << initialRotationCorrection;
}

void MainWindow::on_combinedSendButton_clicked()
{

    // 连接旋转完成信号到平移执行
    connect(this, &MainWindow::starthandleAutoRunzero, this, [this]() {
        // 断开信号避免重复执行
        disconnect(this, &MainWindow::starthandleAutoRunzero, nullptr, nullptr);

        QTimer::singleShot(1000, this, [this]() {
            appendToLog("旋转回零完成，开始执行平移回零...", true);
            on_comebackzeroButton_clicked();
        });
    });

    // 开始执行旋转回零
    appendToLog("第一步：执行旋转回零...", true);
    on_rotationcomebackzeroButton_clicked();
}
void MainWindow::on_resetButton_clicked()
{
    resetCorrections();
}
// 修改检查回零状态的函数，添加超时处理
void MainWindow::checkRotationHomeStatus()
{
    if (rotationHomeStatusRetryCount >= 6) {
        // 超过6次重试，停止并报错
        rotationHomeStatusTimer->stop();
        isWaitingForRotationHomeStatus = false;
        rotationHomeStatusRetryCount = 0;

        // 断开信号连接
        disconnect(this, &MainWindow::rotationHomeCompleted, nullptr, nullptr);

        QMessageBox::critical(this, "错误", "回零失败！6次重试后仍未收到成功响应");
        appendToLog("回零失败：6次重试后仍未收到成功响应", true);
        return;
    }

    // 发送读取回零状态命令
    QByteArray message = generateModbusMessage(0x01, 0x01, 0x0015, 0x0001);
    sendRotationMessage(message);

    rotationHomeStatusRetryCount++;
    appendToLog(QString("第 %1 次检查回零状态...").arg(rotationHomeStatusRetryCount), true);
}


// 添加开始测量按钮的实现
void MainWindow::on_startMeasurementButton_clicked()
{
    // 首先检查measure.exe是否已经在运行
    if (measureProcess && measureProcess->state() == QProcess::Running) {
        appendToLog("measure.exe 已在运行，尝试激活窗口...", true);
        qDebug() << "measure.exe 已在运行，尝试激活窗口";

        // 尝试查找并激活measure.exe窗口
        activateMeasureWindow();

        // 重新执行鼠标动作
        QTimer::singleShot(1000, this, [this]() {
            executeMouseActions();
        });
        return;
    }

    QString measureExePath = QCoreApplication::applicationDirPath() + "/measure.exe";
    if (!QFile::exists(measureExePath)) {
        QMessageBox::warning(this, "错误", "未找到measure.exe文件！");
        return;
    }

    appendToLog("正在启动测量程序...", true);
    qDebug() << "正在启动测量程序..." << measureExePath;

    // 设置工作目录
    measureProcess->setWorkingDirectory(QCoreApplication::applicationDirPath());

    // 分离标准输出和错误输出，避免阻塞
    measureProcess->setProcessChannelMode(QProcess::SeparateChannels);
    measureProcess->setStandardOutputFile(QProcess::nullDevice());
    measureProcess->setStandardErrorFile(QProcess::nullDevice());

    // 连接信号
    connect(measureProcess, &QProcess::started, this, [this]() {
        appendToLog("测量程序已启动", true);
        qDebug() << "测量程序启动成功 - 进程ID:" << measureProcess->processId();

        // 等待一段时间让measure.exe完全启动
        QTimer::singleShot(3000, this, [this]() {
            // 激活窗口
            activateMeasureWindow();
            // 执行鼠标点击序列
            QTimer::singleShot(1000, this, [this]() {
                executeMouseActions();
            });
        });
    });

    connect(measureProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        appendToLog(QString("启动测量程序失败: %1").arg(error), true);
        qDebug() << "启动失败:" << error << measureProcess->errorString();
    });

    // 启动进程
    measureProcess->start(measureExePath);
    qDebug() << "启动命令已发送，继续执行后续代码";
}

// 修改 onMeasurementFinished 函数，移除其中的鼠标点击逻辑
void MainWindow::onMeasurementFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    qDebug() << "=== 测量进程结束 ===";
    qDebug() << "退出代码:" << exitCode;
    qDebug() << "退出状态:" << exitStatus;

    if (exitCode == 0) {
        appendToLog("测量程序正常结束", true);
        qDebug() << "测量程序正常结束";
    } else {
        QString errorMsg = QString("测量程序异常结束，退出代码: %1").arg(exitCode);
        qDebug() << errorMsg;
        appendToLog(errorMsg, true);
        QMessageBox::warning(this, "警告", "测量程序异常结束！");
    }
}

// 修改 executeMouseActions 函数，使用JSON配置
void MainWindow::executeMouseActions()
{

    qDebug() << "=== 开始执行鼠标动作序列 ===";

    // 每次执行前都尝试激活窗口
    activateMeasureWindow();

    QString jsonFilePath = QCoreApplication::applicationDirPath() + "/measure.json";
    qDebug() << "JSON文件路径:" << jsonFilePath;

    if (!QFile::exists(jsonFilePath)) {
        QMessageBox::warning(this, "错误", "未找到measure.json文件！");
        appendToLog("未找到measure.json配置文件", true);
        return;
    }

    QFile jsonFile(jsonFilePath);
    if (!jsonFile.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "错误", "无法打开measure.json文件！");
        appendToLog("无法打开measure.json文件", true);
        return;
    }

    QByteArray jsonData = jsonFile.readAll();
    jsonFile.close();

    QJsonDocument jsonDoc = QJsonDocument::fromJson(jsonData);
    if (jsonDoc.isNull() || !jsonDoc.isObject()) {
        QMessageBox::warning(this, "错误", "measure.json文件格式错误！");
        appendToLog("measure.json文件格式错误", true);
        return;
    }

    QJsonObject jsonObj = jsonDoc.object();
    QJsonArray clickSequence = jsonObj.value("click_sequence").toArray();

    if (clickSequence.isEmpty()) {
        QMessageBox::warning(this, "警告", "measure.json中没有找到点击序列！");
        appendToLog("measure.json中没有点击序列数据", true);
        return;
    }

    qDebug() << "找到" << clickSequence.size() << "个点击位置";
    appendToLog(QString("找到 %1 个鼠标点击位置").arg(clickSequence.size()), true);

    // 直接使用屏幕坐标，不查找窗口
    appendToLog("使用屏幕坐标执行点击", true);

    // 延迟执行鼠标点击序列
    int delay = 1000; // 初始延迟1秒
    for (int i = 0; i < clickSequence.size(); ++i) {
        QJsonObject clickObj = clickSequence[i].toObject();
        int x = clickObj.value("x").toInt();
        int y = clickObj.value("y").toInt();
        int clickDelay = clickObj.value("delay").toInt(1000);

        qDebug() << "点击" << i + 1 << ": (" << x << "," << y << "), 延迟:" << delay << "ms";

        QTimer::singleShot(delay, this, [this, x, y, i]() {
            qDebug() << "执行第" << i + 1 << "个点击";
            appendToLog(QString("执行第 %1 个点击: (%2, %3)").arg(i + 1).arg(x).arg(y), true);

            // 直接使用屏幕坐标进行点击
            SetCursorPos(x, y);
            QThread::msleep(200);

            INPUT inputDown = {};
            inputDown.type = INPUT_MOUSE;
            inputDown.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            SendInput(1, &inputDown, sizeof(INPUT));

            INPUT inputUp = {};
            inputUp.type = INPUT_MOUSE;
            inputUp.mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(1, &inputUp, sizeof(INPUT));
        });

        delay += clickDelay;
    }

    QTimer::singleShot(delay, this, [this]() {
        qDebug() << "所有鼠标动作执行完成";
        appendToLog("所有鼠标动作执行完成", true);
    });
}

// 修改 performMouseClick 函数，使用Windows API
void MainWindow::performMouseClick(const QPoint &position, QWindow *targetWindow)
{
    qDebug() << "=== 开始执行鼠标点击 ===";
    qDebug() << "目标位置:" << position;

    if (!targetWindow) {
        qDebug() << "未传入目标窗口，尝试查找 measure.exe 窗口";
//        targetWindow = findMeasureWindow();
    }

    if (!targetWindow) {
        qDebug() << "未找到 measure.exe 窗口，使用屏幕坐标";
        appendToLog("未找到测量程序窗口，使用屏幕坐标", true);

        // 直接使用屏幕坐标
        SetCursorPos(position.x(), position.y());
        QThread::msleep(200);

        // 使用Windows API进行鼠标点击
        INPUT inputDown = {};
        inputDown.type = INPUT_MOUSE;
        inputDown.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        SendInput(1, &inputDown, sizeof(INPUT));

        INPUT inputUp = {};
        inputUp.type = INPUT_MOUSE;
        inputUp.mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(1, &inputUp, sizeof(INPUT));

        appendToLog(QString("已执行直接屏幕点击: (%1, %2)").arg(position.x()).arg(position.y()), true);
        return;
    }

    // 激活窗口
    targetWindow->requestActivate();
    QThread::msleep(500); // 等待窗口激活

    // 将窗口相对坐标转换为屏幕坐标
    QPoint screenPos = targetWindow->mapToGlobal(position);
    qDebug() << "窗口相对坐标:" << position << "-> 屏幕坐标:" << screenPos;

    // 移动到目标位置
    SetCursorPos(screenPos.x(), screenPos.y());
    QThread::msleep(200);

    // 执行点击
    INPUT inputDown = {};
    inputDown.type = INPUT_MOUSE;
    inputDown.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    SendInput(1, &inputDown, sizeof(INPUT));

    INPUT inputUp = {};
    inputUp.type = INPUT_MOUSE;
    inputUp.mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(1, &inputUp, sizeof(INPUT));

    qDebug() << "Windows API点击完成";

    appendToLog(QString("已执行点击: 窗口(%3, %4) -> 屏幕(%1, %2)")
               .arg(screenPos.x()).arg(screenPos.y())
               .arg(position.x()).arg(position.y()), true);
}

void MainWindow::activateMeasureWindow()
{
    qDebug() << "=== 尝试激活 measure.exe 窗口 ===";

    // 方法1: 使用Windows API查找并激活窗口
    HWND hwnd = FindWindowW(nullptr, L"measure"); // 尝试查找包含"measure"的窗口
    if (!hwnd) {
        hwnd = FindWindowW(nullptr, L"测量"); // 尝试中文窗口标题
    }
    if (!hwnd) {
        hwnd = FindWindowW(nullptr, L"测试"); // 尝试其他可能的关键词
    }

    if (hwnd) {
        qDebug() << "找到 measure.exe 窗口句柄:" << hwnd;

        // 激活窗口
        SetForegroundWindow(hwnd);
        ShowWindow(hwnd, SW_RESTORE); // 确保窗口不是最小化状态
        BringWindowToTop(hwnd);

        appendToLog("已激活 measure.exe 窗口", true);
    } else {
        qDebug() << "未找到 measure.exe 窗口";
        appendToLog("未找到 measure.exe 窗口，将使用屏幕坐标", true);
    }

    // 方法2: 使用Qt方式激活窗口（备用）
    QWindowList windows = QGuiApplication::topLevelWindows();
    for (QWindow *window : windows) {
        QString title = window->title();
        qDebug() << "检查Qt窗口:" << title;

        if (title.contains("measure", Qt::CaseInsensitive) ||
            title.contains("测量", Qt::CaseInsensitive) ||
            title.contains("测试", Qt::CaseInsensitive)) {
            qDebug() << "激活Qt窗口:" << title;
            window->requestActivate();
            window->raise();
            break;
        }
    }
}

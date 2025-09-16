#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QThread>
#include <QPixmap>
#include <QProcess>      // 添加进程控制
#include <QJsonDocument> // 添加JSON支持
#include <QMouseEvent>   // 添加鼠标事件支持

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

protected:
    void paintEvent(QPaintEvent *event) override;

signals:
    void startAutoRunCompleted();
    void startRotationAutoRunCompleted();
    void rotationHomeCompleted();
    void RotationAutoRunzeroCompleted();
    void starthandleAutoRunzero();

private slots:
    void on_connectButton_clicked();
    void on_disconnectButton_clicked();

    void on_moveToPosition1Button_clicked();
    void on_moveToPosition2Button_clicked();

    // 新增旋转移动按钮槽函数
    void on_moveToRotation1Button_clicked();
    void on_moveToRotation2Button_clicked();

    //void on_sendButton_clicked();
    void on_comebackzeroButton_clicked();
    void on_rotationcomebackzeroButton_clicked();
    void on_clearButton_clicked();
    void readData();
    void handleError(QSerialPort::SerialPortError error);
    void on_runStartButton_clicked();
    int distanceToPulses(int distanceMm);

    void on_setHomeSpeedButton_clicked();
    void on_homeStartButton_clicked();
    void on_readHomeStatusButton_clicked();
    void on_setRunSpeedButton_clicked();
    void on_startAutoRunButton_clicked();
    void on_startAutoRunzeroButton_clicked();
    void handleAutoRunCompleted();
    void calculateAndShowPosition();

    // 添加旋转控制函数
    void on_rotationConnectButton_clicked();
    void on_rotationDisconnectButton_clicked();
    //void on_rotationSendButton_clicked();

    void readRotationData();
    void handleRotationError(QSerialPort::SerialPortError error);
    void on_rotationrunStartButton_clicked();
    int angleToPulses(int angleDegrees); // 新增角度转脉冲函数

    void on_setHomeRotationSpeedButton_clicked();
    void on_setHomeRotationSpeedButton1_clicked();
    void on_homestartRotationButton_clicked();
    void on_readrotationHomeStatusButton_clicked();
    void on_setrunspeedRotationButton_clicked();
    void on_startRotationAutoRunButton_clicked(); // 新增旋转启动按钮
    void on_startRotationAutoRunzeroButton_clicked();
    void handleRotationAutoRunCompleted(); // 新增旋转完成处理
    void calculateAndShowRotationPosition(); // 新增旋转位置计算

    void on_combinedSendButton_clicked();
    void resetCorrections();
    void on_resetButton_clicked(); // 添加重置按钮槽函数
    void checkRotationHomeStatus();

    void on_startMeasurementButton_clicked(); // 添加开始测量按钮槽函数
    void onMeasurementFinished(int exitCode, QProcess::ExitStatus exitStatus); // 测量进程结束处
//    void on_testMouseClickButton_clicked();
//    void on_debugMouseButton_clicked();

private:
    Ui::MainWindow *ui;
    QSerialPort *serial;
    QSerialPort *rotationSerial; // 旋转控制串口
    int currentPosition;
    int initialCorrection; // 保存初始校正值
    bool correctionInitialized;
    int currentRotationPosition; // 新增当前旋转位置
    int initialRotationCorrection; // 新增旋转初始校正值
    bool rotationCorrectionInitialized; // 新增旋转校正初始化标志
    int correctedOriginPosition; // 存储校正后的原点位置（脉冲数）
    int correctedRotationOriginPosition; // 新增：存储校正后的旋转原点位置

    int distanceToPulses_deal(const QString &inputName);
    void moveToPosition(const QString &inputName);

    // 新增旋转处理函数
    int angleToPulses_deal(const QString &inputName);
    void moveToRotation(const QString &inputName);

    uint16_t calculateCRC(const QByteArray &data);
    QByteArray generateModbusMessage(quint8 address, quint8 functionCode,
                                   quint16 startAddr, quint16 regCount,
                                   const QByteArray &data = QByteArray());
    void sendMessage(const QByteArray &message);
    void appendToLog(const QString &message, bool isSent = true);

    void sendRotationMessage(const QByteArray &message);
    int rotationHomeStatusRetryCount;
    bool isWaitingForRotationHomeStatus;
    QTimer *rotationHomeStatusTimer;
    QPixmap backgroundPixmap;

    QProcess *measureProcess; // 测量进程
    void executeMouseActions(); // 执行鼠标动作
    void performMouseClick(const QPoint &position, QWindow *targetWindow); // 执行鼠标点击
    void activateMeasureWindow();

};
#endif // MAINWINDOW_H

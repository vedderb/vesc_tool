/*
    Copyright 2017 Benjamin Vedder	benjamin@vedder.se

    This file is part of VESC Tool.

    VESC Tool is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    VESC Tool is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
    */

#ifndef UTILITY_H
#define UTILITY_H

#include <QObject>
#include <QRegularExpression>
#include <QMetaEnum>
#include <cstdint>
#include <functional>
#include <QSaveFile>
#include <QQuickWindow>
#include <QQuickItem>
#include <QtGui/qpa/qplatformwindow.h>
#include "vescinterface.h"
#include "widgets/qcustomplot.h"
#include "datatypes.h"

#define FE_WGS84        (1.0/298.257223563) // earth flattening (WGS84)
#define RE_WGS84        6378137.0           // earth semimajor axis (WGS84) (m)

#define SIGN(x)         ((x < 0) ? -1 : 1)
#define SQ(x)           ((x) * (x))

#define STR1(x)         #x
#define STR(x)          STR1(x)

class VTextBrowser;
class QQuickWidget;
class QQmlContext;
class QTabWidget;
class QWizard;
class QNetworkReply;
class QQmlEngine;

class Utility : public QObject
{
    Q_OBJECT

public:
    explicit Utility(QObject *parent = nullptr);

    static double map(double x, double in_min, double in_max, double out_min, double out_max);
    static float throttle_curve(float val, float curve_acc, float curve_brake, int mode);
    static bool autoconnectBlockingWithProgress(VescInterface *vesc, QWidget *parent = nullptr);
    static inline double absMax(double a, double b)
    {
        float res;
        if (fabs(a) > fabs(b)) {
            res = a;
        } else {
            res = b;
        }

        return res;
    }
    Q_INVOKABLE static void checkVersion(VescInterface *vesc = nullptr);
    Q_INVOKABLE static QString fwChangeLog();
    Q_INVOKABLE static QString expressChangeLog();
    Q_INVOKABLE static QString vescToolChangeLog();
    Q_INVOKABLE static QString aboutText();
    Q_INVOKABLE static QString librariesText();
    Q_INVOKABLE static QString versionText();
    Q_INVOKABLE static QString uuid2Str(QByteArray uuid, bool space);
    Q_INVOKABLE static bool requestFilePermission();
    Q_INVOKABLE static bool hasLocationPermission();
    Q_INVOKABLE static bool requestNotificationPermission();
    Q_INVOKABLE static bool requestBleScanPermission();
    Q_INVOKABLE static bool requestBleConnectPermission();
    Q_INVOKABLE static void keepScreenOn(bool on);
    Q_INVOKABLE static void allowScreenRotation(bool enabled);
    Q_INVOKABLE static bool waitSignal(QObject *sender, QString signal, int timeoutMs);
    Q_INVOKABLE static bool writeConfigBlocking(VescInterface *vesc, bool motor);
    Q_INVOKABLE static void sleepWithEventLoop(int timeMs);
    Q_INVOKABLE static bool canUpdateBaudAllBlocking(VescInterface *vesc, int newBaud);
    Q_INVOKABLE static QString faultToDescription(mc_fault_code fault);
    Q_INVOKABLE static QString detectAllFoc(VescInterface *vesc,
                                            bool detect_can, double max_power_loss, double min_current_in,
                                            double max_current_in, double openloop_rpm, double sl_erpm);
    Q_INVOKABLE static QVector<double> measureRLBlocking(VescInterface *vesc);
    Q_INVOKABLE static double measureLinkageOpenloopBlocking(VescInterface *vesc, double current, double erpm_per_sec, double low_duty,
                                                             double resistance, double inductance);
    Q_INVOKABLE static QVector<int> measureHallFocBlocking(VescInterface *vesc, double current);
    Q_INVOKABLE static ENCODER_DETECT_RES measureEncoderBlocking(VescInterface *vesc, double current);
    Q_INVOKABLE static QString encoderDetectError(double offset);
    Q_INVOKABLE static bool waitMotorStop(VescInterface *vesc, double erpmTres, int timeoutMs);
    Q_INVOKABLE static bool resetInputCan(VescInterface *vesc, QVector<int> canIds);
    Q_INVOKABLE static bool setBatteryCutCan(VescInterface *vesc, QVector<int> canIds, double cutStart, double cutEnd);
    Q_INVOKABLE static bool setBatteryCutCanFromCurrentConfig(VescInterface *vesc, QVector<int> canIds, bool cautious);
    Q_INVOKABLE static bool setMcParamsFromCurrentConfigAllCan(VescInterface *vesc, QVector<int> canIds, QStringList params);
    Q_INVOKABLE static bool setInvertDirection(VescInterface *vesc, int canId, bool inverted);
    Q_INVOKABLE static bool getInvertDirection(VescInterface *vesc, int canId);
    Q_INVOKABLE static QString testDirection(VescInterface *vesc, int canId, double duty, int ms);
    Q_INVOKABLE static bool restoreConfAll(VescInterface *vesc, bool can, bool mc, bool app);
    Q_INVOKABLE static bool almostEqual(double A, double B, double eps);
    static bool createParamParserC(VescInterface *vesc, QString filename);
    static bool createParamParserC(ConfigParams *params, QString configName, QString filename);
    static bool createCompressedConfigC(ConfigParams *params, QString configName, QString filename);
    static uint32_t crc32c(uint8_t *data, uint32_t len);
    static bool getFwVersionBlocking(VescInterface *vesc, FW_RX_PARAMS *params, int timeout = 4000);
    static bool getFwVersionBlockingCan(VescInterface *vesc, FW_RX_PARAMS *params, int canId, int timeout = 4000);
    Q_INVOKABLE static bool isConnectedToHwVesc(VescInterface *vesc);
    Q_INVOKABLE static FW_RX_PARAMS getFwVersionBlocking(VescInterface *vesc);
    Q_INVOKABLE static FW_RX_PARAMS getFwVersionBlockingCan(VescInterface *vesc, int canId);
    Q_INVOKABLE static bool pingConnectedDevice(VescInterface *vesc, int timeout);
    Q_INVOKABLE static MC_VALUES getMcValuesBlocking(VescInterface *vesc);
    static bool checkFwCompatibility(VescInterface *vesc, bool tryLoadConfig = false);
    Q_INVOKABLE static QVariantList getNetworkAddresses();
    Q_INVOKABLE static void startGnssForegroundService();
    Q_INVOKABLE static void stopGnssForegroundService();
    Q_INVOKABLE static bool isForegroundServiceRunning();
    Q_INVOKABLE static bool isBleScanEnabled();
    Q_INVOKABLE static QString strCrc32(QString str);
    Q_INVOKABLE static QString readInternalImuType(VescInterface *vesc);
    static QString makeDir(QString path, bool create = true);

    static void llhToXyz(double lat, double lon, double height, double *x, double *y, double *z);
    static void xyzToLlh(double x, double y, double z, double *lat, double *lon, double *height);
    static void createEnuMatrix(double lat, double lon, double *enuMat);
    static void llhToEnu(const double *iLlh, const double *llh, double *xyz);
    static void enuToLlh(const double *iLlh, const double *xyz, double *llh);
    static double distLlhToLlh(double lat, double lon, double height,
                              double lat2, double lon2, double height2);

    static bool configCheckCompatibility(int fwMajor, int fwMinor);
    static QString faultShortInfo(ConfigParams *mcConf, bool *willShort);
    Q_INVOKABLE static QVariantList motorCalc(ConfigParams *mcConf, double vIn);
    static QString configDir(int fwMajor, int fwMinor);
    static bool configLoad(VescInterface *vesc, int fwMajor, int fwMinor);
    static QPair<int, int> configLatestSupported();
    static bool configLoadLatest(VescInterface *vesc);
    static QVector<QPair<int, int>> configSupportedFws();
    static bool configLoadCompatible(VescInterface *vesc, QString &uuidRx);

    Q_INVOKABLE static QVector<int> scanCanVescOnly(VescInterface *vesc);
    Q_INVOKABLE static void setAppQColor(QString colorName, QColor color);
    Q_INVOKABLE static QColor getAppQColor(QString colorName);
    Q_INVOKABLE static QString getAppHexColor(QString colorName);
    Q_INVOKABLE static void setDarkMode(bool isDark);
    Q_INVOKABLE static bool isDarkMode();
    Q_INVOKABLE static QString getThemePath();
    static void sharpenQmlImages(QQmlEngine *engine);

    static void setPlotColors(QCustomPlot* plot);
    static QString plotCsv(QCustomPlot *plot);
    static void setPlotLegendRow(QCustomPlot *plot, std::function<int()> reserved = nullptr);
    static void fitPlotLegend(QCustomPlot *plot, int reserved);
    static void setPlotLegendToggle(QCustomPlot *plot, QSet<QString> *hidden);
    static QString plotLegendName(QString name, double value, int decimals, QString unit = "");
    static void setupThrottlePlot(QCustomPlot *plot);
    static void placeOnTabs(QTabWidget *tabs, QWidget *tools, QWidget *bottom = nullptr);
    static void drawSectionHeader(QPainter *painter, const QRect &rect, const QString &text);
    static int sectionHeaderWidth(const QString &text);
    static void setStyleProperty(QWidget *widget, const char *name, const QVariant &value);
    static QQmlContext *createQmlContext(QQmlEngine *engine, VescInterface *vesc, Utility *utility,
                                         QObject *qmlUi = nullptr);
    static void setQmlSource(QQuickWidget *widget, QQmlContext *context, const QUrl &url);
    static QPixmap tinted(QPixmap pm, const QColor &color);
    static void setUpWizardFrame(QWizard *wizard);
    static void setSpinUnit(QAbstractSpinBox *box);
    static void setToolDescription(VTextBrowser *edit, const QString &name);
    static void plotSavePdf(QCustomPlot* plot, int width = 1280, int height = 720, QString title = "");
    static void plotSavePng(QCustomPlot* plot, int width = 1280, int height = 720, QString title = "");

    template<typename QEnum>
    static QString QEnumToQString (const QEnum value) {
        return QString(QMetaEnum::fromType<QEnum>().valueToKey(value));
    }

    Q_INVOKABLE static QString arr2str(QByteArray a) {return QString(a);}

    Q_INVOKABLE static bool hasSerialport() {
#ifdef HAS_SERIALPORT
        return true;
#else
        return false;
#endif
    };

    static QString waitForLine(QTcpSocket *socket, int timeoutMs);

    static QPixmap getIcon(QString path);
    static QPixmap getChangedDot();

    Q_INVOKABLE static bool downloadUrlEventloop(QString path, QString dest);
    // The text with each match replaced by what the function gives for it
    static QString replaceEach(const QString &text, const QRegularExpression &rx,
                               const std::function<QString(const QRegularExpressionMatch&)> &with);
    static QByteArray downloadUrl(const QString &url, const QString &dest = QString());
    static QString downloadResource(QString url, QString path, std::function<void(qint64, qint64)> progress);
    static QString replaceResource(QSaveFile &file);
    Q_INVOKABLE static QString mapTilesUrl();
    Q_INVOKABLE static QString tcpHubServer();
    static void logDownload(QNetworkReply *reply, QString dest = QString());

    Q_INVOKABLE static QString md2html(QString md);
    Q_INVOKABLE static QString drawings(QString html, int maxWidth, double pixelRatio);
    static QString prepareDescription(QTextDocument *doc, VescPackage pkg, int maxWidth, double pixelRatio, bool drawSvg);
    Q_INVOKABLE static bool showDescription(QQuickItem *textEdit, VescPackage pkg, double pixelRatio);

    Q_INVOKABLE static QByteArray readAllFromFile(const QString &filePath);
    Q_INVOKABLE static QVariantList listExamples(const QString &root, const QString &folder, const QString &filter);
    static QUrl fileUrl(const QString &path);
    Q_INVOKABLE static QVariantList parseHexFile(QString path);

    static QByteArray removeFirmwareHeader(QByteArray in);

    Q_INVOKABLE static QString configPath(QString subPath);

    Q_INVOKABLE static QString readTextFile(QString path);
    Q_INVOKABLE static bool writeTextFile(QString path, QString content);
    Q_INVOKABLE static void copyImageToClipboard(const QImage &image);
    Q_INVOKABLE static QVariantList listFilesInDir(QString dirPath);
    Q_INVOKABLE static bool removeFile(QString path);
    Q_INVOKABLE static QVariantMap getFileInfo(QString path);
    Q_INVOKABLE static double logDistance(QString path);

    Q_INVOKABLE static QVariant getSetting(QString key, QVariant defaultValue);
    Q_INVOKABLE static void setSetting(QString key, QVariant value);

signals:

public slots:

private:
    static bool calculateSerializedLength(ConfigParams *params, uint32_t &length);
    static bool serialFunc(ConfigParams *params, QTextStream &s);
    static bool deserialFunc(ConfigParams *params, QTextStream &s);
    static bool defaultFunc(ConfigParams *params, QTextStream &s);

    static QMap<QString,QColor> mAppColors;
    static bool isDark;
};

#endif // UTILITY_H

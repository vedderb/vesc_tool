/*
    Copyright 2017 - 2019 Benjamin Vedder	benjamin@vedder.se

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

#include "utility.h"
#include "urls.h"
#include "fwarchive.h"
#include "widgets/vtextbrowser.h"
#include "widgets/knowledgebase.h"
#ifdef Q_OS_IOS
#include "ios/src/setIosParameters.h"
#endif
#include <cmath>
#include <QScrollBar>
#include <QtMath>
#include <QProgressDialog>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QUrl>
#include <QNetworkRequest>
#include <QDebug>
#include <QNetworkReply>
#include <QMessageBox>
#include <QFile>
#include <QSaveFile>
#include <QSslSocket>
#include <QFileDialog>
#include <QFileInfo>
#include <QtGlobal>
#include <QNetworkInterface>
#include <QDirIterator>
#include <QPixmapCache>
#include <QPainter>
#include <QAbstractSpinBox>
#include <QLineEdit>
#include <QLabel>
#include <QHBoxLayout>
#include <QTabWidget>
#include <QWizard>
#include <QPushButton>
#include <QMenu>
#include <QClipboard>
#include <QApplication>
#include <QQuickWidget>
#include <QQmlContext>
#include <QQmlComponent>

#include "maddy/parser.h"
#include "heatshrink/heatshrinkif.h"
#include "hexfile.h"
#include <QQmlEngine>
#include <QQmlAbstractUrlInterceptor>
#include <QQuickImageProvider>
#include <QQuickTextDocument>
#include <QTextDocument>
#include <QImageReader>

#ifdef Q_OS_ANDROID
#include <QtCore/private/qandroidextras_p.h>
#include <QJniObject>
#include <QJniEnvironment>
#endif

namespace {
// A dot at the newest point of each line of a plot
class EndDots : public QCPLayerable
{
public:
    EndDots(QCustomPlot *plot) : QCPLayerable(plot, "axes")
    {
        setObjectName("endDots");
    }

protected:
    void applyDefaultAntialiasingHint(QCPPainter *painter) const override
    {
        painter->setAntialiasing(true);
    }

    void draw(QCPPainter *painter) override
    {
        painter->setPen(Qt::NoPen);
        for (int i = 0;i < mParentPlot->graphCount();i++) {
            QCPGraph *graph = mParentPlot->graph(i);
            if (graph->realVisibility() && graph->lineStyle() != QCPGraph::lsNone && !graph->data()->isEmpty()) {
                auto last = graph->data()->constEnd() - 1;
                QPointF end = graph->coordsToPixels(last->key, last->value);
                if (QRectF(graph->keyAxis()->axisRect()->rect()).adjusted(-1, -1, 1, 1).contains(end)) {
                    painter->setBrush(graph->pen().color());
                    painter->drawEllipse(end, 3, 3);
                }
            }
        }
    }
};

// Entry of a plot legend: a swatch in the color of the trace, which glows in the dark theme, and the name. What
// follows three spaces in the name is a value and is brighter.
class LegendEntry : public QCPPlottableLegendItem
{
public:
    using QCPPlottableLegendItem::QCPPlottableLegendItem;

protected:
    void draw(QCPPainter *painter) override
    {
        bool shown = mPlottable->realVisibility();
        QColor color = shown ? mPlottable->pen().color() : Utility::getAppQColor("disabledText");
        QStringList text = mPlottable->name().split("   ");
        QLineF swatch(mRect.left() + 9, mRect.center().y() + 0.5, mRect.left() + 18, mRect.center().y() + 0.5);

        painter->setAntialiasing(true);
        if (shown && Utility::isDarkMode()) {
            // The halo is thin rings on top of each other, so that it fades out like a blur
            for (double r = 7.0;r > 0.0;r -= 0.5) {
                QColor glow = color;
                glow.setAlphaF(0.55 * (exp(-r * r / 16.0) - exp(-(r + 0.5) * (r + 0.5) / 16.0)));
                painter->setPen(QPen(glow, 3.0 + 2.0 * r, Qt::SolidLine, Qt::RoundCap));
                painter->drawLine(swatch);
            }
        }
        painter->setPen(QPen(color, 3, Qt::SolidLine, Qt::RoundCap));
        painter->drawLine(swatch);

        QFont font = getFont();
        QRectF rect = mRect.adjusted(28, 0, 0, 0);
        painter->setFont(font);
        painter->setPen(Utility::getAppQColor(shown ? "lightText" : "disabledText"));
        painter->drawText(rect, Qt::AlignLeft | Qt::AlignVCenter, text.first());
        if (text.size() > 1) {
            rect.setLeft(rect.left() + QFontMetrics(font).horizontalAdvance(text.first()) + 8);
            font.setWeight(QFont::Medium);
            painter->setFont(font);
            painter->setPen(Utility::getAppQColor(shown ? "titleText" : "disabledText"));
            painter->drawText(rect, Qt::AlignLeft | Qt::AlignVCenter, text.last());
        }
    }

    QSize minimumOuterSizeHint() const override
    {
        QStringList text = mPlottable->name().split("   ");
        QFont font = getFont();
        int width = 28 + QFontMetrics(font).horizontalAdvance(text.first());
        if (text.size() > 1) {
            font.setWeight(QFont::Medium);
            width += 8 + QFontMetrics(font).horizontalAdvance(text.last());
        }
        return QSize(width + mMargins.left() + mMargins.right(), 22);
    }
};
}

QMap<QString, QColor> Utility::mAppColors = {
    {"lightestBackground", QColor(80,80,80)},
    {"lightBackground", QColor(66,66,66)},
    {"normalBackground", QColor(48,48,48)},
    {"darkBackground", QColor(39,39,39)},
    {"normalText", QColor(180,180,180)},
    {"lightText", QColor(220,220,220)},
    {"disabledText", QColor(127,127,127)},
    {"lightAccent", QColor(129,212,250)},
    {"darkAccent", QColor(71,117,137)},
    {"pink", QColor(219,98,139)},
    {"red", QColor(200,52,52)},
    {"orange", QColor(206,125,44)},
    {"yellow", QColor(210,210,127)},
    {"green", QColor(127,200,127)},
    {"cyan", QColor(79,203,203)},
    {"blue", QColor(77,127,196)},
    {"magenta", QColor(157,127,210)},
    {"white", QColor(255,255,255)},
    {"black", QColor(0,0,0)},
    {"plot_graph1", QColor(77,127,196)},
    {"plot_graph2", QColor(200,52,52)},
    {"plot_graph3", QColor(127,200,127)},
    {"plot_graph4", QColor(206,125,44)},
    {"plot_graph5", QColor(210,210,127)},
    {"plot_graph6", QColor(79,203,203)},
    {"plot_graph7", QColor(157,127,210)},
    {"plot_graph8", QColor(129,212,250)},
    {"plot_graph9", QColor(180,180,180)},
    {"plot_graph10", QColor(219,98,139)},
    {"plot_graph11", QColor(250,250,200)},
};

bool Utility::isDark = false;

Utility::Utility(QObject *parent) : QObject(parent)
{

}

double Utility::map(double x, double in_min, double in_max, double out_min, double out_max)
{
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

float Utility::throttle_curve(float val, float curve_acc, float curve_brake, int mode)
{
    float ret = 0.0;
    float val_a = fabsf(val);

    if (val < -1.0) {
        val = -1.0;
    }

    if (val > 1.0) {
        val = 1.0;
    }

    float curve;
    if (val >= 0.0) {
        curve = curve_acc;
    } else {
        curve = curve_brake;
    }

    // See
    // http://math.stackexchange.com/questions/297768/how-would-i-create-a-exponential-ramp-function-from-0-0-to-1-1-with-a-single-val
    if (mode == 0) { // Power
        if (curve >= 0.0) {
            ret = 1.0 - powf(1.0 - val_a, 1.0 + curve);
        } else {
            ret = powf(val_a, 1.0 - curve);
        }
    } else if (mode == 1) { // Exponential
        if (fabsf(curve) < 1e-10) {
            ret = val_a;
        } else {
            if (curve >= 0.0) {
                ret = 1.0 - ((expf(curve * (1.0 - val_a)) - 1.0) / (expf(curve) - 1.0));
            } else {
                ret = (expf(-curve * val_a) - 1.0) / (expf(-curve) - 1.0);
            }
        }
    } else if (mode == 2) { // Polynomial
        if (curve >= 0.0) {
            ret = 1.0 - ((1.0 - val_a) / (1.0 + curve * val_a));
        } else {
            ret = val_a / (1.0 - curve * (1.0 - val_a));
        }
    } else { // Linear
        ret = val_a;
    }

    if (val < 0.0) {
        ret = -ret;
    }

    return ret;
}

bool Utility::autoconnectBlockingWithProgress(VescInterface *vesc, QWidget *parent)
{
    if (!vesc) {
        return false;
    }

    QProgressDialog dialog("Autoconnecting...", QString(), 0, 0, parent);
    dialog.setWindowModality(Qt::WindowModal);
    dialog.show();

    bool res = vesc->autoconnect();

    if (!res) {
        vesc->emitMessageDialog(QObject::tr("Autoconnect"),
                                QObject::tr("Could not autoconnect. Make sure that the USB cable is plugged in "
                                            "and that the device is powered."),
                                false);
    }

    return res;
}

void Utility::checkVersion(VescInterface *vesc)
{
    QString version = QString::number(VT_VERSION);
    QUrl url(Urls::version);
    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    QNetworkReply *reply = manager.get(request);
    QEventLoop loop;
    QObject::connect(reply, SIGNAL(finished()), &loop, SLOT(quit()));
    QTimer::singleShot(4000, &loop, &QEventLoop::quit);
    loop.exec();
    logDownload(reply);

    QString res = QString::fromUtf8(reply->readAll());

    if (res.startsWith("vesctoolversion")) {
        res.remove(0, 15);
        res.remove(res.indexOf("vesctoolversion"), res.size());

        if (res.toDouble() > version.toDouble()) {
            if (vesc) {
                vesc->emitStatusMessage("A new version of VESC Tool is available", true);
                vesc->emitMessageDialog(QObject::tr("New Software Available"),
                                        QObject::tr("A new version of VESC Tool is available. Go to "
                                                    "<a href=\"https://vesc-project.com/\">https://vesc-project.com/</a>"
                                                    " to download it and get all the latest features."),
                                        true);
            } else {
                qDebug() << "A new version of VESC Tool is available. Go to vesc-project.com to download it "
                            "and get all the latest features.";
            }
        }
    } else {
        qWarning() << res;
    }

    reply->abort();
    reply->deleteLater();
}

QString Utility::fwChangeLog()
{
    const QString downloaded = FwArchive::instance()->changelog("CHANGELOG.md");
    if (!downloaded.isEmpty()) {
        return downloaded;
    }

    QFile cl("://res/firmware_changelog.md");
    if (cl.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString::fromUtf8(cl.readAll());
    } else {
        return "";
    }
}

QString Utility::expressChangeLog()
{
    const QString downloaded = FwArchive::instance()->changelog("CHANGELOG_EXPRESS.md");
    if (!downloaded.isEmpty()) {
        return downloaded;
    }

    QFile cl("://res/express_changelog.md");
    if (cl.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString::fromUtf8(cl.readAll());
    } else {
        return "";
    }
}

QString Utility::vescToolChangeLog()
{
    QFile cl("://res/CHANGELOG.md");
    if (cl.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString::fromUtf8(cl.readAll());
    } else {
        return "";
    }
}

QString Utility::aboutText()
{
    return tr("<b>VESC® Tool %1</b><br>"
          #if VT_IS_TEST_VERSION
              "Test Version %2<br>"
          #endif
              "GIT Commit " STR(VT_GIT_COMMIT) "<br>"
          #if defined(VER_ORIGINAL)
              "Original Version<br>"
          #elif defined(VER_PLATINUM)
              "Platinum Version<br>"
          #elif defined(VER_GOLD)
              "Gold Version<br>"
          #elif defined(VER_SILVER)
              "Silver Version<br>"
          #elif defined(VER_BRONZE)
              "Bronze Version<br>"
          #elif defined(VER_FREE)
              "Free of Charge Version<br>"
          #endif
              "&copy; Benjamin Vedder 2016 - 2026<br>"
              "<a href=\"mailto:benjamin@vedder.se\">benjamin@vedder.se</a><br>"
              "<a href=\"https://vesc-project.com/\">https://vesc-project.com/</a>")
            .arg(QString::number(VT_VERSION, 'f', 2))
        #if VT_IS_TEST_VERSION
            .arg(QString::number(VT_IS_TEST_VERSION))
        #endif
            ;
}

/**
 * @brief Utility::librariesText
 * The libraries in this build, with the licenses that have to come with them.
 */
QString Utility::librariesText()
{
    struct Library {
        QString name;
        QString link;
        QString license;
    };

    // Without the ones that only the desktop interface uses, the linker leaves them out of the mobile version
    const QList<Library> libraries = {
    #ifndef USE_MOBILE
        {"esp-serial-flasher", "https://github.com/espressif/esp-serial-flasher", "Apache 2.0"},
    #endif
        {"heatshrink", "https://github.com/atomicobject/heatshrink", "ISC"},
        {"LispBM", "https://github.com/svenssonjoel/lispBM", "GPL 3"},
        {"lzokay", "https://github.com/AxioDL/lzokay", "MIT"},
        {"maddy", "https://github.com/progsource/maddy", "MIT"},
        {"minimp3", "https://github.com/lieff/minimp3", "CC0"},
        {"QCodeEditor", "https://github.com/Megaxela/QCodeEditor", "MIT"},
    #ifndef USE_MOBILE
        {"QCustomPlot", "https://www.qcustomplot.com/", "GPL 3"},
        {"QMarkdownTextEdit", "https://github.com/pbek/qmarkdowntextedit", "MIT"},
        {"SCOWL", "http://wordlist.aspell.net/", tr("words of the spelling check")},
    #endif
        {"zstd", "https://github.com/facebook/zstd", "BSD"},
    };

    QString list = "<p>" + tr("Icons from %1").arg("<a href=\"https://icons8.com/\">Icons8</a>") + "</p><p>";
    QString licenses;
    for (const auto &l: libraries) {
        list += QString("<a href=\"%1\">%2</a> (%3)<br>").arg(l.link, l.name, l.license);

        // The license of VESC Tool is the GPL 3 too, and CC0 needs no notice
        QFile f(":/licenses/" + l.name);
        if (f.open(QIODevice::ReadOnly)) {
            QString text = QString::fromUtf8(f.readAll()).trimmed().toHtmlEscaped();
            text.replace(QRegularExpression("\\n\\s*\\n"), "</p><p>");
            licenses += "<h3>" + l.name + "</h3><p>" + text + "</p>";
        }
    }

    return list + "</p>" + licenses;
}

QString Utility::versionText()
{
    return QString::number(VT_VERSION, 'f', 2) + "-" + QString::number(VT_IS_TEST_VERSION) + "+" + STR(VT_GIT_COMMIT);
}

QString Utility::uuid2Str(QByteArray uuid, bool space)
{
    QString strUuid;
    for (int i = 0;i < uuid.size();i++) {
        QString str = QString::number((uint8_t)uuid.at(i), 16).
                rightJustified(2, '0').toUpper();
        strUuid.append(((i > 0 && space) ? " " : "") + str);
    }

    return strUuid;
}

bool Utility::requestFilePermission()
{
    // Not working since android 13, can only write files
    return true;
}

bool Utility::requestBleScanPermission()
{
#ifdef Q_OS_ANDROID
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
    QtAndroidPrivate::PermissionResult r = QtAndroidPrivate::checkPermission("android.permission.BLUETOOTH_SCAN").result();
    if(r == QtAndroidPrivate::PermissionResult::Denied) {
        r = QtAndroidPrivate::requestPermission("android.permission.BLUETOOTH_SCAN").result();
        if(r == QtAndroidPrivate::PermissionResult::Denied) {
            return false;
        }
    }

    return true;
#else
    return true;
#endif
#else
    return true;
#endif
}

bool Utility::requestBleConnectPermission()
{
#ifdef Q_OS_ANDROID
    QtAndroidPrivate::PermissionResult r = QtAndroidPrivate::checkPermission("android.permission.BLUETOOTH_CONNECT").result();
    if(r == QtAndroidPrivate::PermissionResult::Denied) {
        r = QtAndroidPrivate::requestPermission("android.permission.BLUETOOTH_CONNECT").result();
        if(r == QtAndroidPrivate::PermissionResult::Denied) {
            return false;
        }
    }

    return true;
#else
    return true;
#endif
}

bool Utility::hasLocationPermission()
{
#ifdef Q_OS_ANDROID
    QtAndroidPrivate::PermissionResult r = QtAndroidPrivate::checkPermission("android.permission.ACCESS_FINE_LOCATION").result();
    if (r == QtAndroidPrivate::PermissionResult::Denied) {
        return false;
    } else {
        return true;
    }
#else
    return true;
#endif
}

bool Utility::requestNotificationPermission()
{
#ifdef Q_OS_ANDROID
    if (QNativeInterface::QAndroidApplication::sdkVersion() >= 33) {
        QtAndroidPrivate::PermissionResult r = QtAndroidPrivate::checkPermission("android.permission.POST_NOTIFICATIONS").result();
        if (r == QtAndroidPrivate::PermissionResult::Denied) {
            r = QtAndroidPrivate::requestPermission("android.permission.POST_NOTIFICATIONS").result();
            if (r == QtAndroidPrivate::PermissionResult::Denied) {
                return false;
            }
        }
    }
    return true;
#else
    return true;
#endif
}

void Utility::keepScreenOn(bool on)
{
#ifdef Q_OS_IOS

#endif
#ifdef Q_OS_ANDROID
    QFuture<QVariant> future = QNativeInterface::QAndroidApplication::runOnAndroidMainThread([on]() -> QVariant {
        QJniObject activity = QNativeInterface::QAndroidApplication::context().object();
        if (activity.isValid()) {
            QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");

            if (window.isValid()) {
                const int FLAG_KEEP_SCREEN_ON = 128;
                if (on) {
                    window.callMethod<void>("addFlags", "(I)V", FLAG_KEEP_SCREEN_ON);
                } else {
                    window.callMethod<void>("clearFlags", "(I)V", FLAG_KEEP_SCREEN_ON);
                }
            }
        }
        QJniEnvironment env;
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        }

        return 0;
    });
#else
    (void)on;
#endif
}

void Utility::allowScreenRotation(bool enabled)
{
#ifdef Q_OS_ANDROID
    if (enabled) {
        QJniObject activity = QNativeInterface::QAndroidApplication::context().object();
        activity.callMethod<void>("setRequestedOrientation", "(I)V",
                                  QJniObject::getStaticField<int>("android.content.pm.ActivityInfo",
                                                                  "SCREEN_ORIENTATION_UNSPECIFIED"));
    } else {
        QJniObject activity = QNativeInterface::QAndroidApplication::context().object();
        activity.callMethod<void>("setRequestedOrientation", "(I)V",
                                  QJniObject::getStaticField<int>("android.content.pm.ActivityInfo",
                                                                  "SCREEN_ORIENTATION_PORTRAIT"));
    }
#else
    (void)enabled;
#endif
}

bool Utility::waitSignal(QObject *sender, QString signal, int timeoutMs)
{
    // qDebug() << "LoopLevel" << QThread::currentThread()->loopLevel();

    QEventLoop loop;
    QTimer timeoutTimer;
    timeoutTimer.setSingleShot(true);
    timeoutTimer.start(timeoutMs);
    auto conn1 = QObject::connect(sender, signal.toLocal8Bit().data(), &loop, SLOT(quit()));
    auto conn2 = QObject::connect(&timeoutTimer, SIGNAL(timeout()), &loop, SLOT(quit()));
    loop.exec();

    QObject::disconnect(conn1);
    QObject::disconnect(conn2);

    return timeoutTimer.isActive();
}

bool Utility::writeConfigBlocking(VescInterface *vesc, bool motor)
{
    if (!vesc->isPortConnected()) {
        return false;
    }

    if (motor) {
        vesc->commands()->setMcconf(false);
    } else {
        vesc->commands()->setAppConf();
    }
    return waitSignal(motor ? vesc->mcConfig() : vesc->appConfig(), SIGNAL(writeConfirmed()), 4000);
}

void Utility::sleepWithEventLoop(int timeMs)
{
    QEventLoop loop;
    QTimer timeoutTimer;
    timeoutTimer.setSingleShot(true);
    timeoutTimer.start(timeMs);
    auto conn1 = QObject::connect(&timeoutTimer, SIGNAL(timeout()), &loop, SLOT(quit()));
    loop.exec();
    QObject::disconnect(conn1);
}

bool Utility::canUpdateBaudAllBlocking(VescInterface *vesc, int newBaud)
{
    bool res = false;
    vesc->commands()->canUpdateBaudAll(newBaud, 1000);

    auto conn = connect(vesc->commands(), &Commands::canUpdateBaudRx, [&res, &vesc](bool ok) {
        res = ok;
        if (ok) {
            vesc->emitStatusMessage("Baud update OK!", true);
        } else {
            vesc->emitStatusMessage("Baud update failed", false);
        }
    });

    bool signalRx = waitSignal(vesc->commands(), SIGNAL(canUpdateBaudRx(bool)), 4000);
    disconnect(conn);

    if (!signalRx) {
        vesc->emitStatusMessage("Waiting for baud update timed out", false);
    }

    return res;
}

QString Utility::faultToDescription(mc_fault_code fault)
{
    switch (fault) {
    case FAULT_CODE_OVER_VOLTAGE: return "Input voltage rose above Maximum Input Voltage. Usually regenerative braking on a full battery, or a BMS that cuts off charging. Reduce Battery Current Max Regen, or brake gently when full.";
    case FAULT_CODE_UNDER_VOLTAGE: return "Input voltage dropped below Minimum Input Voltage. Usually an empty or sagging battery, a BMS cutting out, a loose connection or Minimum Input Voltage set too high. On a power supply, raise its current limit.";
    case FAULT_CODE_DRV: return "The gate driver detected a problem and shut off the MOSFETs. Check the motor wires and connectors for shorts. If it repeats with the motor unplugged, the controller is likely damaged. On VESC Maxim and Maxim+ with PH in the hardware name, the current sensors reported the problem instead of the gate driver.";
    case FAULT_CODE_ABS_OVER_CURRENT: return "Motor current spiked above Absolute Maximum Current. Usually motor settings that don't match the motor, Motor Current Max set too close to this limit, or a sensor or wiring problem.";
    case FAULT_CODE_OVER_TEMP_FET: return "The MOSFETs reached MOSFET Temp Cutoff End. Let the controller cool down, improve its cooling or lower the current limits. If the controller is cold, its temperature sensor may be faulty.";
    case FAULT_CODE_OVER_TEMP_MOTOR: return "The motor reached Motor Temp Cutoff End. If the motor isn't actually hot, check Motor Temperature Sensor Type and the sensor wiring, as a wrong type or a faulty wire gives false readings.";
    case FAULT_CODE_GATE_DRIVER_OVER_VOLTAGE: return "The supply voltage of the gate driver is too high. This points to a hardware problem in the controller.";
    case FAULT_CODE_GATE_DRIVER_UNDER_VOLTAGE: return "The supply voltage of the gate driver is too low to switch the MOSFETs safely. This points to a hardware problem in the controller.";
    case FAULT_CODE_MCU_UNDER_VOLTAGE: return "The 3.3 V supply of the processor dropped too low. Check accessories on the 3.3 V and 5 V outputs for shorts or too much load.";
    case FAULT_CODE_BOOTING_FROM_WATCHDOG_RESET: return "The firmware stopped responding and the watchdog restarted the controller. If it repeats, a script may be the reason. From firmware 8.00 scripts start again, unless three starts in a row crashed. Before that they stay stopped until the next restart.";
    case FAULT_CODE_ENCODER_SPI: return "Communication with the encoder failed. Check the encoder wiring and connector, its supply, and that Sensor Port Mode matches the encoder.";
    case FAULT_CODE_ENCODER_SINCOS_BELOW_MIN_AMPLITUDE: return "The sin/cos encoder signal is too weak. Check the encoder wiring, the magnet position, and that Sine Amplitude and Cosine Amplitude match the encoder.";
    case FAULT_CODE_ENCODER_SINCOS_ABOVE_MAX_AMPLITUDE: return "The sin/cos encoder signal is too strong. Check that Sine Amplitude and Cosine Amplitude match the encoder, and that the magnet is not too close.";
    case FAULT_CODE_FLASH_CORRUPTION: return "The firmware failed its integrity check. Upload the firmware again before using the controller.";
    case FAULT_CODE_HIGH_OFFSET_CURRENT_SENSOR_1: return "Current sensor 1 reads far from zero when no current flows. This usually means the current sensing hardware is damaged.";
    case FAULT_CODE_HIGH_OFFSET_CURRENT_SENSOR_2: return "Current sensor 2 reads far from zero when no current flows. This usually means the current sensing hardware is damaged.";
    case FAULT_CODE_HIGH_OFFSET_CURRENT_SENSOR_3: return "Current sensor 3 reads far from zero when no current flows. This usually means the current sensing hardware is damaged.";
    case FAULT_CODE_UNBALANCED_CURRENTS: return "The currents measured in the three motor wires don't add up to zero. This usually means a current sensor is damaged or disconnected.";
    case FAULT_CODE_BRK: return "The hardware overcurrent protection shut off the MOSFETs. Usually a short in the motor wires or a damaged power stage. The controller stays off until it is restarted.";
    case FAULT_CODE_RESOLVER_LOT: return "The encoder lost track of the rotor position or sent invalid data. Check the encoder wiring and shielding.";
    case FAULT_CODE_RESOLVER_DOS: return "The resolver signal is degraded. Check the resolver wiring and shielding.";
    case FAULT_CODE_RESOLVER_LOS: return "The resolver signal was lost. Check that the resolver is connected.";
    case FAULT_CODE_FLASH_CORRUPTION_APP_CFG: return "The stored app configuration failed its checksum, so defaults are loaded. Restore a backup or set up the inputs again.";
    case FAULT_CODE_FLASH_CORRUPTION_MC_CFG: return "The stored motor configuration failed its checksum, so defaults are loaded. Restore a backup or run the motor setup again before riding.";
    case FAULT_CODE_ENCODER_NO_MAGNET: return "The encoder doesn't detect the magnet. Check that the magnet is in place, centered and close enough to the encoder.";
    case FAULT_CODE_ENCODER_MAGNET_TOO_STRONG: return "The magnet is too strong or too close to the encoder. Increase the gap between them.";
    case FAULT_CODE_PHASE_FILTER: return "The measured motor voltage didn't match the commanded output at low speed. Usually a fault in the controller's voltage sensing or power stage, though some motors also trigger it.";
    case FAULT_CODE_ENCODER_FAULT: return "The encoder reported an error or too many communication errors. Check the encoder wiring, its supply and the magnet alignment.";
    case FAULT_CODE_LV_OUTPUT_FAULT: return "The protection on the 3.3 V or 5 V output tripped. Check accessories on those outputs for shorts or too much load.";
    case FAULT_CODE_ENCODER_SLIP: return "The encoder and the sensorless observer disagreed on the rotor angle for 0.5 s. Usually a slipping encoder or magnet, or a wrong Encoder Offset. Only checked when Encoder Slip is enabled in Additional Faults.";
    case FAULT_CODE_OVERSPEED: return "Motor speed went above Max ERPM. Only checked when Overspeed is enabled in Additional Faults.";
    case FAULT_CODE_UNDERSPEED: return "Reverse motor speed went past Max ERPM Reverse. Only checked when Underspeed is enabled in Additional Faults.";
    case FAULT_CODE_ABS_OVERSPEED: return "Motor speed went above ERPM ABS Overspeed. Only checked when Absolute Overspeed is enabled in Additional Faults.";
    case FAULT_CODE_THROTTLE_RANGE: return "The ADC throttle voltage went outside ADC1 Abs Min Voltage to ADC1 Abs Max Voltage, or the two channels of a redundant throttle differed by more than Redundant Throttle Max Diff. Usually a broken throttle wire, connector or sensor.";
    default: return "";
    }
}

QString Utility::detectAllFoc(VescInterface *vesc,
                              bool detect_can, double max_power_loss, double min_current_in,
                              double max_current_in, double openloop_rpm, double sl_erpm)
{
    QString res;
    bool detectOk = true;

    vesc->commands()->disableAppOutput(180000, true);
    Utility::sleepWithEventLoop(100);

    vesc->commands()->detectAllFoc(detect_can, max_power_loss, min_current_in,
                                   max_current_in, openloop_rpm, sl_erpm);

    QEventLoop loop;
    QTimer timeoutTimer;
    QTimer pollTimer;
    timeoutTimer.setSingleShot(true);
    timeoutTimer.start(180000);
    pollTimer.start(100);

    int resDetect = 0;
    auto conn = connect(vesc->commands(), &Commands::detectAllFocReceived,
                        [&resDetect, &loop](int result) {
        resDetect = result;
        loop.quit();
    });

    QString pollRes;
    auto conn2 = connect(&pollTimer, &QTimer::timeout,
                        [&pollRes, &loop, &vesc]() {
        if (!vesc->isPortConnected()) {
            pollRes = "Device disconnected during detection.";
            loop.quit();
        }
    });

    connect(&timeoutTimer, SIGNAL(timeout()), &loop, SLOT(quit()));
    loop.exec();

    disconnect(conn);
    disconnect(conn2);

    if (timeoutTimer.isActive() && pollRes.isEmpty()) {
        if (resDetect >= 0) {
            ConfigParams *p = vesc->mcConfig();
            ConfigParams *ap = vesc->appConfig();

            // MCConf should have been sent after the detection
            vesc->commands()->getAppConf();
            waitSignal(ap, SIGNAL(updated()), 4000);

            auto genRes = [&p, &ap]() {
                QString sensors;
                switch (p->getParamEnum("foc_sensor_mode")) {
                case 0: sensors = "Sensorless"; break;
                case 1: sensors = "Encoder"; break;
                case 2: sensors = "Hall Sensors"; break;
                default: break; }
                QString text = QString("VESC ID            : %1\n"
                                       "Motor current      : %2 A\n"
                                       "Motor R            : %3 mΩ\n"
                                       "Motor L            : %4 µH\n"
                                       "Motor Lq-Ld        : %5 µH\n"
                                       "Motor Flux Linkage : %6 mWb\n"
                                       "Temp Comp          : %7\n"
                                       "Sensors            : %8").
                        arg(ap->getParamInt("controller_id")).
                        arg(p->getParamDouble("l_current_max"), 0, 'f', 2).
                        arg(p->getParamDouble("foc_motor_r") * 1e3, 0, 'f', 2).
                        arg(p->getParamDouble("foc_motor_l") * 1e6, 0, 'f', 2).
                        arg(p->getParamDouble("foc_motor_ld_lq_diff") * 1e6, 0, 'f', 2).
                        arg(p->getParamDouble("foc_motor_flux_linkage") * 1e3, 0, 'f', 2).
                        arg(p->getParamBool("foc_temp_comp") ? "True" : "False").
                        arg(sensors);

                if (p->getParamEnum("foc_sensor_mode") == 2) {
                    QStringList table;
                    for (int i = 0;i < 8;i++) {
                        table.append(QString::number(p->getParamInt(QString("foc_hall_table__%1").arg(i))));
                    }
                    text += "\nHall Table         : " + table.join(", ");
                }

                return text;
            };

            QVector<int> canDevs;
            if (detect_can) {
                if (!vesc->commands()->getSendCan()) {
                    res = genRes();
                }

                canDevs = Utility::scanCanVescOnly(vesc);
            } else {
                res = genRes();
            }

            int canLastFwd = vesc->commands()->getSendCan();
            int canLastId = vesc->commands()->getCanSendId();
            vesc->ignoreCanChange(true);

            if (!canDevs.empty()) {
                res += "\n\nVESCs on CAN-bus:";
            }

            for (int id: canDevs) {
                vesc->commands()->setSendCan(true, id);
                if (!checkFwCompatibility(vesc)) {
                    vesc->emitMessageDialog("FW Versions",
                                            "All ESCs must have the latest firmware to perform this operation.",
                                            false, false);
                    break;
                }

                vesc->commands()->getMcconf();
                waitSignal(p, SIGNAL(updated()), 4000);
                vesc->commands()->getAppConf();
                waitSignal(ap, SIGNAL(updated()), 4000);
                res += "\n\n" + genRes();
            }

            vesc->commands()->setSendCan(canLastFwd, canLastId);
            vesc->ignoreCanChange(false);
            vesc->commands()->getMcconf();
            waitSignal(p, SIGNAL(updated()), 4000);
            vesc->commands()->getAppConf();
            waitSignal(ap, SIGNAL(updated()), 4000);
        } else {
            QString reason;
            switch (resDetect) {
            case -1: reason = "Persistent fault, check realtime data page"; break;
            case -10: reason = "Flux linkage detection failed"; break;
            case -50: reason = "CAN detection timeout"; break;
            case -51: reason = "CAN detection failed"; break;
            case -100 + FAULT_CODE_NONE: reason = "No fault, detection failed for an unknown reason"; break;
            default:
                reason = resDetect > -100 ? faultToDescription(mc_fault_code(resDetect + 100)) : "";
                if (reason.isEmpty()) {
                    reason = QString::number(resDetect);
                }
                break;
            }

            res = QString("Detection failed. Reason:\n%1").arg(reason);
            detectOk = false;
        }
    } else {
        if (!pollRes.isEmpty()) {
            res = QString("Detection failed. Reason:\n%1").arg(pollRes);
        } else {
            res = "Detection timed out.";
        }
        detectOk = false;
    }

    if (detectOk) {
        res.prepend("Success!\n\n");
    }

    vesc->commands()->disableAppOutput(0, true);

    return res;
}

QVector<double> Utility::measureRLBlocking(VescInterface *vesc)
{
    QVector<double> res;

    vesc->commands()->measureRL();

    auto conn = connect(vesc->commands(), &Commands::motorRLReceived, [&res](double r, double l, double ld_lq_diff) {
        res.append(r);
        res.append(l);
        res.append(ld_lq_diff);
    });

    waitSignal(vesc->commands(), SIGNAL(motorRLReceived(double, double, double)), 8000);
    disconnect(conn);

    return res;
}

double Utility::measureLinkageOpenloopBlocking(VescInterface *vesc, double current,
                                               double erpm_per_sec, double low_duty, double resistance, double inductance)
{
    double res = -1.0;

    vesc->commands()->measureLinkageOpenloop(current, erpm_per_sec, low_duty, resistance, inductance);

    auto conn = connect(vesc->commands(), &Commands::motorLinkageReceived, [&res](double flux_linkage) {
        res = flux_linkage;
    });

    waitSignal(vesc->commands(), SIGNAL(motorLinkageReceived(double)), 12000);
    disconnect(conn);

    return res;
}

QVector<int> Utility::measureHallFocBlocking(VescInterface *vesc, double current)
{
    QVector<int> resDetect;
    vesc->commands()->measureHallFoc(current);

    auto conn = connect(vesc->commands(), &Commands::focHallTableReceived,
                        [&resDetect](QVector<int> hall_table, int res) {
            resDetect.append(res);
            resDetect.append(hall_table);
    });

    bool rx = waitSignal(vesc->commands(), SIGNAL(focHallTableReceived(QVector<int>, int)), 25000);
    disconnect(conn);

    if (!rx) {
        resDetect.append(-10);
    }

    return resDetect;
}

ENCODER_DETECT_RES Utility::measureEncoderBlocking(VescInterface *vesc, double current)
{
    ENCODER_DETECT_RES resDetect;
    vesc->commands()->measureEncoder(current);

    auto conn = connect(vesc->commands(), &Commands::encoderParamReceived,
                        [&resDetect](ENCODER_DETECT_RES res) {
            resDetect = res;
    });

    waitSignal(vesc->commands(), SIGNAL(encoderParamReceived(ENCODER_DETECT_RES)), 50000);
    disconnect(conn);

    return resDetect;
}

// Why the encoder detection failed, or an empty string if it did not. The firmware says it with the offset: 1001 when no
// encoder is configured, and from 8.00 1100 plus the fault code when a fault stopped the detection.
QString Utility::encoderDetectError(double offset)
{
    if (offset <= 1000.0) {
        return QString();
    }

    int fault = qRound(offset) - 1100;
    if (fault <= FAULT_CODE_NONE) {
        return tr("Encoder support is not enabled. Enable it in the general settings.");
    }

    QString name = Commands::faultToStr(mc_fault_code(fault));
    QString description = faultToDescription(mc_fault_code(fault));
    if (description.isEmpty()) {
        return tr("A fault stopped the detection: %1 (%2)").arg(name).arg(fault);
    }
    return tr("A fault stopped the detection: %1\n\n%2").arg(name, description);
}

bool Utility::waitMotorStop(VescInterface *vesc, double erpmTres, int timeoutMs)
{
    QTimer t;
    t.start(timeoutMs);
    t.setSingleShot(true);

    auto val = getMcValuesBlocking(vesc);
    while (t.isActive() && fabs(val.rpm) > erpmTres) {
        val = getMcValuesBlocking(vesc);
        sleepWithEventLoop(100);
    }

    return t.isActive();
}

bool Utility::resetInputCan(VescInterface *vesc, QVector<int> canIds)
{
    bool res = true;

    bool canLastFwd = vesc->commands()->getSendCan();
    int canLastId = vesc->commands()->getCanSendId();

    vesc->ignoreCanChange(true);

    auto update = [vesc]() {
        bool res = true;
        ConfigParams *ap = vesc->appConfig();

        if (isConnectedToHwVesc(vesc)) {
            if (!checkFwCompatibility(vesc, true)) {
                vesc->emitMessageDialog("FW Versions",
                                        "All ESCs must have the latest firmware to perform this operation.",
                                        false, false);
                res = false;
                qWarning() << "Incompatible firmware";
                return false;
            }

            vesc->commands()->getAppConf();
            res = waitSignal(ap, SIGNAL(updated()), 4000);

            if (!res) {
                qWarning() << "Appconf not received";
                return false;
            }

            int canId = ap->getParamInt("controller_id");

            int canStatus;
            int canStatus2;
            bool has_bitfield_params = ap->hasParam("can_status_msgs_r1");
            if (has_bitfield_params) {
                canStatus = ap->getParamInt("can_status_msgs_r1");
                canStatus2 = ap->getParamInt("can_status_msgs_r2");
            } else {
                canStatus = ap->getParamEnum("send_can_status");
            }

            vesc->commands()->getAppConfDefault();
            res = waitSignal(ap, SIGNAL(updated()), 4000);

            if (!res) {
                qWarning() << "Default appconf not received";
                return false;
            }

            ap->updateParamInt("controller_id", canId);
            if (has_bitfield_params) {
                ap->updateParamInt("can_status_msgs_r1", canStatus);
                ap->updateParamInt("can_status_msgs_r2", canStatus2);
            } else {
                ap->updateParamEnum("send_can_status", canStatus);
            }

            vesc->commands()->setAppConf();
            res = waitSignal(vesc->commands(), SIGNAL(ackReceived(QString)), 4000);

            if (!res) {
                qWarning() << "Appconf set no ack received";
                return false;
            }
        }

        return res;
    };

    // Local VESC first
    vesc->commands()->setSendCan(false);
    res = update();

    // All VESCs on CAN-bus
    if (res) {
        for (int id: canIds) {
            vesc->commands()->setSendCan(true, id);

            res = update();
            if (!res) {
                break;
            }
        }
    }

    vesc->commands()->setSendCan(canLastFwd, canLastId);

    if (isConnectedToHwVesc(vesc)) {
        vesc->commands()->getAppConf();
        ConfigParams *ap = vesc->appConfig();
        if (!waitSignal(ap, SIGNAL(updated()), 4000)) {
            qWarning() << "Appconf not received";
            res = false;
        }
    }

    vesc->ignoreCanChange(false);

    return res;
}

bool Utility::setBatteryCutCan(VescInterface *vesc, QVector<int> canIds, double cutStart, double cutEnd)
{
    vesc->mcConfig()->updateParamDouble("l_battery_cut_start", cutStart);
    vesc->mcConfig()->updateParamDouble("l_battery_cut_end", cutEnd);
    return setMcParamsFromCurrentConfigAllCan(vesc, canIds, {"l_battery_cut_start", "l_battery_cut_end"});
}

bool Utility::setBatteryCutCanFromCurrentConfig(VescInterface *vesc, QVector<int> canIds, bool cautious)
{
    ConfigParams *p = vesc->mcConfig();

    int battType = p->getParamEnum("si_battery_type");
    int cells = p->getParamInt("si_battery_cells");
    double start = -1.0;
    double end = -1.0;

    if (cautious) {
        if (battType == 0) {
            start = 3.4;
            end = 3.0;
        } else if (battType == 1) {
            start = 2.9;
            end = 2.6;
        } else {
            return false;
        }
    } else {
        if (battType == 0) {
            start = 2.7;
            end = 2.5;
        } else if (battType == 1) {
            start = 2.5;
            end = 2.2;
        } else {
            return false;
        }
    }

    start *= (double)cells;
    end *= (double)cells;

    vesc->mcConfig()->updateParamDouble("l_battery_cut_start", start);
    vesc->mcConfig()->updateParamDouble("l_battery_cut_end", end);
    return setMcParamsFromCurrentConfigAllCan(vesc, canIds, {"l_battery_cut_start", "l_battery_cut_end",
                                              "si_battery_type", "si_battery_cells"});
}

/**
 * @brief Utility::setMcParamsFromCurrentConfigAllCan
 * Apply parameters to the selected VESC, or to the local VESC and the listed CAN devices.
 *
 * @param vesc
 * VescInterface pointer
 *
 * @param canIds
 * A list with CAN-IDs to send the parameters to
 *
 * @param params
 * The motor configuration parameters to set
 *
 * @return
 * True for success, false otherwise.
 */
bool Utility::setMcParamsFromCurrentConfigAllCan(VescInterface *vesc, QVector<int> canIds, QStringList params)
{
    bool res = true;

    ConfigParams *config = vesc->mcConfig();
    QVector<QPair<QString, ConfigParam>> paramVec;

    for (auto s: params) {
        paramVec.append(qMakePair(s, config->getParamCopy(s)));
    }

    auto updateConf = [&vesc, &config, &paramVec]() {
        if (!checkFwCompatibility(vesc)) {
            vesc->emitMessageDialog("FW Versions",
                                    "All ESCs must have the latest firmware to perform this operation.",
                                    false, false);
            return false;
        }

        vesc->commands()->getMcconf();

        if (!waitSignal(config, SIGNAL(updated()), 4000)) {
            vesc->emitMessageDialog("Read Motor Configuration",
                                    "Could not read motor configuration.",
                                    false, false);

            return false;
        }

        for (auto p: paramVec) {
            config->updateParamFromOther(p.first, p.second, nullptr);
        }

        if (!writeConfigBlocking(vesc, true)) {
            vesc->emitMessageDialog("Write Motor Configuration",
                                    "Could not write motor configuration.",
                                    false, false);

            return false;
        }

        return true;
    };

    auto *cmd = vesc->commands();
    bool forward = canIds.isEmpty() && cmd->getSendCan();
    vesc->canTmpOverride(forward, forward ? cmd->getCanSendId() : 0);

    if (isConnectedToHwVesc(vesc)) {
        res = updateConf();
    }

    // Now every VESC on the CAN-bus
    if (res) {
        for (int id: canIds) {
            vesc->canTmpOverride(true, id);

            if (isConnectedToHwVesc(vesc)) {
                res = updateConf();
                if (!res) {
                    break;
                }
            }
        }
    }

    vesc->canTmpOverrideEnd();

    vesc->commands()->getMcconf();
    if (!waitSignal(config, SIGNAL(updated()), 4000)) {
        res = false;

        if (!res) {
            vesc->emitMessageDialog("Read Motor Configuration",
                                    "Could not read motor configuration.",
                                    false, false);
        }
    }


    return res;
}

bool Utility::setInvertDirection(VescInterface *vesc, int canId, bool inverted)
{
    bool res = true;

    bool canLastFwd = vesc->commands()->getSendCan();
    int canLastId = vesc->commands()->getCanSendId();

    vesc->ignoreCanChange(true);
    vesc->commands()->setSendCan(canId >= 0, canId);

    if (!checkFwCompatibility(vesc, true)) {
        vesc->emitMessageDialog("FW Versions",
                                "All ESCs must have the latest firmware to perform this operation.",
                                false, false);
        res = false;
    }

    ConfigParams *p = vesc->mcConfig();

    if (res) {
        vesc->commands()->getMcconf();
        res = waitSignal(p, SIGNAL(updated()), 4000);
    }

    if (res) {
        p->updateParamBool("m_invert_direction", inverted);
        vesc->commands()->setMcconf(false);
        res = waitSignal(vesc->commands(), SIGNAL(ackReceived(QString)), 4000);
    }

    vesc->commands()->setSendCan(canLastFwd, canLastId);
    vesc->commands()->getMcconf();
    if (!waitSignal(p, SIGNAL(updated()), 4000)) {
        res = false;
    }

    vesc->ignoreCanChange(false);

    return res;
}

bool Utility::getInvertDirection(VescInterface *vesc, int canId)
{
    bool res = false;

    bool canLastFwd = vesc->commands()->getSendCan();
    int canLastId = vesc->commands()->getCanSendId();
    bool wasVesc = vesc->getLastFwRxParams().hwType == HW_TYPE_VESC;

    vesc->ignoreCanChange(true);
    vesc->commands()->setSendCan(canId >= 0, canId);

    if (!checkFwCompatibility(vesc, true)) {
        vesc->emitMessageDialog("FW Versions",
                                "All ESCs must have the latest firmware to perform this operation.",
                                false, false);
        vesc->commands()->setSendCan(canLastFwd, canLastId);
        vesc->ignoreCanChange(false);
        return false;
    }

    ConfigParams *p = vesc->mcConfig();
    vesc->commands()->getMcconf();
    if (waitSignal(p, SIGNAL(updated()), 4000)) {
        res = p->getParamBool("m_invert_direction");
    } else {
        vesc->emitMessageDialog("Read Direction",
                                "Could not read direction",
                                false, false);
    }

    vesc->commands()->setSendCan(canLastFwd, canLastId);

    if (wasVesc) {
        vesc->commands()->getMcconf();
        waitSignal(p, SIGNAL(updated()), 4000);
    }

    vesc->ignoreCanChange(false);

    return res;
}

QString Utility::testDirection(VescInterface *vesc, int canId, double duty, int ms)
{
    vesc->commands()->disableAppOutput(ms, true);
    Utility::sleepWithEventLoop(100);

    vesc->canTmpOverride(canId >= 0, canId);

    QEventLoop loop;
    QTimer timeoutTimer;
    QTimer pollTimer;
    timeoutTimer.setSingleShot(true);
    timeoutTimer.start(ms);
    pollTimer.start(40);

    QString pollRes = "Ok";
    auto conn = connect(&pollTimer, &QTimer::timeout,
                        [&pollRes, &loop, &vesc, &duty, &ms, &timeoutTimer]() {
        if (!vesc->isPortConnected()) {
            pollRes = "Device disconnected.";
            loop.quit();
        } else {
            double d = 2.0 * duty * (double)(ms - timeoutTimer.remainingTime()) / (double)ms;
            if (fabs(d) > fabs(duty)) {
                d = duty;
            }
            vesc->commands()->setDutyCycle(d);
        }
    });

    connect(&timeoutTimer, SIGNAL(timeout()), &loop, SLOT(quit()));
    loop.exec();

    disconnect(conn);
    vesc->commands()->setCurrent(0.0);
    vesc->canTmpOverrideEnd();

    return pollRes;
}

/**
 * @brief Utility::restoreConfAll
 * Restore the VESC configuration to the default values.
 *
 * @param vesc
 * Pointer to a connected VescInterface instance.
 *
 * @param can
 * Scan CAN-bus and restore all devices.
 *
 * @param mc
 * Restore mc configuration.
 *
 * @param app
 * Restore app configuration.
 *
 * @return
 * true for success, false otherwise.
 */
bool Utility::restoreConfAll(VescInterface *vesc, bool can, bool mc, bool app)
{
    bool res = true;

    bool canLastFwd = vesc->commands()->getSendCan();
    int canLastId = vesc->commands()->getCanSendId();

    vesc->ignoreCanChange(true);
    vesc->commands()->setSendCan(false);

    auto update = [mc, app, vesc]() {
        bool res = true;
        if (!isConnectedToHwVesc(vesc)) {
            return true;
        }

        if (!checkFwCompatibility(vesc)) {
            vesc->emitMessageDialog("FW Versions",
                                    "All devices must have the latest firmware to perform this operation.",
                                    false, false);
            return false;
        }

        if (mc) {
            ConfigParams *p = vesc->mcConfig();
            vesc->commands()->getMcconfDefault();
            res = waitSignal(p, SIGNAL(updated()), 4000);

            if (res) {
                vesc->commands()->setMcconf(false);
                res = waitSignal(vesc->commands(), SIGNAL(ackReceived(QString)), 4000);
            } else {
                return false;
            }
        }

        if (app) {
            ConfigParams *p = vesc->appConfig();
            vesc->commands()->getAppConfDefault();
            res = waitSignal(p, SIGNAL(updated()), 4000);

            if (res) {
                vesc->commands()->setAppConf();
                res = waitSignal(vesc->commands(), SIGNAL(ackReceived(QString)), 4000);
            } else {
                return false;
            }
        }

        return res;
    };

    res = update();

    if (res && can) {
        QVector<int> canDevs = Utility::scanCanVescOnly(vesc);
        // The scan ends its CAN override with ignoreCanChange(false)
        vesc->ignoreCanChange(true);

        for (int d: canDevs) {
            vesc->commands()->setSendCan(true, d);
            res = update();
            if (!res) {
                break;
            }
        }
    }

    vesc->commands()->setSendCan(canLastFwd, canLastId);
    vesc->ignoreCanChange(false);

    if (can) {
        if (!isConnectedToHwVesc(vesc)) {
            return res;
        }

        if (mc) {
            ConfigParams *p = vesc->mcConfig();
            vesc->commands()->getMcconf();
            if (!waitSignal(p, SIGNAL(updated()), 4000)) {
                res = false;
                qWarning() << "Could not restore mc conf";
            }
        }

        if (app) {
            ConfigParams *p = vesc->appConfig();
            vesc->commands()->getAppConf();
            if (!waitSignal(p, SIGNAL(updated()), 4000)) {
                res = false;
                qWarning() << "Could not restore app conf";
            }
        }
    }

    return res;
}

bool Utility::almostEqual(double A, double B, double eps)
{
    return fabs(A - B) <= eps * fmax(1.0f, fmax(fabs(A), fabs(B)));
}

bool Utility::createParamParserC(VescInterface *vesc, QString filename)
{
    if (filename.toLower().endsWith(".c") || filename.toLower().endsWith(".h")) {
        filename.chop(2);
    }

    QString sourceFileName = filename + ".c";
    QString headerFileName = filename + ".h";

    QFile sourceFile(sourceFileName);
    if (!sourceFile.open(QIODevice::WriteOnly)) {
        qWarning() << tr("Could not open %1 for writing").arg(sourceFileName);
        return false;
    }

    QFile headerFile(headerFileName);
    if (!headerFile.open(QIODevice::WriteOnly)) {
        qWarning() << tr("Could not open %1 for writing").arg(headerFileName);
        return false;
    }

    bool ok = true;
    QTextStream outSource(&sourceFile);
    QTextStream outHeader(&headerFile);
    QFileInfo headerInfo(headerFile);
    QString headerNameStr = headerInfo.fileName().toUpper().replace(".", "_") + "_";
    QString prefix = headerInfo.fileName();
    prefix.chop(2);

    outHeader << "// This file is autogenerated by VESC Tool\n\n";

    outHeader << "#ifndef " + headerNameStr + "\n";
    outHeader << "#define " + headerNameStr + "\n\n";

    outHeader << "#include \"datatypes.h\"\n";
    outHeader << "#include <stdint.h>\n";
    outHeader << "#include <stdbool.h>\n\n";

    outHeader << "// Constants\n";
    outHeader << "#define MCCONF_SIGNATURE\t\t" << vesc->mcConfig()->getSignature() << "\n";
    outHeader << "#define APPCONF_SIGNATURE\t\t" << vesc->appConfig()->getSignature() << "\n\n";

    outHeader << "// Functions\n";
    outHeader << "int32_t " << prefix << "_serialize_mcconf(uint8_t *buffer, const mc_configuration *conf);\n";
    outHeader << "int32_t " << prefix << "_serialize_appconf(uint8_t *buffer, const app_configuration *conf);\n\n";

    outHeader << "bool " << prefix << "_deserialize_mcconf(const uint8_t *buffer, mc_configuration *conf);\n";
    outHeader << "bool " << prefix << "_deserialize_appconf(const uint8_t *buffer, app_configuration *conf);\n\n";

    outHeader << "void " << prefix << "_set_defaults_mcconf(mc_configuration *conf);\n";
    outHeader << "void " << prefix << "_set_defaults_appconf(app_configuration *conf);\n\n";

    outHeader << "// " + headerNameStr + "\n";
    outHeader << "#endif\n";

    outSource << "// This file is autogenerated by VESC Tool\n\n";
    outSource << "#include <string.h>\n";
    outSource << "#include \"buffer.h\"\n";
    outSource << "#include \"conf_general.h\"\n";
    outSource << "#include \"" << headerInfo.fileName() << "\"\n\n";

    outSource << "int32_t " << prefix << "_serialize_mcconf(uint8_t *buffer, const mc_configuration *conf) {\n";
    outSource << "\t" << "int32_t ind = 0;\n\n";
    outSource << "\t" << "buffer_append_uint32(buffer, MCCONF_SIGNATURE, &ind);\n\n";
    ok = serialFunc(vesc->mcConfig(), outSource) && ok;
    outSource << "\n\t" << "return ind;\n";
    outSource << "}\n\n";

    outSource << "int32_t " << prefix << "_serialize_appconf(uint8_t *buffer, const app_configuration *conf) {\n";
    outSource << "\t" << "int32_t ind = 0;\n\n";
    outSource << "\t" << "buffer_append_uint32(buffer, APPCONF_SIGNATURE, &ind);\n\n";
    ok = serialFunc(vesc->appConfig(), outSource) && ok;
    outSource << "\n\t" << "return ind;\n";
    outSource << "}\n\n";

    outSource << "bool " << prefix << "_deserialize_mcconf(const uint8_t *buffer, mc_configuration *conf) {\n";
    outSource << "\t" << "int32_t ind = 0;\n\n";
    outSource << "\t" << "uint32_t signature = buffer_get_uint32(buffer, &ind);\n";
    outSource << "\t" << "if (signature != MCCONF_SIGNATURE) {\n";
    outSource << "\t\t" << "return false;\n";
    outSource << "\t" << "}\n\n";
    ok = deserialFunc(vesc->mcConfig(), outSource) && ok;
    outSource << "\n\t" << "return true;\n";
    outSource << "}\n\n";

    outSource << "bool " << prefix << "_deserialize_appconf(const uint8_t *buffer, app_configuration *conf) {\n";
    outSource << "\t" << "int32_t ind = 0;\n\n";
    outSource << "\t" << "uint32_t signature = buffer_get_uint32(buffer, &ind);\n";
    outSource << "\t" << "if (signature != APPCONF_SIGNATURE) {\n";
    outSource << "\t\t" << "return false;\n";
    outSource << "\t" << "}\n\n";
    ok = deserialFunc(vesc->appConfig(), outSource) && ok;
    outSource << "\n\t" << "return true;\n";
    outSource << "}\n\n";

    outSource << "void " << prefix << "_set_defaults_mcconf(mc_configuration *conf) {\n";
    ok = defaultFunc(vesc->mcConfig(), outSource) && ok;
    outSource << "}\n\n";

    outSource << "void " << prefix << "_set_defaults_appconf(app_configuration *conf) {\n";
    ok = defaultFunc(vesc->appConfig(), outSource) && ok;
    outSource << "}\n";

    outHeader.flush();
    outSource.flush();
    headerFile.close();
    sourceFile.close();

    return ok;
}

bool Utility::createParamParserC(ConfigParams *params, QString configName, QString filename)
{
    if (filename.toLower().endsWith(".c") || filename.toLower().endsWith(".h")) {
        filename.chop(2);
    }

    QString sourceFileName = filename + ".c";
    QString headerFileName = filename + ".h";

    QFile sourceFile(sourceFileName);
    if (!sourceFile.open(QIODevice::WriteOnly)) {
        qWarning() << tr("Could not open %1 for writing").arg(sourceFileName);
        return false;
    }

    QFile headerFile(headerFileName);
    if (!headerFile.open(QIODevice::WriteOnly)) {
        qWarning() << tr("Could not open %1 for writing").arg(headerFileName);
        return false;
    }

    bool ok = true;
    QTextStream outSource(&sourceFile);
    QTextStream outHeader(&headerFile);
    QFileInfo headerInfo(headerFile);
    QString headerNameStr = headerInfo.fileName().toUpper().replace(".", "_") + "_";
    QString prefix = headerInfo.fileName();
    prefix.chop(2);

    QString signatureString = QString("%1_SIGNATURE").arg(configName.toUpper());

    outHeader << "// This file is autogenerated by VESC Tool\n\n";

    outHeader << "#ifndef " + headerNameStr + "\n";
    outHeader << "#define " + headerNameStr + "\n\n";

    outHeader << "#include \"datatypes.h\"\n";
    outHeader << "#include <stdint.h>\n";
    outHeader << "#include <stdbool.h>\n\n";

    outHeader << "// Constants\n";
    outHeader << "#define " << signatureString << "\t\t" << params->getSignature() << "\n";

    uint32_t serializedLength = 0;
    ok = calculateSerializedLength(params, serializedLength) && ok;
    outHeader << "#define SERIALIZED_CONFIG_LENGTH\t" << serializedLength << "\n\n";

    outHeader << "// Functions\n";
    outHeader << "int32_t " << prefix << "_serialize_" << configName.toLower() << "(uint8_t *buffer, const " << configName << " *conf);\n";
    outHeader << "bool " << prefix << "_deserialize_" << configName.toLower() << "(const uint8_t *buffer, " << configName << " *conf);\n";
    outHeader << "void " << prefix << "_set_defaults_" << configName.toLower() << "(" << configName << " *conf);\n\n";

    outHeader << "// " + headerNameStr + "\n";
    outHeader << "#endif\n";

    outSource << "// This file is autogenerated by VESC Tool\n\n";
    outSource << "#include <string.h>\n";
    outSource << "#include \"buffer.h\"\n";
    outSource << "#include \"conf_general.h\"\n";
    outSource << "#include \"" << headerInfo.fileName() << "\"\n\n";

    outSource << "int32_t " << prefix << "_serialize_" << configName.toLower() << "(uint8_t *buffer, const " << configName << " *conf) {\n";
    outSource << "\t" << "int32_t ind = 0;\n\n";
    outSource << "\t" << "buffer_append_uint32(buffer, " << signatureString << ", &ind);\n\n";
    ok = serialFunc(params, outSource) && ok;
    outSource << "\n\t" << "return ind;\n";
    outSource << "}\n\n";

    outSource << "bool " << prefix << "_deserialize_" << configName.toLower() << "(const uint8_t *buffer, " << configName << " *conf) {\n";
    outSource << "\t" << "int32_t ind = 0;\n\n";
    outSource << "\t" << "uint32_t signature = buffer_get_uint32(buffer, &ind);\n";
    outSource << "\t" << "if (signature != " << signatureString << ") {\n";
    outSource << "\t\t" << "return false;\n";
    outSource << "\t" << "}\n\n";
    ok = deserialFunc(params, outSource) && ok;
    outSource << "\n\t" << "return true;\n";
    outSource << "}\n\n";

    outSource << "void " << prefix << "_set_defaults_" << configName.toLower() << "(" << configName << " *conf) {\n";
    ok = defaultFunc(params, outSource) && ok;
    outSource << "}\n\n";

    outHeader.flush();
    outSource.flush();
    headerFile.close();
    sourceFile.close();

    return ok;
}

bool Utility::createCompressedConfigC(ConfigParams *params, QString configName, QString filename)
{
    if (filename.toLower().endsWith(".c") || filename.toLower().endsWith(".h")) {
        filename.chop(2);
    }

    QString sourceFileName = filename + ".c";
    QString headerFileName = filename + ".h";

    QFile sourceFile(sourceFileName);
    if (!sourceFile.open(QIODevice::WriteOnly)) {
        qWarning() << tr("Could not open %1 for writing").arg(sourceFileName);
        return false;
    }

    QFile headerFile(headerFileName);
    if (!headerFile.open(QIODevice::WriteOnly)) {
        qWarning() << tr("Could not open %1 for writing").arg(headerFileName);
        return false;
    }

    QTextStream outSource(&sourceFile);
    QTextStream outHeader(&headerFile);
    QFileInfo headerInfo(headerFile);
    QString headerNameStr = headerInfo.fileName().toUpper().replace(".", "_") + "_";
    QString configNameStr = configName.toLower().replace(".", "_") + "_";
    QString prefix = headerInfo.fileName();
    prefix.chop(2);

    QByteArray compressed = params->getCompressedParamsXml();

    outHeader << "// This file is autogenerated by VESC Tool\n\n";

    outHeader << "#ifndef " + headerNameStr + "\n";
    outHeader << "#define " + headerNameStr + "\n\n";

    outHeader << "#include \"datatypes.h\"\n";
    outHeader << "#include <stdint.h>\n";
    outHeader << "#include <stdbool.h>\n\n";

    outHeader << "// Constants\n";
    outHeader << "#define DATA_" << configNameStr.toUpper() << "_SIZE\t\t" << compressed.size() << "\n\n";

    outHeader << "// Variables\n";
    outHeader << "extern const uint8_t data_" << configNameStr << "[];\n\n";

    outHeader << "// " + headerNameStr + "\n";
    outHeader << "#endif\n";

    outSource << "// This file is autogenerated by VESC Tool\n\n";
    outSource << "#include \"" << headerInfo.fileName() << "\"\n\n";
    outSource << "__attribute__((used)) const uint8_t data_" << configNameStr << "[" << compressed.size() << "] = {\n\t";

    int posCnt = 0;
    for (auto b: compressed) {
        if (posCnt >= 16) {
            posCnt = 0;
            outSource << "\n\t";
        }

        outSource << QString("0x%1, ").arg(quint8(b), 2, 16, QLatin1Char('0'));
        posCnt++;
    }

    outSource << "\n};\n";

    outHeader.flush();
    outSource.flush();
    headerFile.close();
    sourceFile.close();

    return true;
}

uint32_t Utility::crc32c(uint8_t *data, uint32_t len)
{
    uint32_t crc = 0xFFFFFFFF;

    for (uint32_t i = 0; i < len;i++) {
        uint32_t byte = data[i];
        crc = crc ^ byte;

        for (int j = 7;j >= 0;j--) {
            uint32_t mask = -(crc & 1);
            crc = (crc >> 1) ^ (0x82F63B78 & mask);
        }
    }

    return ~crc;
}

bool Utility::getFwVersionBlocking(VescInterface *vesc, FW_RX_PARAMS *params, int timeout)
{
    bool res = false;

    auto conn = connect(vesc->commands(), &Commands::fwVersionReceived,
            [&](FW_RX_PARAMS paramsRx) {
        if (params) {
            *params = paramsRx;
        }
        res = true;
    });

    disconnect(vesc->commands(), SIGNAL(fwVersionReceived(FW_RX_PARAMS)),
               vesc, SLOT(fwVersionReceived(FW_RX_PARAMS)));

    vesc->commands()->getFwVersion();
    waitSignal(vesc->commands(), SIGNAL(fwVersionReceived(FW_RX_PARAMS)), timeout);

    disconnect(conn);

    connect(vesc->commands(), SIGNAL(fwVersionReceived(FW_RX_PARAMS)),
            vesc, SLOT(fwVersionReceived(FW_RX_PARAMS)));

    return res;
}

bool Utility::getFwVersionBlockingCan(VescInterface *vesc, FW_RX_PARAMS *params, int canId, int timeout)
{
    vesc->canTmpOverride(canId >= 0, canId);
    bool res = getFwVersionBlocking(vesc, params, timeout);
    vesc->canTmpOverrideEnd();
    return res;
}

bool Utility::isConnectedToHwVesc(VescInterface *vesc)
{
    FW_RX_PARAMS paramsRx;
    getFwVersionBlocking(vesc, &paramsRx);
    return paramsRx.hwType == HW_TYPE_VESC;
}

FW_RX_PARAMS Utility::getFwVersionBlocking(VescInterface *vesc)
{
    FW_RX_PARAMS params;
    getFwVersionBlocking(vesc, &params);
    return params;
}

FW_RX_PARAMS Utility::getFwVersionBlockingCan(VescInterface *vesc, int canId)
{
    FW_RX_PARAMS params;
    getFwVersionBlockingCan(vesc, &params, canId);
    return params;
}

bool Utility::pingConnectedDevice(VescInterface *vesc, int timeout)
{
    FW_RX_PARAMS params;
    return getFwVersionBlocking(vesc, &params, timeout);
}

MC_VALUES Utility::getMcValuesBlocking(VescInterface *vesc)
{
    MC_VALUES res;

    auto conn = connect(vesc->commands(), &Commands::valuesReceived,
                        [&](MC_VALUES val, unsigned int mask) {
            (void)mask;
            res = val;
    });

    vesc->commands()->getValues();
    waitSignal(vesc->commands(), SIGNAL(valuesReceived(MC_VALUES, unsigned int)), 4000);

    disconnect(conn);

    return res;
}

bool Utility::checkFwCompatibility(VescInterface *vesc, bool tryLoadConfig)
{
    bool res = false;

    FW_RX_PARAMS params;
    if (getFwVersionBlocking(vesc, &params)) {
        if (params.hwType == HW_TYPE_VESC) {
            res = vesc->getSupportedFirmwarePairs().contains(qMakePair(params.major, params.minor));

            if (!res && tryLoadConfig) {
                res = configLoad(vesc, params.major, params.minor);
            }
        } else {
            res = true;
        }
    }

    return res;
}

QVariantList Utility::getNetworkAddresses()
{
    QVariantList res;

    for(QHostAddress a: QNetworkInterface::allAddresses()) {
        if(!a.isLoopback()) {
            if (a.protocol() == QAbstractSocket::IPv4Protocol) {
                res << a.toString();
            }
        }
    }

    return res;
}

void Utility::startGnssForegroundService()
{
#ifdef Q_OS_ANDROID
    QJniObject::callStaticMethod<void>("com/vedder/vesc/Utils",
                                       "startVForegroundService",
                                       "(Landroid/content/Context;)V",
                                       QNativeInterface::QAndroidApplication::context().object());
#endif
}

void Utility::stopGnssForegroundService()
{
#ifdef Q_OS_ANDROID
    QJniObject::callStaticMethod<void>("com/vedder/vesc/Utils",
                                       "stopVForegroundService",
                                       "(Landroid/content/Context;)V",
                                       QNativeInterface::QAndroidApplication::context().object());
#endif
}

bool Utility::isForegroundServiceRunning()
{
#ifdef Q_OS_ANDROID
    jboolean running = QJniObject::callStaticMethod<jboolean>(
        "com/vedder/vesc/Utils",
        "isVForegroundServiceRunning",
        "()Z"
    );
    return (running == JNI_TRUE);
#else
    return false;
#endif
}

bool Utility::isBleScanEnabled()
{
#ifdef Q_OS_ANDROID
    return QJniObject::callStaticMethod<jboolean>("com/vedder/vesc/Utils",
                                                  "checkLocationEnabled",
                                                  "(Landroid/content/Context;)Z",
                                                  QNativeInterface::QAndroidApplication::context().object());
#else
    return true;
#endif
}

QString Utility::strCrc32(QString str)
{
    uint32_t crc = 0xFFFFFFFF;
    auto data = str.toLocal8Bit();

    for (auto b: data) {
        uint32_t byte = quint8(b);
        crc = crc ^ byte;

        for (int j = 7;j >= 0;j--) {
            uint32_t mask = -(crc & 1);
            crc = (crc >> 1) ^ (0x82F63B78 & mask);
        }
    }

    crc = ~crc;

    return QString::number(crc);
}

QString Utility::makeDir(QString path, bool create)
{
    // A relative path is from the folder the tool was started in. That can be one that cannot
    // be written, such as / when it is opened from Finder, then it goes in Documents/VESC Tool.
    // An Android content:// folder is not relative, even if Qt says so. Without create it only gives
    // the folder, for listing what is in it.
    QDir dir(path);
    if (dir.exists() || (create && dir.mkpath(".")) || !dir.isRelative() || path.contains("://")) {
        return path;
    }

    path = QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) +
                           "/VESC Tool/" + path);
    if (create) {
        QDir().mkpath(path);
    }
    return path;
}

QString Utility::readInternalImuType(VescInterface *vesc)
{
    bool fwNew = vesc->getLastFwRxParams().major > 7;

    QString res = "Timeout";
    QEventLoop loop;
    // The firmware echoes the command before the answer
    auto conn = connect(vesc->commands(), &Commands::printReceived, [&](QString str) {
        if (fwNew) {
            if (str.contains("Model", Qt::CaseInsensitive)) {
                res = str.split(":").last().replace(" ", "");
                loop.quit();
            }
        } else {
            if (!str.startsWith("-> ")) {
                res = str;
                loop.quit();
            }
        }
    });

    QTimer::singleShot(2000, &loop, &QEventLoop::quit);
    vesc->commands()->sendTerminalCmdSync(fwNew ? "imu_status" : "imu_type_internal");
    if (res == "Timeout") {
        loop.exec();
    }

    disconnect(conn);

    return res;
}

void Utility::llhToXyz(double lat, double lon, double height, double *x, double *y, double *z)
{
    double sinp = sin(lat * M_PI / 180.0);
    double cosp = cos(lat * M_PI / 180.0);
    double sinl = sin(lon * M_PI / 180.0);
    double cosl = cos(lon * M_PI / 180.0);
    double e2 = FE_WGS84 * (2.0 - FE_WGS84);
    double v = RE_WGS84 / sqrt(1.0 - e2 * sinp * sinp);

    *x = (v + height) * cosp * cosl;
    *y = (v + height) * cosp * sinl;
    *z = (v * (1.0 - e2) + height) * sinp;
}

void Utility::xyzToLlh(double x, double y, double z, double *lat, double *lon, double *height)
{
    double e2 = FE_WGS84 * (2.0 - FE_WGS84);
    double r2 = x * x + y * y;
    double za = z;
    double zk = 0.0;
    double sinp = 0.0;
    double v = RE_WGS84;

    while (fabs(za - zk) >= 1E-4) {
        zk = za;
        sinp = za / sqrt(r2 + za * za);
        v = RE_WGS84 / sqrt(1.0 - e2 * sinp * sinp);
        za = z + v * e2 * sinp;
    }

    *lat = (r2 > 1E-12 ? atan(za / sqrt(r2)) : (z > 0.0 ? M_PI / 2.0 : -M_PI / 2.0)) * 180.0 / M_PI;
    *lon = (r2 > 1E-12 ? atan2(y, x) : 0.0) * 180.0 / M_PI;
    *height = sqrt(r2 + za * za) - v;
}

void Utility::createEnuMatrix(double lat, double lon, double *enuMat)
{
    double so = sin(lon * M_PI / 180.0);
    double co = cos(lon * M_PI / 180.0);
    double sa = sin(lat * M_PI / 180.0);
    double ca = cos(lat * M_PI / 180.0);

    // ENU
    enuMat[0] = -so;
    enuMat[1] = co;
    enuMat[2] = 0.0;

    enuMat[3] = -sa * co;
    enuMat[4] = -sa * so;
    enuMat[5] = ca;

    enuMat[6] = ca * co;
    enuMat[7] = ca * so;
    enuMat[8] = sa;
}

void Utility::llhToEnu(const double *iLlh, const double *llh, double *xyz)
{
    double ix, iy, iz;
    llhToXyz(iLlh[0], iLlh[1], iLlh[2], &ix, &iy, &iz);

    double x, y, z;
    llhToXyz(llh[0], llh[1], llh[2], &x, &y, &z);

    double enuMat[9];
    createEnuMatrix(iLlh[0], iLlh[1], enuMat);

    double dx = x - ix;
    double dy = y - iy;
    double dz = z - iz;

    xyz[0] = enuMat[0] * dx + enuMat[1] * dy + enuMat[2] * dz;
    xyz[1] = enuMat[3] * dx + enuMat[4] * dy + enuMat[5] * dz;
    xyz[2] = enuMat[6] * dx + enuMat[7] * dy + enuMat[8] * dz;
}

void Utility::enuToLlh(const double *iLlh, const double *xyz, double *llh)
{
    double ix, iy, iz;
    llhToXyz(iLlh[0], iLlh[1], iLlh[2], &ix, &iy, &iz);

    double enuMat[9];
    createEnuMatrix(iLlh[0], iLlh[1], enuMat);

    double x = enuMat[0] * xyz[0] + enuMat[3] * xyz[1] + enuMat[6] * xyz[2] + ix;
    double y = enuMat[1] * xyz[0] + enuMat[4] * xyz[1] + enuMat[7] * xyz[2] + iy;
    double z = enuMat[2] * xyz[0] + enuMat[5] * xyz[1] + enuMat[8] * xyz[2] + iz;

    xyzToLlh(x, y, z, &llh[0], &llh[1], &llh[2]);
}

double Utility::distLlhToLlh(double lat, double lon, double height,
                            double lat2, double lon2, double height2)
{
    double x, y, z, x2, y2, z2;
    llhToXyz(lat, lon, height, &x, &y, &z);
    llhToXyz(lat2, lon2, height2, &x2, &y2, &z2);
    return sqrt(SQ(x - x2) + SQ(y - y2) + SQ(z - z2));
}

/**
 * Whether the firmware can short the phases on the faults selected in m_fault_short_phases. It only
 * does when twice the short-circuit current lambda / Ld, about the peak when the short starts, plus the
 * current at the fault is below the absolute maximum current. willShort is set when that holds up to the
 * motor current limits. Returns an empty string for firmware without the option.
 */
QString Utility::faultShortInfo(ConfigParams *mcConf, bool *willShort)
{
    *willShort = false;

    if (!mcConf->hasParam("m_fault_short_phases")) {
        return "";
    }

    const double ld = mcConf->getParamDouble("foc_motor_l") - 0.5 * mcConf->getParamDouble("foc_motor_ld_lq_diff");
    const double lambda = mcConf->getParamDouble("foc_motor_flux_linkage");
    const double absMax = mcConf->getParamDouble("l_abs_current_max");
    const double vMax = mcConf->getParamDouble("l_max_vin");

    if (ld <= 0.0 || lambda <= 0.0) {
        return QObject::tr("The motor inductance and flux linkage are not set, so the phases are not shorted on faults.");
    }

    const double iShort = lambda / ld;
    // The current at the fault adds to the peak, and it can be up to the motor current limits
    const double iMotor = qMax(fabs(mcConf->getParamDouble("l_current_max")), fabs(mcConf->getParamDouble("l_current_min")));
    const double iFaultMax = absMax - 2.0 * iShort;
    *willShort = iFaultMax >= iMotor;

    QString res = QObject::tr("Short-circuit current: %1 A, with a peak of up to %2 A when the short starts, plus the "
                              "current at the fault. ").arg(iShort, 0, 'f', 0).arg(2.0 * iShort, 0, 'f', 0);

    if (*willShort) {
        res += QObject::tr("With the motor current limits of up to %1 A that stays below the absolute maximum current "
                           "of %2 A, so the phases are shorted on the selected faults. ").
                arg(iMotor, 0, 'f', 0).arg(absMax, 0, 'f', 0);
    } else if (iFaultMax > 0.0) {
        res += QObject::tr("The phases are only shorted when the current at the fault is below %1 A, the absolute "
                           "maximum current of %2 A minus the peak, and switched off otherwise, e.g. when braking "
                           "hard. An absolute maximum current of %3 A covers the motor current limits, which only "
                           "makes sense if the hardware can take that current. ").
                arg(iFaultMax, 0, 'f', 0).arg(absMax, 0, 'f', 0).arg(2.0 * iShort + iMotor, 0, 'f', 0);
    } else {
        res += QObject::tr("The peak alone is above the absolute maximum current of %1 A, so the phases are switched "
                           "off instead. The absolute maximum current has to be at least %2 A to cover the motor "
                           "current limits, which only makes sense if the hardware can take that current. ").
                arg(absMax, 0, 'f', 0).arg(2.0 * iShort + iMotor, 0, 'f', 0);
    }

    res += QObject::tr("Switched off phases charge the input above %1 ERPM at the maximum input voltage of %2 V.").
            arg(vMax / (sqrt(3.0) * lambda) * 60.0 / (2.0 * M_PI), 0, 'f', 0).arg(vMax, 0, 'f', 1);

    return res;
}

/**
 * Motor Calculator results for desktop and mobile, as sections with a title, rows of name and value and a
 * note. Empty when the motor parameters are not set.
 */
QVariantList Utility::motorCalc(ConfigParams *mcConf, double vIn)
{
    const double r = mcConf->getParamDouble("foc_motor_r");
    const double ld = mcConf->getParamDouble("foc_motor_l") - 0.5 * mcConf->getParamDouble("foc_motor_ld_lq_diff");
    const double lq = mcConf->getParamDouble("foc_motor_l") + 0.5 * mcConf->getParamDouble("foc_motor_ld_lq_diff");
    const double lambda = mcConf->getParamDouble("foc_motor_flux_linkage");
    const int poles = mcConf->getParamInt("si_motor_poles");
    const double pp = poles / 2.0;
    const double iMax = mcConf->getParamDouble("l_current_max");
    const double absMax = mcConf->getParamDouble("l_abs_current_max");

    if (r <= 0.0 || ld <= 0.0 || lambda <= 0.0 || pp <= 0.0) {
        return {};
    }

    auto num = [](double val, int dec) {
        return QLocale().toString(val, 'f', dec);
    };
    auto section = [](QString title, QVariantList rows, QString note) {
        return QVariantMap {{"title", title}, {"rows", rows}, {"note", note}};
    };

    const double kt = 1.5 * pp * lambda;
    // MTPA as in the firmware, the d axis current that gives the most torque for the current magnitude
    const double lDiff = lq - ld;
    const double idMtpa = fabs(lDiff) > 1e-12 ?
                (lambda - sqrt(lambda * lambda + 8.0 * lDiff * lDiff * iMax * iMax)) / (4.0 * lDiff) : 0.0;
    const double iqMtpa = sqrt(qMax(0.0, iMax * iMax - idMtpa * idMtpa));
    // Where the line back-EMF peak reaches the input voltage, at the limit of linear modulation
    const double erpmBase = vIn / (sqrt(3.0) * lambda) * 60.0 / (2.0 * M_PI);
    const double iSc = lambda / ld;

    QVariantList res;
    res.append(section(tr("Motor"), {
                           QStringList {tr("Ld / Lq"), tr("%1 / %2 µH (saliency %3)").
                                        arg(num(ld * 1e6, 2), num(lq * 1e6, 2), num(lq / ld, 2))},
                           QStringList {tr("Electrical time constant d / q"), tr("%1 / %2 ms").
                                        arg(num(ld / r * 1e3, 2), num(lq / r * 1e3, 2))},
                           // As in Motor Comparison
                           QStringList {tr("Equivalent BLDC KV"), tr("%1 RPM/V").
                                        arg(num((60.0 * 0.95) / (lambda * 1.5 * 2.0 * M_PI * pp), 1))},
                           QStringList {tr("Torque constant"), tr("%1 Nm/A").arg(num(kt, 4))},
                           QStringList {tr("Torque at motor current max, id = 0"), tr("%1 Nm at %2 A").
                                        arg(num(kt * iMax, 2), num(iMax, 1))},
                           QStringList {tr("Torque at motor current max, MTPA"), tr("%1 Nm with id %2 A, iq %3 A").
                                        arg(num(1.5 * pp * (lambda * iqMtpa - lDiff * idMtpa * iqMtpa), 2),
                                            num(idMtpa, 1), num(iqMtpa, 1))},
                           QStringList {tr("Copper loss at motor current max"), tr("%1 W").
                                        arg(num(1.5 * r * iMax * iMax, 0))}},
                       tr("The torque constant and the torque at id = 0 are only the magnet torque. MTPA adds "
                          "the reluctance torque. Speeds use %1 motor poles.").arg(poles)));

    res.append(section(tr("Speed"), {
                           QStringList {tr("Back-EMF reaches input voltage"), tr("%1 ERPM, %2 RPM").
                                        arg(num(erpmBase, 0), num(erpmBase / pp, 0))}},
                       tr("The no-load speed without field weakening. Above it, switched off phases rectify "
                          "into the input, which brakes the motor and charges the input.")));

    bool willShort = false;
    QString fault;
    if (faultShortInfo(mcConf, &willShort).isEmpty()) {
        fault = tr("Not supported by the firmware");
    } else if (absMax > 2.0 * iSc) {
        fault = tr("Up to %1 A at the fault, the abs max current minus the peak").arg(num(absMax - 2.0 * iSc, 0));
    } else {
        fault = tr("Not possible, needs abs max current above %1 A (now %2 A)").arg(num(2.0 * iSc, 0), num(absMax, 0));
    }

    res.append(section(tr("Short Circuit"), {
                           QStringList {tr("Short-circuit current (λ / Ld)"), tr("%1 A").arg(num(iSc, 1))},
                           QStringList {tr("Peak when the short starts"), tr("up to %1 A").arg(num(2.0 * iSc, 1))},
                           QStringList {tr("Field weakening"), iSc < iMax ?
                                        tr("Constant power to any speed, ideally") : tr("Limited speed range")},
                           QStringList {tr("Short Phases on Fault"), fault}},
                       tr("Field weakening can reach any speed when the short-circuit current is below the motor "
                          "current max. Shorting the phases on faults needs the abs max current to cover the "
                          "peak and the current at the fault.")));

    return res;
}

// The folder with the configurations of each firmware version. The versions that are not built in come from the file with
// the configurations of all firmwares, see VescInterface::downloadConfigs.
static QMap<QPair<int, int>, QString> configDirs()
{
    QMap<QPair<int, int>, QString> res;
    // Those that are built in replace the others
    for (const auto &root: {VescInterface::configsPath(""), QString("://res/config/")}) {
        const auto dirs = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const auto &fi: dirs) {
            const auto names = fi.fileName().split("_o_");
            for (const auto &name: names) {
                const auto parts = name.split(".");
                if (parts.size() == 2) {
                    res.insert({parts.at(0).toInt(), parts.at(1).toInt()}, fi.absoluteFilePath());
                }
            }
        }
    }
    return res;
}

bool Utility::configCheckCompatibility(int fwMajor, int fwMinor)
{
    return configDirs().contains({fwMajor, fwMinor});
}

/**
 * The configuration directory of a firmware version. Empty when there is none.
 */
QString Utility::configDir(int fwMajor, int fwMinor)
{
    return configDirs().value({fwMajor, fwMinor});
}

bool Utility::configLoad(VescInterface *vesc, int fwMajor, int fwMinor)
{
    QString dir = configDir(fwMajor, fwMinor);
    if (dir.isEmpty()) {
        return false;
    }

    QFileInfo fMc(dir + "/parameters_mcconf.xml");
    QFileInfo fApp(dir + "/parameters_appconf.xml");
    QFileInfo fInfo(dir + "/info.xml");

    if (fMc.exists() && fApp.exists() && fInfo.exists()) {
        vesc->mcConfig()->loadParamsXml(fMc.absoluteFilePath());
        vesc->appConfig()->loadParamsXml(fApp.absoluteFilePath());
        vesc->infoConfig()->loadParamsXml(fInfo.absoluteFilePath());
        vesc->emitConfigurationChanged();
        return true;
    } else {
        qWarning() << "Configurations not found in firmware directory" << dir;
        return false;
    }
}

QPair<int, int> Utility::configLatestSupported()
{
    QStringList fwStr = QString::number(VT_VERSION, 'f', 2).split(".");
    QPair<int, int> res = qMakePair(fwStr.first().toInt(), fwStr.at(1).toInt());
    return res;
}

bool Utility::configLoadLatest(VescInterface *vesc)
{
    auto latestSupported = configLatestSupported();

    if (latestSupported.first >= 0) {
        configLoad(vesc, latestSupported.first, latestSupported.second);
        return true;
    } else {
        return false;
    }
}

QVector<QPair<int, int> > Utility::configSupportedFws()
{
    return configDirs().keys();
}

bool Utility::configLoadCompatible(VescInterface *vesc, QString &uuidRx)
{
    bool res = false;

    auto conn = connect(vesc->commands(), &Commands::fwVersionReceived,
            [&res, &uuidRx, vesc](FW_RX_PARAMS params) {
        if (vesc->getSupportedFirmwarePairs().contains(qMakePair(params.major, params.minor))) {
            res = true;
        } else {
            res = configLoad(vesc, params.major, params.minor);
        }

        QString uuidStr = uuid2Str(params.uuid, true);
        uuidRx = uuidStr.toUpper();
        uuidRx.replace(" ", "");

        if (!res) {
            vesc->emitMessageDialog("Load Config", "Could not load configuration parser.", false, false);
        }
    });

    disconnect(vesc->commands(), SIGNAL(fwVersionReceived(FW_RX_PARAMS)),
               vesc, SLOT(fwVersionReceived(FW_RX_PARAMS)));

    vesc->commands()->getFwVersion();

    if (!waitSignal(vesc->commands(), SIGNAL(fwVersionReceived(FW_RX_PARAMS)), 4000)) {
        vesc->emitMessageDialog("Load Config", "No response when reading firmware version.", false, false);
    }

    disconnect(conn);

    connect(vesc->commands(), SIGNAL(fwVersionReceived(FW_RX_PARAMS)),
            vesc, SLOT(fwVersionReceived(FW_RX_PARAMS)));

    return res;
}

QVector<int> Utility::scanCanVescOnly(VescInterface *vesc)
{
    auto canDevs = vesc->scanCan();
    QVector<int> res;

    for (auto d: canDevs) {
        FW_RX_PARAMS params;
        getFwVersionBlockingCan(vesc, &params, d);
        if (params.hwType == HW_TYPE_VESC) {
            res.append(d);
        }
    }

    return res;
}

bool Utility::calculateSerializedLength(ConfigParams *params, uint32_t &length) {
    QStringList serialOrder = params->getSerializeOrder();

    length = 4; // 4-byte signature always added at the start

    bool ok = true;
    for (int i = 0;i < serialOrder.size();i++) {
        QString name = serialOrder.at(i);

        ConfigParam *p = params->getParam(name);

        if (p) {
            switch (p->type) {
            case CFG_T_BOOL:
            case CFG_T_ENUM:
            case CFG_T_BITFIELD:
                length += 1;
                break;

            case CFG_T_INT:
                switch (p->vTx) {
                case VESC_TX_UINT8:
                case VESC_TX_INT8:
                    length += 1;
                    break;

                case VESC_TX_UINT16:
                case VESC_TX_INT16:
                    length += 2;
                    break;

                case VESC_TX_UINT32:
                case VESC_TX_INT32:
                    length += 4;
                    break;

                default:
                    qWarning() << "Serialization type not supported";
                    ok = false;
                    break;
                }
                break;

            case CFG_T_DOUBLE:
                switch (p->vTx) {
                case VESC_TX_DOUBLE16:
                    length += 2;
                    break;

                case VESC_TX_DOUBLE32:
                case VESC_TX_DOUBLE32_AUTO:
                    length += 4;
                    break;

                default:
                    qWarning() << "Serialization type not supported";
                    ok = false;
                    break;
                }
                break;

            case CFG_T_QSTRING:
                if (p->maxLen == 0) {
                    qWarning() << "Serializing unlimited (max length 0) strings not supported";
                    ok = false;
                    break;
                }

                length += p->maxLen + 1;
                break;

            default:
                qWarning() << name << ": type not supported.";
                ok = false;
                break;
            }
        } else {
            qWarning() << name << "not found.";
            ok = false;
        }
    }

    return ok;
}

bool Utility::serialFunc(ConfigParams *params, QTextStream &s) {
    QStringList serialOrder = params->getSerializeOrder();

    bool ok = true;
    for (int i = 0;i < serialOrder.size();i++) {
        QString name = serialOrder.at(i);

        ConfigParam *p = params->getParam(name);

        int last__ = name.lastIndexOf("__");
        if (last__ > 0) {
            QString end = name.mid(last__ + 2);
            bool ok;
            int endNum = end.toInt(&ok);
            if (ok) {
                name = name.left(last__) + QString("[%1]").arg(endNum);
            }
        }

        if (p) {
            switch (p->type) {
            case CFG_T_BOOL:
            case CFG_T_ENUM:
            case CFG_T_BITFIELD:
                s << "\t" << "buffer[ind++] = conf->" << name << ";\n";
                break;

            case CFG_T_INT:
                switch (p->vTx) {
                case VESC_TX_UINT8:
                case VESC_TX_INT8:
                    s << "\t" << "buffer[ind++] = (uint8_t)conf->" << name << ";\n";
                    break;

                case VESC_TX_UINT16:
                    s << "\t" << "buffer_append_uint16(buffer, conf->" << name << ", &ind);\n";
                    break;

                case VESC_TX_INT16:
                    s << "\t" << "buffer_append_int16(buffer, conf->" << name << ", &ind);\n";
                    break;

                case VESC_TX_UINT32:
                    s << "\t" << "buffer_append_uint32(buffer, conf->" << name << ", &ind);\n";
                    break;

                case VESC_TX_INT32:
                    s << "\t" << "buffer_append_int32(buffer, conf->" << name << ", &ind);\n";
                    break;

                default:
                    qWarning() << "Serialization type not supported";
                    ok = false;
                    break;
                }
                break;

            case CFG_T_DOUBLE:
                switch (p->vTx) {
                case VESC_TX_DOUBLE16:
                    s << "\t" << "buffer_append_float16(buffer, conf->" << name << ", " << p->vTxDoubleScale << ", &ind);\n";
                    break;

                case VESC_TX_DOUBLE32:
                    s << "\t" << "buffer_append_float32(buffer, conf->" << name << ", " << p->vTxDoubleScale << ", &ind);\n";
                    break;

                case VESC_TX_DOUBLE32_AUTO:
                    s << "\t" << "buffer_append_float32_auto(buffer, conf->" << name << ", &ind);\n";
                    break;

                default:
                    qWarning() << "Serialization type not supported";
                    ok = false;
                    break;
                }
                break;

            case CFG_T_QSTRING:
                s << "\t" << "strcpy((char*)buffer + ind, conf->" << name << ");\n";
                s << "\t" << "ind += strlen(conf->" << name << ") + 1;\n";
                break;

            default:
                qWarning() << name << ": type not supported.";
                ok = false;
                break;
            }
        } else {
            qWarning() << name << "not found.";
            ok = false;
        }
    }

    return ok;
}

bool Utility::deserialFunc(ConfigParams *params, QTextStream &s) {
    QStringList serialOrder = params->getSerializeOrder();

    bool ok = true;
    for (int i = 0;i < serialOrder.size();i++) {
        QString name = serialOrder.at(i);

        ConfigParam *p = params->getParam(name);

        int last__ = name.lastIndexOf("__");
        if (last__ > 0) {
            QString end = name.mid(last__ + 2);
            bool ok;
            int endNum = end.toInt(&ok);
            if (ok) {
                name = name.left(last__) + QString("[%1]").arg(endNum);
            }
        }

        if (p) {
            switch (p->type) {
            case CFG_T_BOOL:
            case CFG_T_ENUM:
            case CFG_T_BITFIELD:
                s << "\tconf->" << name << " = buffer[ind++];\n";
                break;

            case CFG_T_INT:
                switch (p->vTx) {
                case VESC_TX_UINT8:
                    s << "\tconf->" << name << " = buffer[ind++];\n";
                    break;

                case VESC_TX_INT8:
                    s << "\tconf->" << name << " = (int8_t)buffer[ind++];\n";
                    break;

                case VESC_TX_UINT16:
                    s << "\tconf->" << name << " = buffer_get_uint16(buffer, &ind);\n";
                    break;

                case VESC_TX_INT16:
                    s << "\tconf->" << name << " = buffer_get_int16(buffer, &ind);\n";
                    break;

                case VESC_TX_UINT32:
                    s << "\tconf->" << name << " = buffer_get_uint32(buffer, &ind);\n";
                    break;

                case VESC_TX_INT32:
                    s << "\tconf->" << name << " = buffer_get_int32(buffer, &ind);\n";
                    break;

                default:
                    qWarning() << "Serialization type not supported";
                    ok = false;
                    break;
                }
                break;
                break;

            case CFG_T_DOUBLE:
                switch (p->vTx) {
                case VESC_TX_DOUBLE16:
                    s << "\tconf->" << name << " = buffer_get_float16(buffer, " << p->vTxDoubleScale << ", &ind);\n";
                    break;

                case VESC_TX_DOUBLE32:
                    s << "\tconf->" << name << " = buffer_get_float32(buffer, " << p->vTxDoubleScale << ", &ind);\n";
                    break;

                case VESC_TX_DOUBLE32_AUTO:
                    s << "\tconf->" << name << " = buffer_get_float32_auto(buffer, &ind);\n";
                    break;

                default:
                    qWarning() << "Serialization type not supported";
                    ok = false;
                    break;
                }
                break;

            case CFG_T_QSTRING:
                s << "\t" << "strcpy(conf->" << name << ", (char*)buffer + ind);\n";
                s << "\t" << "ind += strlen(conf->" << name << ") + 1;\n";
                break;

            default:
                qWarning() << name << ": type not supported.";
                ok = false;
                break;
            }
        } else {
            qWarning() << name << "not found.";
            ok = false;
        }
    }

    return ok;
}

bool Utility::defaultFunc(ConfigParams *params, QTextStream &s) {
    QStringList serialOrder = params->getSerializeOrder();

    bool ok = true;
    for (int i = 0;i < serialOrder.size();i++) {
        QString name = serialOrder.at(i);

        ConfigParam *p = params->getParam(name);

        int last__ = name.lastIndexOf("__");
        if (last__ > 0) {
            QString end = name.mid(last__ + 2);
            bool ok;
            int endNum = end.toInt(&ok);
            if (ok) {
                name = name.left(last__) + QString("[%1]").arg(endNum);
            }
        }

        if (p) {
            QString def = p->cDefine;

            if (p->type == CFG_T_QSTRING) {
                s << "\t" << "strcpy(conf->" << name << ", " << def << ");\n";
            } else {
                // Kind of a hack...
                if (name == "controller_id") {
                    def = "HW_DEFAULT_ID";
                }
                s << "\tconf->" << name << " = " << def << ";\n";
            }
        } else {
            qWarning() << name << "not found.";
            ok = false;
        }
    }

    return ok;
}

void Utility::setAppQColor(QString colorName, QColor color)
{
    if(mAppColors.contains(colorName)) {
        mAppColors[colorName] = color;
    } else {
        mAppColors.insert(colorName , color);
    }
}

QColor Utility::getAppQColor(QString colorName)
{
    if(mAppColors.contains(colorName)) {
        return mAppColors[colorName];
    } else {
        qDebug() << colorName <<" not found in standard colors";
        return Qt::red;
    }
}

QString Utility::getAppHexColor(QString colorName)
{
    QColor c = getAppQColor(colorName);
    return c.name(c.alpha() < 255 ? QColor::HexArgb : QColor::HexRgb);
}

void Utility::setPlotColors(QCustomPlot* plot)
{
    QColor text = getAppQColor("mutedText");
    QPen axisPen(getAppQColor("lineStrong"));
    QPen gridPen(getAppQColor("lineStrong"), 1, Qt::DotLine);

    plot->setBackground(QBrush(getAppQColor("plotBackground")));

    for (QCPAxis *axis: {plot->xAxis, plot->yAxis, plot->xAxis2, plot->yAxis2}) {
        axis->setLabelColor(text);
        axis->setTickLabelColor(text);
        axis->setBasePen(axisPen);
        axis->setTickPen(axisPen);
        axis->setSubTickPen(axisPen);
        axis->grid()->setPen(gridPen);
        axis->grid()->setZeroLinePen(axisPen);
    }

    plot->legend->setBrush(getAppQColor("cardBackground"));
    plot->legend->setTextColor(getAppQColor("lightText"));
    plot->legend->setBorderPen(QPen(getAppQColor("lineStrong")));

    if (!plot->findChild<QObject*>("endDots", Qt::FindDirectChildrenOnly)) {
        new EndDots(plot);
        // A low plot has fewer numbers on its vertical axes, so that they do not run into each other. Its height is
        // known once it is laid out, so it is drawn once more when the number changes.
        QObject::connect(plot, &QCustomPlot::afterReplot, plot, [plot]() {
            int count = qBound(2, (plot->axisRect()->height() + 15) / 35, 5);
            if (plot->yAxis->ticker()->tickCount() != count) {
                plot->yAxis->ticker()->setTickCount(count);
                plot->yAxis2->ticker()->setTickCount(count);
                plot->replot(QCustomPlot::rpQueuedReplot);
            }
        });

        // A right click offers to copy or save what the plot shows, and to fit it to its data
        plot->setContextMenuPolicy(Qt::CustomContextMenu);
        QObject::connect(plot, &QWidget::customContextMenuRequested, plot, [plot](const QPoint &pos) {
            QMenu menu(plot);
            menu.addAction(tr("Copy Image"), plot, [plot]() {
                QApplication::clipboard()->setPixmap(plot->toPixmap());
            });
            menu.addAction(tr("Copy Data"), plot, [plot]() {
                QApplication::clipboard()->setText(plotCsv(plot));
            })->setEnabled(plot->graphCount() > 0);
            menu.addAction(tr("Save Image..."), plot, [plot]() {
                QString filter;
                QString fileName = QFileDialog::getSaveFileName(plot, tr("Save Image"), "", tr("PNG Files (*.png);;PDF Files (*.pdf)"), &filter);
                if (filter.contains("*.pdf") && !fileName.isEmpty() &&
                        !fileName.endsWith(".pdf", Qt::CaseInsensitive) && !fileName.endsWith(".png", Qt::CaseInsensitive)) {
                    fileName.append(".pdf");
                }
                if (fileName.endsWith(".pdf", Qt::CaseInsensitive)) {
                    plot->savePdf(fileName);
                } else if (!fileName.isEmpty()) {
                    plot->savePng(fileName.endsWith(".png", Qt::CaseInsensitive) ? fileName : fileName + ".png", 0, 0, 2.0);
                }
            });
            menu.addSeparator();
            menu.addAction(tr("Fit to Data"), plot, [plot]() {
                plot->rescaleAxes(true);
                plot->replot();
            });
            menu.exec(plot->mapToGlobal(pos));
        });
    }
}

// The traces a plot shows, in the range it shows, as lines of comma separated values under a line of names
QString Utility::plotCsv(QCustomPlot *plot)
{
    QList<QCPGraph*> graphs;
    QStringList names = {plot->xAxis->label().isEmpty() ? "x" : plot->xAxis->label()};
    for (int i = 0;i < plot->graphCount();i++) {
        if (plot->graph(i)->visible() && !plot->graph(i)->data()->isEmpty()) {
            graphs.append(plot->graph(i));
            names.append(plot->graph(i)->name().split("   ").first());
        }
    }

    QString csv = names.join(",") + "\n";
    if (!graphs.isEmpty()) {
        QCPRange range = plot->xAxis->range();
        for (auto it = graphs.first()->data()->findBegin(range.lower, false);it != graphs.first()->data()->constEnd() && it->key <= range.upper;it++) {
            csv += QString::number(it->key, 'g', 10);
            for (QCPGraph *graph: graphs) {
                auto point = graph->data()->findBegin(it->key, false);
                csv += "," + (point != graph->data()->constEnd() && point->key == it->key ? QString::number(point->value, 'g', 10) : QString());
            }
            csv += "\n";
        }
    }
    return csv;
}

// Puts the legend of a plot in a row above it, packed to the left, with as many columns as fit beside the width
// that reserved gives. The legend never keeps the plot from getting narrower.
void Utility::setPlotLegendRow(QCustomPlot *plot, std::function<int()> reserved)
{
    QCPLegend *legend = plot->legend;
    legend->setFont(plot->font());
    legend->setFillOrder(QCPLayoutGrid::foColumnsFirst);
    legend->setColumnSpacing(18);
    legend->setBrush(Qt::NoBrush);
    legend->setBorderPen(Qt::NoPen);
    QCPLayoutGrid *legendRow = new QCPLayoutGrid;
    plot->plotLayout()->insertRow(0);
    plot->plotLayout()->addElement(0, 0, legendRow);
    plot->plotLayout()->setRowStretchFactor(0, 0.001);
    legendRow->addElement(0, 0, legend);
    legendRow->addElement(0, 1, new QCPLayoutElement(plot));
    legendRow->setColumnStretchFactor(0, 0.001);
    legendRow->setMinimumSize(1, 0);

    // The plot adds plain entries with its traces, which are swapped for the ones above
    QObject::connect(plot, &QCustomPlot::beforeReplot, legend, [plot, legend, reserved]() {
        for (int i = 0;i < legend->elementCount();i++) {
            QCPPlottableLegendItem *item = qobject_cast<QCPPlottableLegendItem*>(legend->elementAt(i));
            if (item && !dynamic_cast<LegendEntry*>(item)) {
                int row, column;
                legend->indexToRowCol(i, row, column);
                QCPAbstractPlottable *plottable = item->plottable();
                legend->take(item);
                delete item;
                legend->addElement(row, column, new LegendEntry(legend, plottable));
            }
        }
        // A plot that was never shown has no width yet
        if (plot->isVisibleTo(plot->window())) {
            fitPlotLegend(plot, reserved ? reserved() : 0);
        }
    });
    legend->setVisible(true);
}

// Name of a trace with its latest value, for the legend
QString Utility::plotLegendName(QString name, double value, int decimals, QString unit)
{
    return QString("%1   %2%3").arg(name).arg(value, 0, 'f', decimals).arg(unit);
}

// The throttle curve plot of the app pages, with both axes from -1 to 1
void Utility::setupThrottlePlot(QCustomPlot *plot)
{
    setPlotColors(plot);
    plot->addGraph();
    plot->graph()->setName("Throttle Curve");
    plot->graph()->setPen(QPen(getAppQColor("plot_graph1")));
    plot->xAxis->setLabel("Throttle Value");
    plot->yAxis->setLabel("Output Value");
    for (QCPAxis *axis: {plot->xAxis, plot->yAxis}) {
        axis->setRange(-1.0, 1.0);
        axis->setNumberFormat("f");
        axis->setNumberPrecision(1);
    }
}

// The legend of a plot has as many columns as fit beside the width reserved at its right, one row where all fit
void Utility::fitPlotLegend(QCustomPlot *plot, int reserved)
{
    QCPLegend *legend = plot->legend;
    QVector<int> widths;
    for (int i = 0;i < legend->elementCount();i++) {
        if (legend->elementAt(i)) {
            widths.append(legend->elementAt(i)->minimumOuterSizeHint().width());
        }
    }
    std::sort(widths.begin(), widths.end(), std::greater<int>());

    // The widest entries together are at least as wide as that many columns
    int columns = 0, width = reserved + legend->margins().left() + legend->margins().right() - legend->columnSpacing();
    while (columns < widths.size() && (columns == 0 || width + legend->columnSpacing() + widths.at(columns) <= plot->width())) {
        width += legend->columnSpacing() + widths.at(columns++);
    }
    int wrap = columns == widths.size() ? 0 : columns;
    if (legend->wrap() != wrap) {
        legend->setWrap(wrap);
        legend->setFillOrder(QCPLayoutGrid::foColumnsFirst, true);
    }
}

// A press on a trace in the legend hides it, and shows it again. What is hidden is kept by name in hidden, for when
// the traces are made anew.
void Utility::setPlotLegendToggle(QCustomPlot *plot, QSet<QString> *hidden)
{
    auto entryAt = [plot](QPoint pos) {
        for (int i = 0;i < plot->legend->itemCount();i++) {
            QCPPlottableLegendItem *entry = qobject_cast<QCPPlottableLegendItem*>(plot->legend->item(i));
            if (entry && entry->outerRect().contains(pos)) {
                return entry;
            }
        }
        return (QCPPlottableLegendItem*)nullptr;
    };
    QObject::connect(plot, &QCustomPlot::mouseMove, plot, [plot, entryAt](QMouseEvent *event) {
        plot->setCursor(entryAt(event->pos()) ? Qt::PointingHandCursor : Qt::ArrowCursor);
    });
    QObject::connect(plot, &QCustomPlot::mousePress, plot, [plot, hidden, entryAt](QMouseEvent *event) {
        if (QCPPlottableLegendItem *entry = entryAt(event->pos())) {
            QString name = entry->plottable()->name().split("   ").first();
            if (!hidden->remove(name)) {
                hidden->insert(name);
            }
            entry->plottable()->setVisible(!hidden->contains(name));
            plot->rescaleAxes(true);
            plot->replot();
        }
    });
}

// Keeps the plot tools over the top right of the well of the open tab, and the bottom widget under it if given
void Utility::placeOnTabs(QTabWidget *tabs, QWidget *tools, QWidget *bottom)
{
    auto place = [tabs, tools, bottom]() {
        QWidget *tab = tabs->currentWidget();
        if (bottom) {
            tab->layout()->addWidget(bottom);
        }
        QFrame *well = tab->findChild<QFrame*>(QString(), Qt::FindDirectChildrenOnly);
        static_cast<QGridLayout*>(well->layout())->addWidget(tools, 0, 0, Qt::AlignTop | Qt::AlignRight);
        tools->raise();
    };
    QObject::connect(tabs, &QTabWidget::currentChanged, tabs, place);
    place();
}

// Sets a property that the style sheet selects on, for the widget and the widgets in it. A property that is not
// set counts as false or empty.
void Utility::setStyleProperty(QWidget *widget, const char *name, const QVariant &value)
{
    QVariant now = widget ? widget->property(name) : QVariant();
    if (widget && now != value && (now.isValid() || value.toBool())) {
        widget->setProperty(name, value);
        for (QWidget *w: QList<QWidget*>({widget}) + widget->findChildren<QWidget*>()) {
            w->style()->unpolish(w);
            w->style()->polish(w);
        }
    }
}

// The context for the QML of the desktop UI, with its context properties. It is a child of the root
// context, so that multi-file UIs, which are created in the root context (see DeviceUi.js), only see
// what they import, as in the mobile UI.
QQmlContext *Utility::createQmlContext(QQmlEngine *engine, VescInterface *vesc, Utility *utility, QObject *qmlUi)
{
    auto context = new QQmlContext(engine, engine);
    context->setContextProperty("VescIf", vesc);
    context->setContextProperty("Utility", utility);
    if (qmlUi) {
        context->setContextProperty("QmlUi", qmlUi);
    }
    return context;
}

// Like QQuickWidget::setSource(), but creates the QML in context
void Utility::setQmlSource(QQuickWidget *widget, QQmlContext *context, const QUrl &url)
{
    // Deletes the previous content, setContent() doesn't
    widget->setSource(QUrl());
    auto component = new QQmlComponent(widget->engine(), url, widget);
    widget->setContent(url, component, component->isReady() ? component->create(context) : nullptr);
}

// The pixmap with every pixel that is not transparent in the color, for line icons
QPixmap Utility::tinted(QPixmap pm, const QColor &color)
{
    if (!pm.isNull()) {
        QPainter painter(&pm);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(pm.rect(), color);
    }
    return pm;
}

// Gives a wizard its look: page title and subtitle on top, the steps of the run beside the page,
// Cancel apart from Back and Next
void Utility::setUpWizardFrame(QWizard *wizard)
{
    // The Mac style puts the title and subtitle above the page, on every platform. A transparent
    // background replaces its default picture.
    QPixmap background(1, 1);
    background.fill(Qt::transparent);
    wizard->setWizardStyle(QWizard::MacStyle);
    wizard->setPixmap(QWizard::BackgroundPixmap, background);
    wizard->setButtonLayout({QWizard::CancelButton, QWizard::Stretch, QWizard::BackButton,
                             QWizard::NextButton, QWizard::CommitButton, QWizard::FinishButton});
    wizard->setButtonText(QWizard::BackButton, QWizard::tr("Back"));
    wizard->setButtonText(QWizard::NextButton, QWizard::tr("Next"));
    wizard->resize(880, 560);

    // Back and Next point the way they go, Cancel is a plain outline
    wizard->button(QWizard::BackButton)->setIcon(getIcon("icons/chevron_l.png"));
    wizard->button(QWizard::NextButton)->setIcon(getIcon("icons/chevron_r.png"));
    wizard->button(QWizard::NextButton)->setLayoutDirection(Qt::RightToLeft);
    qobject_cast<QPushButton*>(wizard->button(QWizard::CancelButton))->setFlat(true);

    // The pages visited, the current one and those that follow from the choices made so far
    QLabel *steps = new QLabel;
    steps->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    steps->setFixedWidth(236);
    steps->setProperty("steps", true);
    wizard->setSideWidget(steps);

    QObject::connect(wizard, &QWizard::currentIdChanged, steps, [wizard, steps](int id) {
        if (!wizard->page(id)) {
            return;
        }

        // The page sits on the dialog without a frame, its subtitle as a caption under the title
        if (auto *frame = qobject_cast<QFrame*>(wizard->page(id)->parentWidget())) {
            frame->setFrameShape(QFrame::NoFrame);
            frame->setAutoFillBackground(false);
            frame->layout()->setContentsMargins(0, 0, 0, 0);
            for (QLabel *subTitle: frame->findChildren<QLabel*>(QString(), Qt::FindDirectChildrenOnly)) {
                setStyleProperty(subTitle, "hint", true);
            }
        }

        QList<int> ids = wizard->visitedIds();
        if (!ids.contains(id)) {
            ids.append(id);
        }
        for (int n = wizard->page(id)->nextId();wizard->page(n) && !ids.contains(n);n = wizard->page(n)->nextId()) {
            ids.append(n);
        }

        // One row per page: a numbered circle, green with a tick when done, ringed when current, joined by lines
        const int rowH = 38;
        QPixmap pm(QSize(steps->width(), 16 + ids.size() * rowH) * steps->devicePixelRatioF());
        pm.setDevicePixelRatio(steps->devicePixelRatioF());
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        QFont numberFont = steps->font();
        numberFont.setPointSize(9);
        numberFont.setWeight(QFont::Medium);
        for (int i = 0;i < ids.size();i++) {
            bool now = ids.at(i) == id;
            bool done = !now && wizard->hasVisitedPage(ids.at(i));
            QRectF circle(16.5, 16.5 + i * rowH + 9, 19, 19);
            QRectF text(48, 16 + i * rowH, steps->width() - 56, rowH);

            p.setBrush(Qt::NoBrush);
            if (i > 0) {
                p.setPen(getAppQColor("lineStrong"));
                p.drawLine(QPointF(circle.center().x(), circle.top() - 15), QPointF(circle.center().x(), circle.top() - 3));
            }
            if (now) {
                p.setPen(QPen(getAppQColor("accentDim"), 3));
                p.drawEllipse(circle.adjusted(-2, -2, 2, 2));
            }
            p.setPen(done ? Qt::NoPen : QPen(getAppQColor(now ? "accent" : "lineStrong")));
            p.setBrush(done ? QBrush(getAppQColor("positive")) : QBrush());
            p.drawEllipse(circle);
            if (done) {
                p.setPen(QPen(Qt::white, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                QPointF c = circle.center();
                p.drawPolyline(QPolygonF({c + QPointF(-4, 0), c + QPointF(-1.2, 2.8), c + QPointF(4, -2.6)}));
            } else {
                p.setFont(numberFont);
                p.setPen(getAppQColor(now ? "accent" : "mutedText"));
                p.drawText(circle, Qt::AlignCenter, QString::number(i + 1));
            }

            QFont titleFont = steps->font();
            titleFont.setWeight(now ? QFont::Medium : QFont::Normal);
            p.setFont(titleFont);
            p.setPen(getAppQColor(now ? "titleText" : (done ? "lightText" : "mutedText")));
            p.drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
                       QFontMetrics(titleFont).elidedText(wizard->page(ids.at(i))->title(), Qt::ElideRight, text.width()));
        }
        steps->setPixmap(pm);
    });
}

// Moves the suffix of a spin box to a dimmed unit label at the right end of its field
void Utility::setSpinUnit(QAbstractSpinBox *box)
{
    QString unit = box->property("suffix").toString().trimmed();
    // A degree sign alone only reads as one right after the number, at its size
    box->setProperty("suffix", unit == "°" ? unit : QString());
    if (unit == "°") {
        return;
    }
    QLineEdit *edit = box->findChild<QLineEdit*>();
    QLabel *label = edit->findChild<QLabel*>("unit");
    if (!label) {
        label = new QLabel(edit);
        label->setObjectName("unit");
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        QHBoxLayout *layout = new QHBoxLayout(edit);
        layout->setContentsMargins(0, 0, 3, 0);
        layout->addStretch();
        layout->addWidget(label);
    }
    label->setText(unit);
    label->ensurePolished();
    edit->setTextMargins(0, 0, unit.isEmpty() ? 0 : label->sizeHint().width() + 7, 0);
}

// Shows a text about the tool from the info.xml of the newest config bundled with the tool. A downloaded config
// is not used, so these texts always match the tool. Icons are written as
// <img src="theme:icons/NAME.png" width="16" height="16"> and show the line icons of the theme.
void Utility::setToolDescription(VTextBrowser *edit, const QString &name)
{
    static QHash<QString, QString> texts;
    if (texts.isEmpty()) {
        ConfigParams info;
        auto fw = configLatestSupported();
        info.loadParamsXml(QString("://res/config/%1.%2/info.xml").arg(fw.first).arg(fw.second, 2, 10, QChar('0')));
        for (const auto &n: info.getParamOrder()) {
            texts.insert(n, info.getParam(n)->description);
        }
    }

    // The icon and name columns line up over all tables of a text. A table without icons starts with the name, and
    // its text column lines up with the others.
    QString html = texts.value(name, name + " not found.");
    html.replace("<tr><td class=\"name\">", "<tr><td class=\"name\" width=\"152\">")
            .replace("<td></td>", "<td width=\"30\"></td>")
            .replace("<td class=\"name\">", "<td class=\"name\" width=\"120\">");
    QTextDocument *doc = edit->document();
    edit->ensurePolished();
    doc->setDocumentMargin(24);
    doc->setDefaultStyleSheet(QString(
                "h3 { color: %1; font-family: Exan; font-size: medium; font-weight: normal; letter-spacing: 2px;"
                " text-transform: uppercase; margin-top: 13px; margin-bottom: 8px; }"
                "p { margin-top: 0px; margin-bottom: 8px; line-height: 135%; }"
                "p.lead { color: %2; font-size: 14pt; }"
                "a { color: %1; text-decoration: none; }"
                ".warn { color: %3; }"
                ".muted { color: %4; }"
                "table { margin-bottom: 8px; }"
                "td { padding: 2px 14px 2px 0px; vertical-align: top; line-height: 125%; }"
                "td.name { color: %2; font-weight: bold; }")
            .arg(getAppHexColor("lightAccent"), getAppHexColor("titleText"),
                 getAppHexColor("warningText"), getAppHexColor("mutedText")));
    edit->setMaxTextWidth(680);
    edit->setHtml(html);
    // The view has no size yet and has scrolled to show the cursor
    edit->verticalScrollBar()->setValue(0);

    // Icons are drawn at their size in device pixels, so that they stay sharp
    const int size = 16;
    qreal dpr = edit->devicePixelRatioF();
    QRegularExpression rx("theme:(icons/[^\"]+)");
    for (auto it = rx.globalMatch(html);it.hasNext();) {
        auto m = it.next();
        QPixmap pm = getIcon(m.captured(1)).scaled(qRound(size * dpr), qRound(size * dpr),
                                                   Qt::KeepAspectRatio, Qt::SmoothTransformation);
        pm.setDevicePixelRatio(dpr);
        doc->addResource(QTextDocument::ImageResource, QUrl(m.captured(0)), pm);
    }
}

// Title of a block in the desktop UI: blue capitals with a line that fades out to the right edge
static QFont sectionHeaderFont()
{
    QFont font("Exan");
    font.setPointSize(12);
    font.setLetterSpacing(QFont::AbsoluteSpacing, 2.0);
    return font;
}

static QString sectionHeaderTitle(const QString &text)
{
    // The capital K and X of the font read as H, and it has no hyphen
    return text.toUpper().replace('K', 'k').replace('X', 'x').replace('-', ' ').remove('&');
}

int Utility::sectionHeaderWidth(const QString &text)
{
    return QFontMetrics(sectionHeaderFont()).horizontalAdvance(sectionHeaderTitle(text));
}

void Utility::drawSectionHeader(QPainter *painter, const QRect &rect, const QString &text)
{
    QFont font = sectionHeaderFont();
    QString title = sectionHeaderTitle(text);
    QColor color = getAppQColor("lightAccent");
    int lineY = rect.center().y();

    painter->save();
    painter->setFont(font);
    painter->setPen(color);
    title = painter->fontMetrics().elidedText(title, Qt::ElideRight, rect.width());
    painter->drawText(rect, Qt::AlignLeft | Qt::AlignVCenter, title);
    int lineX = rect.left() + painter->fontMetrics().horizontalAdvance(title) + 10;
    QLinearGradient fade(lineX, 0, rect.right(), 0);
    color.setAlphaF(0.4);
    fade.setColorAt(0.0, color);
    color.setAlphaF(0.08);
    fade.setColorAt(1.0, color);
    painter->setPen(QPen(QBrush(fade), 1));
    painter->drawLine(lineX, lineY, rect.right(), lineY);
    painter->restore();
}

void Utility::plotSavePdf(QCustomPlot *plot, int width, int height, QString title)
{
    QString fileName = QFileDialog::getSaveFileName(plot,
                                                    tr("Save PDF"), "",
                                                    tr("PDF Files (*.pdf)"));

    if (!fileName.isEmpty()) {
        if (!fileName.toLower().endsWith(".pdf")) {
            fileName.append(".pdf");
        }

        if (!title.isEmpty()) {
            auto element = new QCPTextElement(plot,
                                              title,
                                              QFont("sans", 12, QFont::Bold));
            element->setTextColor(Utility::getAppQColor("lightText"));

            plot->plotLayout()->insertRow(0);
            plot->plotLayout()->addElement(0, 0, element);
            plot->replot();
        }

        plot->savePdf(fileName, width, height);

        if (!title.isEmpty()) {
            delete plot->plotLayout()->element(0, 0);
            plot->plotLayout()->simplify();
            plot->replot();
        }
    }
}

void Utility::plotSavePng(QCustomPlot *plot, int width, int height, QString title)
{
    QString fileName = QFileDialog::getSaveFileName(plot,
                                                    tr("Save Image"), "",
                                                    tr("PNG Files (*.png)"));

    if (!fileName.isEmpty()) {
        if (!fileName.toLower().endsWith(".png")) {
            fileName.append(".png");
        }

        if (!title.isEmpty()) {
            auto element = new QCPTextElement(plot,
                                              title,
                                              QFont("sans", 12, QFont::Bold));
            element->setTextColor(Utility::getAppQColor("lightText"));

            plot->plotLayout()->insertRow(0);
            plot->plotLayout()->addElement(0, 0, element);
            plot->replot();
        }

        plot->savePng(fileName, width, height);

        if (!title.isEmpty()) {
            delete plot->plotLayout()->element(0, 0);
            plot->plotLayout()->simplify();
            plot->replot();
        }
    }
}

QString Utility::waitForLine(QTcpSocket *socket, int timeoutMs)
{
    QEventLoop loop;
    QTimer timeoutTimer;
    timeoutTimer.setSingleShot(true);
    timeoutTimer.start(timeoutMs);
    auto conn = QObject::connect(&timeoutTimer, SIGNAL(timeout()), &loop, SLOT(quit()));

    QByteArray rxLine;
    auto conn2 = connect(socket, &QTcpSocket::readyRead, [&rxLine,socket,&loop]() {
        while (socket->bytesAvailable() > 0) {
            QByteArray rxb = socket->read(1);
            if (rxb.size() == 1) {
                if (rxb[0] != '\n') {
                    rxLine.append(rxb[0]);
                } else {
                    loop.quit();
                    break;
                }
            } else {
                break;
            }
        }
    });

    loop.exec();

    disconnect(conn);
    disconnect(conn2);

    auto res = QString::fromLocal8Bit(rxLine);
    if (!timeoutTimer.isActive()) {
        res = "";
    }

    return res;
}

// Small accent dot that marks pages and tabs with unwritten changes
QPixmap Utility::getChangedDot()
{
    QPixmap pm(12, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(getAppQColor("accentText"));
    p.drawEllipse(QPointF(6, 6), 3.5, 3.5);
    return pm;
}

QPixmap Utility::getIcon(QString path)
{
    while (path.startsWith("/")) {
        path.remove(0, 1);
    }

    QPixmap pm;
    if (!QPixmapCache::find(path, &pm)) {
        // The widgets of the desktop UI have their own drawings of some icons
        if (!pm.load(getThemePath() + "desktop/" + path)) {
            pm.load(getThemePath() + path);
        }
        QPixmapCache::insert(path, pm);
    }

    return pm;
}

QString Utility::replaceEach(const QString &text, const QRegularExpression &rx,
                             const std::function<QString(const QRegularExpressionMatch&)> &with)
{
    QString res;
    qsizetype last = 0;
    for (const auto &m: rx.globalMatch(text)) {
        res += text.mid(last, m.capturedStart() - last) + with(m);
        last = m.capturedEnd();
    }
    return res + text.mid(last);
}

bool Utility::downloadUrlEventloop(QString path, QString dest)
{
    const QByteArray data = downloadUrl(path, dest);
    QFile file(dest);
    return !data.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

/**
 * @brief Utility::downloadUrl
 * Download something to memory.
 * @param dest
 * Where the caller puts it, for the log.
 * @return
 * The data, which is empty when the download failed.
 */
QByteArray Utility::downloadUrl(const QString &url, const QString &dest)
{
    if (!QUrl(url).isValid()) {
        return QByteArray();
    }

    QNetworkAccessManager manager;
    QNetworkReply *reply = manager.get(QNetworkRequest(QUrl(url)));

    QEventLoop loop;
    connect(reply, SIGNAL(finished()), &loop, SLOT(quit()));
    loop.exec();
    logDownload(reply, dest);

    const QByteArray res = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
    reply->deleteLater();
    return res;
}

// For QML
QString Utility::mapTilesUrl()
{
    return Urls::mapTiles;
}

QString Utility::tcpHubServer()
{
    return Urls::tcpHub;
}

/**
 * @brief Utility::downloadResource
 * Download a resource file (.rcc) and load it. The file from before is kept, and stays loaded, until all of the new one
 * is here, so that nothing is lost when the download fails.
 *
 * @param progress
 * Called with the bytes received and the total, as in QNetworkReply::downloadProgress.
 *
 * @return
 * What went wrong, or an empty string when the new file is loaded.
 */
QString Utility::downloadResource(QString url, QString path, std::function<void(qint64, qint64)> progress)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return tr("Could not open local file");
    }

    QNetworkAccessManager manager;
    QNetworkRequest request((QUrl(url)));
    // Without any data for this long
    request.setTransferTimeout(30000);
    QNetworkReply *reply = manager.get(request);

    QByteArray start;
    auto save = [&]() {
        const QByteArray data = reply->readAll();
        start += data.left(4 - start.size());
        file.write(data);
    };
    auto conn = connect(reply, &QNetworkReply::downloadProgress, [&](qint64 bytesReceived, qint64 bytesTotal) {
        progress(bytesReceived, bytesTotal);
        save();
    });

    QEventLoop loop;
    connect(reply, SIGNAL(finished()), &loop, SLOT(quit()));
    loop.exec();
    disconnect(conn);
    logDownload(reply, path);
    save();

    // It is not finished when VESC Tool is closed meanwhile, and the login page of a WiFi is not a resource file
    const bool ok = reply->isFinished() && reply->error() == QNetworkReply::NoError && start == "qres";
    reply->abort();
    reply->deleteLater();
    if (!ok) {
        const bool noHttps = url.startsWith("https") && !QSslSocket::supportsSsl();
        return noHttps ? tr("Download Failed, as this build has no support for HTTPS") : tr("Download Failed");
    }

    return replaceResource(file);
}

/**
 * @brief Utility::replaceResource
 * Replace a resource file (.rcc) with what was written to file and load it.
 *
 * @return
 * What went wrong, or an empty string when the new file is loaded.
 */
QString Utility::replaceResource(QSaveFile &file)
{
    const QString path = file.fileName();
    // Windows cannot replace the file while it is loaded
    QResource::unregisterResource(path);
    const bool saved = file.commit();
    const bool loaded = QResource::registerResource(path);
    return saved && loaded ? QString() : tr("Could not save the file");
}

void Utility::logDownload(QNetworkReply *reply, QString dest)
{
    // Without a location the debug console leaves out the file and function, which would be longer than the message
    QMessageLogger log;
    QString url = reply->url().toString();
    if (reply->isFinished() && reply->error() == QNetworkReply::NoError) {
        log.debug().noquote() << "Downloaded" << url << (dest.isEmpty() ? "" : "to " + dest);
    } else {
        log.warning().noquote() << "Download failed" << url << (reply->isFinished() ? reply->errorString() : "Timed out");
    }
}

/**
 * @brief Utility::drawings
 * Prepare the drawings in a help text for the screen and the theme.
 */
QString Utility::drawings(QString html, int maxWidth, double pixelRatio)
{
    return KnowledgeBase::drawings(html, maxWidth, pixelRatio);
}

/**
 * @brief Utility::prepareDescription
 * Give the images in the description of a package to the document that will show it. Packing them into the
 * HTML and unpacking them again would take much longer than drawing them.
 * @param drawSvg
 * Widgets draw drawings when they come into view, as sharp as the screen. Qt Quick needs them as images.
 * @return
 * The HTML to set.
 */
QString Utility::prepareDescription(QTextDocument *doc, VescPackage pkg, int maxWidth, double pixelRatio, bool drawSvg)
{
    QMap<QString, QVariant> pictures;
    const QString html = pkg.descriptionHtml(maxWidth, pixelRatio, drawSvg, pictures);

    // The document keeps the images of the old text otherwise
    const QStringList old = doc->property("pictures").toStringList();
    for (const auto &name: old) {
        doc->addResource(QTextDocument::ImageResource, QUrl(name), QVariant());
    }
    for (auto it = pictures.constBegin(); it != pictures.constEnd(); ++it) {
        doc->addResource(QTextDocument::ImageResource, QUrl(it.key()), it.value());
    }
    doc->setProperty("pictures", QStringList(pictures.keys()));

    return html;
}

/**
 * @brief Utility::showDescription
 * Show the description of a package in a TextEdit of Qt Quick.
 * @return
 * True if there are images, which are made for the width of the text.
 */
bool Utility::showDescription(QQuickItem *textEdit, VescPackage pkg, double pixelRatio)
{
    auto quickDoc = textEdit->property("textDocument").value<QQuickTextDocument*>();
    if (!quickDoc) {
        return false;
    }

    QTextDocument *doc = quickDoc->textDocument();
    textEdit->setProperty("text", prepareDescription(doc, pkg, qRound(textEdit->width()), pixelRatio, true));
    // Of texts above 10000 characters Qt only draws the visible part and adds to it while scrolling, which
    // in Qt 6.12 leaves the text blank after long jumps. Setting the text switches that on.
    textEdit->setFlag(QQuickItem::ItemObservesViewport, false);

    return !doc->property("pictures").toStringList().isEmpty();
}

QString Utility::md2html(QString md)
{
    std::shared_ptr<maddy::ParserConfig> config = std::make_shared<maddy::ParserConfig>();
    // Lists that start with * are ordinary lists
    config->enabledParsers = maddy::types::DEFAULT & ~maddy::types::CHECKLIST_PARSER;
    std::shared_ptr<maddy::Parser> parser = std::make_shared<maddy::Parser>(config);

    std::stringstream markdownInput(md.toStdString());

    // The HTML is also stored in packages and shown in either theme, so the colors are translucent
    // and work on light and dark backgrounds
    QString result = "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0//EN\" \"http://www.w3.org/TR/REC-html40/strict.dtd\">\n"
                     "<html><head><style>\n"
                     "code, pre { font-family: 'DejaVu Sans Mono', monospace; }\n"
                     "code { background-color: rgba(128, 128, 128, 0.2); }\n"

                     "table { border-collapse: collapse; margin-top: 8px; margin-bottom: 8px; }\n"
                     "th, td { border: 1px solid rgba(128, 128, 128, 0.5); padding: 4px 8px; }\n"
                     // Qt Quick ignores cell borders and draws the grid from the table border instead
                     "table.grid { border: 1px solid rgba(128, 128, 128, 0.5); }\n"
                     "th { background-color: rgba(128, 128, 128, 0.2); }\n"
                     // The text of a cell also gets the background of the cell, which is twice as dark then
                     "th span { background-color: transparent; }\n"
                     "td.code { border: none; padding: 8px 12px; white-space: pre; font-family: 'DejaVu Sans Mono', monospace; }\n"
                     "td.quote { border: none; border-left: 4px solid rgba(128, 128, 128, 0.5); padding: 0px 12px; }\n"
                     "td.quote p { margin-top: 4px; margin-bottom: 4px; }\n"
                     "td.note { border-left-color: #4493f8; } td.tip { border-left-color: #3fb950; }\n"
                     "td.important { border-left-color: #ab7df8; } td.warning { border-left-color: #d29922; }\n"
                     "td.caution { border-left-color: #f85149; }\n"
                     "</style></head><body>\n";
    result.append(QString::fromStdString(parser->Parse(markdownInput)));
    result.append("</body></html>");

    return result;
}

QVariantList Utility::parseHexFile(QString path)
{
    if (path.startsWith("file:")) {
        path = QUrl(path).toLocalFile();
    }

    QVariantList res;
    QMap<quint32, QByteArray> segments;
    if (HexFile::parseFile(path, segments)) {
        for (auto it = segments.cbegin();it != segments.cend();++it) {
            res.append(QVariantMap{{"addr", it.key()}, {"data", it.value()}});
        }
    }
    return res;
}

/**
 * @brief Utility::listExamples
 * The entries of a folder with examples: the one that goes up, the folders and then the files.
 *
 * @param root
 * The folder with all examples.
 *
 * @param folder
 * The folder in root to list, or an empty string for root.
 *
 * @param filter
 * If this is not empty, all files in root with it in their name or folder are listed instead.
 *
 * @return
 * Each entry has a name, the path in root and isDir.
 */
QVariantList Utility::listExamples(const QString &root, const QString &folder, const QString &filter)
{
    QVariantList res;
    auto add = [&res](const QString &name, const QString &path, bool isDir) {
        res.append(QVariantMap{{"name", name}, {"path", path}, {"isDir", isDir}});
    };

    const QDir dir(root);
    if (!filter.isEmpty()) {
        QStringList files;
        QDirIterator it(dir.absolutePath(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            files.append(dir.relativeFilePath(it.next()));
        }
        files.sort();
        for (const auto &path: files) {
            if (path.contains(filter, Qt::CaseInsensitive)) {
                add(path, path, false);
            }
        }
        return res;
    }

    const QString prefix = folder.isEmpty() ? "" : folder + "/";
    if (!folder.isEmpty()) {
        add(".. (" + folder + ")", folder.contains('/') ? folder.section('/', 0, -2) : "", true);
    }
    const QDir now(root + "/" + folder);
    for (const auto &name: now.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        add(name, prefix + name, true);
    }
    for (const auto &name: now.entryList(QDir::Files, QDir::Name)) {
        add(name, prefix + name, false);
    }
    return res;
}

// For pictures in HTML, which do not know paths that start with documentation: or glossary:
QUrl Utility::fileUrl(const QString &path)
{
    const QString file = QFileInfo(path).absoluteFilePath();
    return file.startsWith(':') ? QUrl("qrc" + file) : QUrl::fromLocalFile(file);
}

QByteArray Utility::readAllFromFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return QByteArray();
    }
    QByteArray data = file.readAll();
    file.close();
    return data;
}

QString Utility::readTextFile(QString path)
{
    if (path.startsWith("file:")) {
        path = QUrl(path).toLocalFile();
    }
    // Note: Keep "content://..." URIs untouched — Qt on Android opens them directly via QFile!

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }

    return QString::fromUtf8(f.readAll());
}

bool Utility::writeTextFile(QString path, QString content)
{
    if (path.startsWith("file:")) {
        path = QUrl(path).toLocalFile();
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        return false;
    }

    QByteArray utf8 = content.toUtf8();
    return f.write(utf8) == utf8.size();
}

void Utility::copyImageToClipboard(const QImage &image)
{
    QApplication::clipboard()->setImage(image);
}

QVariantList Utility::listFilesInDir(QString dirPath)
{
    if (dirPath.startsWith("file:")) {
        dirPath = QUrl(dirPath).toLocalFile();
    }

    QVariantList result;
    QDir dir(dirPath);
    if (!dir.exists()) {
        return result;
    }

    QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Time);
    for (const QFileInfo &fi : entries) {
        if (fi.suffix().compare("csv", Qt::CaseInsensitive) == 0) {
            QVariantMap map;
            map["name"] = fi.fileName();
            map["path"] = fi.absoluteFilePath();
            map["size"] = fi.size();
            map["modified"] = fi.lastModified().toString("yyyy-MM-dd HH:mm");
            map["timestamp"] = fi.lastModified().toMSecsSinceEpoch();
            result.append(map);
        }
    }
    return result;
}

bool Utility::removeFile(QString path)
{
    if (path.startsWith("file:")) {
        path = QUrl(path).toLocalFile();
    }

    return QFile::remove(path);
}

QVariantMap Utility::getFileInfo(QString path)
{
    if (path.startsWith("file:")) {
        path = QUrl(path).toLocalFile();
    }

    QVariantMap map;
    QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) {
        return map;
    }

    map["name"] = fi.fileName();
    map["path"] = fi.absoluteFilePath();
    map["size"] = fi.size();
    map["modified"] = fi.lastModified().toString("yyyy-MM-dd HH:mm");
    map["timestamp"] = fi.lastModified().toMSecsSinceEpoch();
    return map;
}

QVariant Utility::getSetting(QString key, QVariant defaultValue)
{
    QSettings set;
    return set.value(key, defaultValue);
}

// Distance in meters of a csv log, from the logged positions and else from the tachometer.
// Negative if the log has neither.
double Utility::logDistance(QString path)
{
    if (path.startsWith("file:")) {
        path = QUrl(path).toLocalFile();
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return -1.0;
    }

    const QList<QByteArray> header = file.readLine().trimmed().split(';');
    const int latInd = header.indexOf("gnss_lat");
    const int lonInd = header.indexOf("gnss_lon");
    const int tachoInd = header.indexOf("tacho_meters");

    double dist = 0.0, lat = 0.0, lon = 0.0, tachoFirst = 0.0, tachoLast = 0.0;
    bool hasPos = false, hasTacho = false;

    while (!file.atEnd()) {
        const QList<QByteArray> cols = file.readLine().split(';');

        if (latInd >= 0 && lonInd >= 0 && cols.size() > qMax(latInd, lonInd)) {
            const double latNow = cols.at(latInd).toDouble();
            const double lonNow = cols.at(lonInd).toDouble();

            if (latNow != 0.0 || lonNow != 0.0) {
                if (hasPos) {
                    const double dLat = qDegreesToRadians(latNow - lat);
                    const double dLon = qDegreesToRadians(lonNow - lon);
                    const double a = pow(sin(dLat / 2.0), 2.0) + cos(qDegreesToRadians(lat)) *
                            cos(qDegreesToRadians(latNow)) * pow(sin(dLon / 2.0), 2.0);
                    const double step = 2.0 * 6371007.2 * asin(sqrt(a));

                    // Larger steps are skipped as in the log viewer
                    if (step < 100.0) {
                        dist += step;
                    }
                }

                lat = latNow;
                lon = lonNow;
                hasPos = true;
            }
        }

        if (tachoInd >= 0 && cols.size() > tachoInd) {
            tachoLast = cols.at(tachoInd).toDouble();
            if (!hasTacho) {
                tachoFirst = tachoLast;
                hasTacho = true;
            }
        }
    }

    return dist > 0.0 ? dist : hasTacho ? qMax(0.0, tachoLast - tachoFirst) : -1.0;
}

void Utility::setSetting(QString key, QVariant value)
{
    QSettings set;
    set.setValue(key, value);
}

QByteArray Utility::removeFirmwareHeader(QByteArray in)
{
    if (in.size() <= 6) {
        return in;
    }

    VByteArray vb(in);
    auto size = vb.vbPopFrontUint32();
    bool isCompressed = (size >> 24) == 0xCC;
    unsigned short crc = vb.vbPopFrontUint16();
    unsigned short crcCalc = Packet::crc16((const unsigned char*)vb.constData(), uint32_t(vb.size()));

    if (crc == crcCalc) {
        if (isCompressed) {
            qDebug() << "Decompressed and removed header from firmware file...";
            HeatshrinkIf hs;
            return hs.decode(vb);
        } else {
            qDebug() << "Removed header from firmware file...";
            return vb;
        }
    } else {
        return in;
    }
}

// In the configurations that are built in
QString Utility::configPath(QString subPath)
{
    return "://res/config/" + subPath;
}

void Utility::setDarkMode(bool isDarkSetting)
{
    isDark = isDarkSetting;
}

bool Utility::isDarkMode()
{
    return isDark;
}

QString Utility::getThemePath()
{
    if (isDark) {
        return ":/res/";
    } else {
        return ":/res/+theme_light/";
    }
}

// Qt decodes PNG icons at their logical size (icon.width, sourceSize) and then stretches them on high DPI screens. Only
// SVGs and image providers get the screen scale, so the PNGs from :/res/ are routed through a provider.
class ResImageProvider : public QQuickImageProvider
{
public:
    ResImageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override
    {
        QImageReader reader(":/res/" + id);
        QSize s = reader.size();
        if (size) {
            *size = s;
        }
        QSize t = s.scaled(requestedSize.width() > 0 ? requestedSize.width() : INT_MAX,
                           requestedSize.height() > 0 ? requestedSize.height() : INT_MAX, Qt::KeepAspectRatio);
        if (t.width() < s.width()) {
            reader.setScaledSize(t);
        }
        return reader.read();
    }
};

class ResUrlInterceptor : public QQmlAbstractUrlInterceptor
{
public:
    QUrl intercept(const QUrl &url, DataType type) override
    {
        QString path = url.path();
        if (type == UrlString && url.scheme() == "qrc" && path.startsWith("/res/") &&
                (path.endsWith(".png") || path.endsWith(".jpg"))) {
            return QUrl("image://res/" + path.mid(5));
        }
        return url;
    }
};

void Utility::sharpenQmlImages(QQmlEngine *engine)
{
    static ResUrlInterceptor interceptor;
    engine->addImageProvider("res", new ResImageProvider);
    engine->addUrlInterceptor(&interceptor);
}

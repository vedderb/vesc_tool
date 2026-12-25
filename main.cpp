/*
    Copyright 2016 - 2023 Benjamin Vedder	benjamin@vedder.se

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

#include "mainwindow.h"
#include "boardsetupwindow.h"
#include "mobile/qmlui.h"
#include "mobile/fwhelper.h"
#include "mobile/vesc3ditem.h"
#include "mobile/logwriter.h"
#include "mobile/logreader.h"
#include "tcpserversimple.h"
#include "pages/pagemotorcomparison.h"
#include "codeloader.h"
#include "configparam.h"
#include "utility.h"
#include "heatshrink/heatshrinkif.h"
#include "minimp3/qminimp3.h"
#include "virtualvesc.h"
#include "lispai.h"
#include "lispaitrial.h"
#include "widgets/helpask.h"
#include "widgets/helpdialog.h"
#include "widgets/knowledgebase.h"

#include <QApplication>
#include <QStyleFactory>
#include <QStyleHints>
#include <QSettings>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QPixmapCache>
#include <QQuickWindow>

#include "tcphub.h"

#ifndef HAS_BLUETOOTH
#include "bleuartdummy.h"
#endif

#ifdef Q_OS_IOS
#include "ios/src/setIosParameters.h"
#endif

#ifdef Q_OS_WIN
#include "wintouchpad.h"
#endif

#ifdef Q_OS_LINUX
#include <signal.h>
#include <systemcommandexecutor.h>
#endif

#ifndef USE_MOBILE

#include <QProxyStyle>
#include <QCursor>
#include <QHeaderView>
#include <QTextDocumentFragment>
#include <QtConcurrent/QtConcurrent>

// Draws what the style sheet (res/style.qss) cannot: group boxes are a blue title with a line over a card,
// progress bars a slim line with the text after it and splitter handles a short bar. The focus frame is left out.
class Style_tweaks : public QProxyStyle
{
public:
    using QProxyStyle::QProxyStyle;
    using QProxyStyle::polish;

    // The titles of table columns are small capitals
    void polish(QWidget *widget)
    {
        if (qobject_cast<QHeaderView*>(widget)) {
            QFont font = widget->font();
            font.setCapitalization(QFont::AllUppercase);
            font.setLetterSpacing(QFont::AbsoluteSpacing, 0.8);
            widget->setFont(font);
        } else if (widget->inherits("QComboBoxPrivateContainer") || widget->inherits("QMenu") ||
                   widget->inherits("QTipLabel")) {
            // The list of a combo box, a menu and a tool tip have round corners, so their window has no frame, shadow
            // or fill of its own. Not the list of a completer: nothing fills it then, so the text behind shows through.
            widget->setWindowFlags(widget->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
            widget->setAttribute(Qt::WA_TranslucentBackground);
#ifdef Q_OS_MACOS
            if (widget->inherits("QTipLabel")) {
                widget->installEventFilter(this);
            }
#endif
        }
        QProxyStyle::polish(widget);
    }

#ifdef Q_OS_MACOS
    // Qt puts a tool tip the height of the cursor image below the pointer, and on macOS that image is a lot taller
    // than the arrow in it. A tip under the pointer is moved up to just below the arrow, and one over it, at the
    // bottom of the screen, down to just above it. A tip shown elsewhere, such as at the text cursor, is left alone.
    bool eventFilter(QObject *watched, QEvent *event)
    {
        auto tip = static_cast<QWidget*>(watched);
        QPoint p = QCursor::pos();
        if (event->type() == QEvent::Move && (tip->x() == p.x() + 2 || tip->x() + tip->width() == p.x() - 2)) {
            int y = tip->y() > p.y() ? p.y() + 22 : p.y() - 4 - tip->height();
            if (tip->y() != y) {
                tip->move(tip->x(), y);
            }
        }
        return QProxyStyle::eventFilter(watched, event);
    }
#endif

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option,
                       QPainter *painter, const QWidget *widget) const
    {
        if (element == QStyle::PE_FrameFocusRect) return;

        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }

    // QGroupBox sizes for its title in its own font, which is narrower than the one of the header
    QSize sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &size, const QWidget *widget) const
    {
        QSize s = QProxyStyle::sizeFromContents(type, option, size, widget);
        const QStyleOptionGroupBox *box = qstyleoption_cast<const QStyleOptionGroupBox*>(option);
        if (type == CT_GroupBox && box && !box->text.isEmpty()) {
            int labelLeft = (box->subControls & SC_GroupBoxCheckBox) ? 24 : 2;
            s.setWidth(qMax(s.width(), labelLeft + Utility::sectionHeaderWidth(box->text) + 4));
        }
        return s;
    }

    QRect subControlRect(ComplexControl control, const QStyleOptionComplex *option,
                         SubControl subControl, const QWidget *widget) const
    {
        const QStyleOptionGroupBox *box = qstyleoption_cast<const QStyleOptionGroupBox*>(option);
        if (control != CC_GroupBox || !box) {
            return QProxyStyle::subControlRect(control, option, subControl, widget);
        }

        bool checkable = box->subControls & SC_GroupBoxCheckBox;
        int head = (box->text.isEmpty() && !checkable) ? 0 : 25;
        int labelLeft = checkable ? 24 : 2;
        QRect r = box->rect;

        switch (subControl) {
        case SC_GroupBoxFrame: return r.adjusted(0, head, 0, 0);
        case SC_GroupBoxContents: return r.adjusted(2, head + 2, -2, -2);
        case SC_GroupBoxCheckBox: return QRect(r.left() + 2, r.top() + 1, 14, 14);
        case SC_GroupBoxLabel: return QRect(r.left() + labelLeft, r.top(), r.width() - labelLeft, 16);
        default: return QRect();
        }
    }

    void drawComplexControl(ComplexControl control, const QStyleOptionComplex *option,
                            QPainter *painter, const QWidget *widget) const
    {
        const QStyleOptionGroupBox *box = qstyleoption_cast<const QStyleOptionGroupBox*>(option);
        if (control != CC_GroupBox || !box) {
            QProxyStyle::drawComplexControl(control, option, painter, widget);
            return;
        }

        if (!(box->features & QStyleOptionFrame::Flat)) {
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Utility::getAppQColor("line"));
            painter->setBrush(Utility::getAppQColor("cardBackground"));
            painter->drawRoundedRect(QRectF(subControlRect(control, box, SC_GroupBoxFrame, widget)).
                                     adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
            painter->restore();
        }

        if (box->subControls & SC_GroupBoxCheckBox) {
            // Drawn as the check boxes of the style sheet. A style rule for it would take the whole box from this style.
            QRect check = subControlRect(control, box, SC_GroupBoxCheckBox, widget);
            bool on = box->state & State_On;
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(on ? QPen(Qt::NoPen) : QPen(Utility::getAppQColor("lineStrong")));
            painter->setBrush(on ? QBrush(Utility::getAppQColor("accentFill")) : QBrush(Qt::NoBrush));
            painter->drawRoundedRect(QRectF(check).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
            if (on) {
                painter->drawPixmap(check, Utility::getIcon("icons/check.png"));
            }
            painter->restore();
        }

        if (!box->text.isEmpty()) {
            painter->save();
            painter->setOpacity((box->state & State_Enabled) ? 1.0 : 0.45);
            Utility::drawSectionHeader(painter, subControlRect(control, box, SC_GroupBoxLabel, widget), box->text);
            painter->restore();
        }
    }

    void drawControl(ControlElement element, const QStyleOption *option,
                     QPainter *painter, const QWidget *widget) const
    {
        // The handle of a splitter is a short bar in its middle, brighter under the mouse
        if (element == CE_Splitter) {
            QRectF grip(0, 0, (option->state & State_Horizontal) ? 3 : 28, (option->state & State_Horizontal) ? 28 : 3);
            grip.moveCenter(QRectF(option->rect).center());
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(Utility::getAppQColor((option->state & (State_MouseOver | State_Sunken)) ? "mutedText" : "lineStrong"));
            painter->drawRoundedRect(grip, 1.5, 1.5);
            painter->restore();
            return;
        }

        // Under a style sheet a progress bar is drawn in parts. All of it is drawn with the contents here.
        // A bar without a range is busy, which the base style animates.
        const QStyleOptionProgressBar *bar = qstyleoption_cast<const QStyleOptionProgressBar*>(option);
        bool part = element == CE_ProgressBarGroove || element == CE_ProgressBarContents || element == CE_ProgressBarLabel;
        if (!part || !bar || !widget || bar->maximum <= bar->minimum) {
            QProxyStyle::drawControl(element, option, painter, widget);
            return;
        }

        if (element != CE_ProgressBarContents) {
            return;
        }

        QRect rect = widget->rect();
        QString text = bar->textVisible ? bar->text : QString();
        int textWidth = text.isEmpty() ? 0 : qMax(bar->fontMetrics.horizontalAdvance("100 %"), bar->fontMetrics.horizontalAdvance(text)) + 8;
        QRectF line(rect.left(), rect.center().y() - 2, rect.width() - textWidth, 5);
        double done = double(bar->progress - bar->minimum) / double(bar->maximum - bar->minimum);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(Utility::getAppQColor("lineStrong"));
        painter->drawRoundedRect(line, 2.5, 2.5);
        painter->setBrush(Utility::getAppQColor("infoText"));
        line.setWidth(line.width() * done);
        painter->drawRoundedRect(line, 2.5, 2.5);
        painter->setPen(Utility::getAppQColor("mutedText"));
        painter->drawText(rect, Qt::AlignRight | Qt::AlignVCenter, text);
        painter->restore();
    }
};

static void showHelp()
{
    qDebug() << "Arguments";
    qDebug() << "-h, --help : Show help text";
    qDebug() << "--about : Show about text";
    qDebug() << "--version : Show VESC Tool version information on one line";
    qDebug() << "--tcpServer [port] : Connect to a device and start TCP server on [port]";
    qDebug() << "--loadQml [file] : Load QML UI from file instead of the regular VESC Tool UI";
    qDebug() << "--loadQmlVesc : Load QML UI from the connected device instead of the regular VESC Tool UI";
    qDebug() << "--qmlAutoConn : Connect over USB before loading the QML UI";
    qDebug() << "--qmlFullscreen : Run QML UI in fullscreen mode";
    qDebug() << "--qmlOtherScreen : Run QML UI on other screen";
    qDebug() << "--qmlRotation [deg] : Rotate screen by deg degrees";
    qDebug() << "--qmlWindowSize [width:height] : Specify qml window size";
    qDebug() << "--retryConn : Keep trying to reconnect to the device when the connection fails";
    qDebug() << "--useMobileUi : Start the mobile UI instead of the full desktop UI";
    qDebug() << "--tcpHub [port] : Start a TCP hub for remote access to connected devices";
    qDebug() << "--buildPkg [pkgPath:lispPath:qmlPath:isFullscreen:optMd:optName] : Build VESC Package";
    qDebug() << "--buildPkgFromDesc [qmlDesc] : Build VESC Package from QML description file";
    qDebug() << "--testPkgDesc [hwtype:hwname:optfwname] : Test isCompatible from package QML description after build";
    qDebug() << "--useBoardSetupWindow : Start board setup window instead of the main UI";
    qDebug() << "--xmlConfToCode [xml-file] : Generate C code from XML configuration file (the files are saved in the same directory as the XML)";
    qDebug() << "--vescPort [port] : Device Port for commands that connect, e.g. /dev/ttyACM0. If this command is left out autoconnect will be used.";
    qDebug() << "--canFwd [canId] : Can ID for CAN forwarding";
    qDebug() << "--getMcConf [confPath] : Connect and read motor configuration and store the XML to confPath.";
    qDebug() << "--setMcConf [confPath] : Connect and write motor configuration XML from confPath.";
    qDebug() << "--getAppConf [confPath] : Connect and read app configuration and store the XML to confPath.";
    qDebug() << "--setAppConf [confPath] : Connect and write app configuration XML from confPath.";
    qDebug() << "--getCustomConf [confPath] : Connect and read custom configuration 1 and store the XML to confPath.";
    qDebug() << "--setCustomConf [confPath] : Connect and write custom configuration 1 XML from confPath.";
    qDebug() << "--debugOutFile [path] : Print debug output to file with path.";
    qDebug() << "--uploadLisp [path] : Upload LispBM script.";
    qDebug() << "--reduceLisp : Reduce LispBM file size by removing comments, spaces and imports.";
    qDebug() << "--eraseLisp : Erase LispBM script.";
    qDebug() << "--uploadFirmware [path] : Upload firmware-file from path.";
    qDebug() << "--uploadBootloaderBuiltin : Upload bootloader from generic included bootloaders.";
    qDebug() << "--queryDeviceFwParams : Connect and print out device fw parameters.";
    qDebug() << "--writeFileToSdCard [fileLocal:pathSdcard] : Write file to SD-card.";
    qDebug() << "--packFirmware [fileIn:fileOut] : Pack firmware-file for compatibility with the bootloader. ";
    qDebug() << "--packLisp [fileIn:fileOut] : Pack LispBM file and the included imports.";
    qDebug() << "--bridgeAppData : Send app data (such as data from send-data in LispBM) to stdout.";
    qDebug() << "--offscreen : Use offscreen QPA so that X is not required for the CLI-mode.";
    qDebug() << "--downloadPackageArchive : Download package archive to application data directory.";
    qDebug() << "--lispAiCheck [file:optPlatform:optFirmware] : Check a LispBM file as the Lisp assistant checks the code of the model, one line per problem. The platform is ESC or Express.";
    qDebug() << "--lispAiPrompt [task:requestFile:optCodeFile] : Print the chat messages of the Lisp assistant for a task and request as JSON.";
    qDebug() << "--lispAiSearch [query] : Print the documentation and code that the Lisp assistant finds for a query, with scores.";
    qDebug() << "--lispAiLog [on|off|status|clear|zip:file] : Turn the log of what the language model is asked and answers on or off, print how many log files there are, remove them, or write them to a zip file.";
    qDebug() << "--helpSearch [query] : Print what the search of the help panel finds, with scores, and with related:name instead what it proposes below the help text of a setting.";
    qDebug() << "--helpAsk [question] : Ask the language model as the help panel does, and print the texts that it got and the answer as JSON. More lines are more questions in the same conversation, and a line that starts with > is the answer to the one before it. A first line such as @doc:/can/setup.md or @param:motor/l_current_max is the page that is open.";
    qDebug() << "--lispAiRun [task:requestFile:optCodeFile] : Run a conversation of the Lisp assistant with the model, its checks and fixes, and print it as JSON. Further requests of the conversation follow lines with --- in the request file. LISPAI_URL, LISPAI_KEY, LISPAI_MODEL, LISPAI_PLATFORM, LISPAI_FIRMWARE, LISPAI_MAX_TOKENS, LISPAI_CONTEXT_CHARS, LISPAI_FILE_CHARS, LISPAI_FIX_ATTEMPTS, LISPAI_C and LISPAI_CPROG override the settings, where LISPAI_C=0 turns off that a function that only calculates is asked for in C too and LISPAI_CPROG=0 that a new program is asked for in C first, LISPAI_LOG names a file for the log of requests and answers, LISPAI_HARDWARE names the controller that is connected, such as Minim, and LISPAI_THINK lets the model think.";
}

#ifdef Q_OS_LINUX
static void m_cleanup(int sig)
{
    (void)sig;
    qApp->quit();
}
#endif
#endif

QFile m_debug_msg_file;

void myMessageOutput(QtMsgType type, const QMessageLogContext &context, const QString &msg) {
    (void)type;
    (void)context;

    if (m_debug_msg_file.isOpen()) {
        m_debug_msg_file.write(msg.toUtf8());
        m_debug_msg_file.write("\n");
        m_debug_msg_file.flush();
    }
}

static void addFonts() {
    QFontDatabase::addApplicationFont("://res/fonts/DejaVuSans.ttf");
    QFontDatabase::addApplicationFont("://res/fonts/DejaVuSans-Bold.ttf");
    QFontDatabase::addApplicationFont("://res/fonts/DejaVuSans-BoldOblique.ttf");
    QFontDatabase::addApplicationFont("://res/fonts/DejaVuSans-Oblique.ttf");
    QFontDatabase::addApplicationFont("://res/fonts/DejaVuSansMono.ttf");
    QFontDatabase::addApplicationFont("://res/fonts/DejaVuSansMono-Bold.ttf");
    QFontDatabase::addApplicationFont("://res/fonts/DejaVuSansMono-BoldOblique.ttf");
    QFontDatabase::addApplicationFont("://res/fonts/DejaVuSansMono-Oblique.ttf");

    QFontDatabase::addApplicationFont("://res/fonts/Roboto/Roboto-Regular.ttf");
    QFontDatabase::addApplicationFont("://res/fonts/Roboto/Roboto-Medium.ttf");
    QFontDatabase::addApplicationFont("://res/fonts/Roboto/Roboto-Bold.ttf");
    QFontDatabase::addApplicationFont("://res/fonts/Roboto/Roboto-BoldItalic.ttf");
    QFontDatabase::addApplicationFont("://res/fonts/Roboto/Roboto-Italic.ttf");
    QFontDatabase::addApplicationFont(":/res/fonts/Roboto/RobotoMono-VariableFont_wght.ttf");

    QFontDatabase::addApplicationFont("://res/fonts/Exan-Regular.ttf");

    qApp->setFont(QFont("Roboto", 12));
}

// Older Qt5 versions read the settings file as Latin-1, so running them next to this version
// re-encodes non-ASCII strings as UTF-8 again on every sync, doubling their size each time.
static QString undoReencoding(QString s)
{
    while (s.contains(QChar(0xC3))) {
        QByteArray latin1 = s.toLatin1();
        QString decoded = QString::fromUtf8(latin1);
        if (QString::fromLatin1(latin1) != s || decoded.contains(QChar::ReplacementCharacter)) {
            break;
        }
        s = decoded;
    }
    return s;
}

static void repairSettings(QSettings &set)
{
    for (const auto &key: set.allKeys()) {
        QVariant val = set.value(key);
        QVariant fixed;
        if (val.typeId() == QMetaType::QString) {
            QString str = undoReencoding(val.toString());
            if (str.size() > 1000000) {
                qWarning() << "Removed oversized setting" << key;
                set.remove(key);
                continue;
            }
            fixed = str;
        } else if (val.typeId() == QMetaType::QStringList) {
            QStringList list = val.toStringList();
            for (auto &str: list) {
                str = undoReencoding(str);
            }
            fixed = list;
        } else {
            continue;
        }

        if (fixed != val) {
            qWarning() << "Repaired re-encoded setting" << key;
            set.setValue(key, fixed);
        }
    }
}

int main(int argc, char *argv[])
{
    // Settings
    QCoreApplication::setOrganizationName("VESC");
    QCoreApplication::setOrganizationDomain("vesc-project.com");
    QCoreApplication::setApplicationName("VESC Tool");
    QSettings set;
    repairSettings(set);
    bool isDark = set.value("darkMode", true).toBool();
    Utility::setDarkMode(isDark);
    QPixmapCache::setCacheLimit(256000);

    if (isDark) {
        qputenv("QT_QUICK_CONTROLS_CONF", ":/qtquickcontrols2_dark.conf");

        Utility::setAppQColor("lightestBackground", QColor(65,65,65));
        Utility::setAppQColor("lightBackground", QColor(50,50,50));
        Utility::setAppQColor("normalBackground", QColor(35,35,35));
        Utility::setAppQColor("darkBackground", QColor(28,27,31));
        Utility::setAppQColor("plotBackground", QColor(28,27,31));
        Utility::setAppQColor("normalText", QColor(180,180,180));
        Utility::setAppQColor("lightText", QColor(215,215,215));
        Utility::setAppQColor("disabledText", QColor(127,127,127));
        Utility::setAppQColor("lightAccent", QColor(0,161,221));
        Utility::setAppQColor("tertiary1",QColor(229, 207, 51));
        Utility::setAppQColor("tertiary2",QColor(51, 180, 229));
        Utility::setAppQColor("tertiary3",QColor(136, 51, 229));
        Utility::setAppQColor("midAccent", QColor(0,107,153));
        Utility::setAppQColor("darkAccent", QColor(0,75,107));
        Utility::setAppQColor("pink", QColor(219,98,139));
        Utility::setAppQColor("red", QColor(200,52,52));
        Utility::setAppQColor("orange", QColor(206,125,44));
        Utility::setAppQColor("yellow", QColor(210,210,127));
        Utility::setAppQColor("green", QColor(127,200,127));
        Utility::setAppQColor("cyan",QColor(79,203,203));
        Utility::setAppQColor("blue", QColor(77,127,196));
        Utility::setAppQColor("magenta", QColor(157,127,210));
        Utility::setAppQColor("white", QColor(255,255,255));
        Utility::setAppQColor("black", QColor(0,0,0));
        Utility::setAppQColor("brightHighlightActive", QColor(224,89,37));
        Utility::setAppQColor("brightHighlightInactive", QColor(224,89,37));
        Utility::setAppQColor("vescGreen", QColor(13,177,75));
        Utility::setAppQColor("vescGreenDark", QColor(37,86,56));
        Utility::setAppQColor("vescGreenMedium", QColor(35,104,61));
        Utility::setAppQColor("vescBlue", QColor(0,160,227));
        Utility::setAppQColor("vescBlueDark", QColor(0,106,150));
        Utility::setAppQColor("cardBackground", QColor(43,42,46));
        Utility::setAppQColor("raisedBackground", QColor(56,55,59));
        Utility::setAppQColor("titleText", QColor(242,242,242));
        Utility::setAppQColor("accentText", QColor(255,138,92));
        Utility::setAppQColor("positive", QColor(13,177,75));
        Utility::setAppQColor("positiveText", QColor(91,217,138));
        Utility::setAppQColor("cellBar", QColor(47,165,98));
        Utility::setAppQColor("infoText", QColor(92,200,240));
        Utility::setAppQColor("warning", QColor(224,160,48));
        Utility::setAppQColor("warningText", QColor(242,181,74));
        Utility::setAppQColor("danger", QColor(224,72,72));
        Utility::setAppQColor("dangerText", QColor(255,122,122));
        Utility::setAppQColor("overlay", QColor(0,0,0,170));
        Utility::setAppQColor("frameBackground", QColor(15,14,18));
        Utility::setAppQColor("wellBackground", QColor(18,17,21));
        Utility::setAppQColor("mutedText", QColor(140,139,147));
        Utility::setAppQColor("line", QColor(255,255,255,18));
        Utility::setAppQColor("lineStrong", QColor(255,255,255,40));
        Utility::setAppQColor("accent", QColor(240,90,34));
        Utility::setAppQColor("accentFill", QColor(210,68,15));
        Utility::setAppQColor("accentDim", QColor(240,90,34,38));
        Utility::setAppQColor("accentEdge", QColor(240,90,34,140));
        Utility::setAppQColor("positiveDim", QColor(13,177,75,36));
        Utility::setAppQColor("dangerDim", QColor(224,72,72,38));
        Utility::setAppQColor("warningDim", QColor(224,160,48,26));
        Utility::setAppQColor("warningEdge", QColor(224,160,48,64));
        Utility::setAppQColor("stop", QColor(193,58,58));
    } else {
        qputenv("QT_QUICK_CONTROLS_CONF", ":/qtquickcontrols2.conf");

        Utility::setAppQColor("lightestBackground", QColor(200,200,200));
        Utility::setAppQColor("lightBackground", QColor(225,225,225));
        Utility::setAppQColor("normalBackground", QColor(240,240,240));
        Utility::setAppQColor("darkBackground", QColor(255,255,255));
        Utility::setAppQColor("plotBackground", QColor(250,250,250));
        Utility::setAppQColor("normalText", QColor(97,97,97));
        Utility::setAppQColor("lightText", QColor(33,33,33));
        Utility::setAppQColor("disabledText", QColor(110,110,110));
        Utility::setAppQColor("lightAccent", QColor(0,114,178));
        Utility::setAppQColor("tertiary1",QColor(229, 207, 51));
        Utility::setAppQColor("tertiary2",QColor(51, 180, 229));
        Utility::setAppQColor("tertiary3",QColor(136, 51, 229));
        Utility::setAppQColor("midAccent", QColor(0,107,153));
        Utility::setAppQColor("darkAccent", QColor(0,155,222));
        Utility::setAppQColor("pink", QColor(219,98,139));
        Utility::setAppQColor("red", QColor(200,52,52));
        Utility::setAppQColor("orange", QColor(206,125,44));
        Utility::setAppQColor("yellow", QColor(210,210,127));
        Utility::setAppQColor("green", QColor(127,200,127));
        Utility::setAppQColor("cyan",QColor(79,203,203));
        Utility::setAppQColor("blue", QColor(77,127,196));
        Utility::setAppQColor("magenta", QColor(157,127,210));
        Utility::setAppQColor("white", QColor(255,255,255));
        Utility::setAppQColor("black", QColor(0,0,0));
        Utility::setAppQColor("brightHighlightActive", QColor(242,118,72));
        Utility::setAppQColor("brightHighlightInactive", QColor(242,118,72));
        Utility::setAppQColor("vescGreenDark", QColor(14,135,59));
        Utility::setAppQColor("vescGreenMedium", QColor(24,166,77));
        Utility::setAppQColor("vescBlue", QColor(0,160,227));
        Utility::setAppQColor("vescBlueDark", QColor(0,106,150));
        Utility::setAppQColor("cardBackground", QColor(245,245,245));
        Utility::setAppQColor("raisedBackground", QColor(228,228,228));
        Utility::setAppQColor("titleText", QColor(17,17,17));
        Utility::setAppQColor("accentText", QColor(178,58,10));
        Utility::setAppQColor("positive", QColor(13,150,65));
        Utility::setAppQColor("positiveText", QColor(10,125,55));
        Utility::setAppQColor("cellBar", QColor(60,170,100));
        Utility::setAppQColor("infoText", QColor(0,105,160));
        Utility::setAppQColor("warning", QColor(205,135,20));
        Utility::setAppQColor("warningText", QColor(138,83,0));
        Utility::setAppQColor("danger", QColor(200,52,52));
        Utility::setAppQColor("dangerText", QColor(185,35,35));
        Utility::setAppQColor("overlay", QColor(0,0,0,85));
        Utility::setAppQColor("frameBackground", QColor(233,233,236));
        Utility::setAppQColor("wellBackground", QColor(241,241,244));
        Utility::setAppQColor("mutedText", QColor(107,107,116));
        Utility::setAppQColor("line", QColor(0,0,0,24));
        Utility::setAppQColor("lineStrong", QColor(0,0,0,50));
        Utility::setAppQColor("accent", QColor(232,80,26));
        Utility::setAppQColor("accentFill", QColor(194,65,12));
        Utility::setAppQColor("accentDim", QColor(232,80,26,31));
        Utility::setAppQColor("accentEdge", QColor(232,80,26,140));
        Utility::setAppQColor("positiveDim", QColor(13,150,65,36));
        Utility::setAppQColor("dangerDim", QColor(200,52,52,31));
        Utility::setAppQColor("warningDim", QColor(205,135,20,26));
        Utility::setAppQColor("warningEdge", QColor(205,135,20,64));
        Utility::setAppQColor("stop", QColor(208,58,58));
    }

    // DPI settings
    // TODO: http://www.qcustomplot.com/index.php/support/forum/1344

#ifdef HAS_BLUETOOTH
    qmlRegisterType<BleUart>("Vedder.vesc.bleuart", 1, 0, "BleUart");
#else
    qmlRegisterType<BleUartDummy>("Vedder.vesc.bleuart", 1, 0, "BleUart");
#endif
    qmlRegisterType<Commands>("Vedder.vesc.commands", 1, 0, "Commands");
    qmlRegisterType<ConfigParams>("Vedder.vesc.configparams", 1, 0, "ConfigParams");
    qmlRegisterType<FwHelper>("Vedder.vesc.fwhelper", 1, 0, "FwHelper");
    qmlRegisterType<Esp32Flash>("Vedder.vesc.esp32flash", 1, 0, "Esp32Flash");
    qmlRegisterType<TcpServerSimple>("Vedder.vesc.tcpserversimple", 1, 0, "TcpServerSimple");
    qmlRegisterType<UdpServerSimple>("Vedder.vesc.udpserversimple", 1, 0, "UdpServerSimple");
    qmlRegisterType<Vesc3dItem>("Vedder.vesc.vesc3ditem", 1, 0, "Vesc3dItem");
    qmlRegisterType<LogWriter>("Vedder.vesc.logwriter", 1, 0, "LogWriter");
    qmlRegisterType<LogReader>("Vedder.vesc.logreader", 1, 0, "LogReader");
    qmlRegisterType<TcpHub>("Vedder.vesc.tcphub", 1, 0, "TcpHub");
    qmlRegisterType<CodeLoader>("Vedder.vesc.codeloader", 1, 0, "CodeLoader");
    qmlRegisterType<QMiniMp3>("Vedder.vesc.qminimp3", 1, 0, "QMiniMp3");
    qmlRegisterType<VirtualDisplay>("Vedder.vesc.virtualdisplay", 1, 0, "VirtualDisplay");
#ifdef Q_OS_LINUX
    qmlRegisterType<SystemCommandExecutor>("Vedder.vesc.syscmd", 1, 0, "SysCmd");
#endif

    // QtQuick.Dialogs 1.x is provided by the Qt 5 compatibility shim in res/qml_compat. Without
    // the module version registered here, every import of it makes the engine retry the type
    // registration of the Qt 6 QtQuick.Dialogs module, which prints a warning per type.
    qmlRegisterModule("QtQuick.Dialogs", 1, 3);

    qRegisterMetaType<VSerialInfo_t>();
    qRegisterMetaType<MCCONF_TEMP>();
    qRegisterMetaType<MC_VALUES>();
    qRegisterMetaType<BMS_VALUES>();
    qRegisterMetaType<FW_RX_PARAMS>();
    qRegisterMetaType<PSW_STATUS>();
    qRegisterMetaType<IO_BOARD_VALUES>();
    qRegisterMetaType<MotorData>();
    qRegisterMetaType<ENCODER_DETECT_RES>();
    qRegisterMetaType<FILE_LIST_ENTRY>();
    qRegisterMetaType<VescPackage>();
    qRegisterMetaType<TCP_HUB_DEVICE>();
    qRegisterMetaType<ConfigParam>();
    qRegisterMetaType<GNSS_DATA>();
    qRegisterMetaType<MiniMp3Dec>();

#ifdef USE_MOBILE
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#else
#ifdef Q_OS_LINUX
    signal(SIGINT, m_cleanup);
    signal(SIGTERM, m_cleanup);
#endif

    // Parse command line arguments
    QStringList args;
    for (int i = 0;i < argc;i++) {
        args.append(argv[i]);
    }

    bool useTcp = false;
    bool retryConn = false;
    int tcpPort = 65102;
    QString loadQml = "";
    bool qmlAutoConn = false;
    bool qmlFullscreen = false;
    bool loadQmlVesc = false;
    bool qmlOtherScreen = false;
    bool useMobileUi = false;
    bool useBoardSetupWindow = false;
    double qmlRot = 0.0;
    bool isTcpHub = false;
    QStringList pkgArgs;
    QString pkgDesc = "";
    QStringList pkgDescTests;
    QString xmlCodePath = "";
    QString vescPort = "";
    int canFwd = -1;
    QString getMcConfPath = "";
    QString setMcConfPath = "";
    QString getAppConfPath = "";
    QString setAppConfPath = "";
    QString getCustomConfPath = "";
    QString setCustomConfPath = "";
    QSize qmlWindowSize = QSize(-1, -1);
    QString lispPath = "";
    bool reduceLisp = false;
    bool eraseLisp = false;
    QString firmwarePath = "";
    bool uploadBootloaderBuiltin = false;
    bool queryDeviceFwParams = false;
    QString fwPackIn = "";
    QString fwPackOut = "";
    QString fileForSdIn = "";
    QString fileForSdOut = "";
    QString lispPackIn = "";
    QString lispPackOut = "";
    bool bridgeAppData = false;
    bool offscreen = false;
    bool downloadPackageArchive = false;
    QString lispAiCheckPath = "";
    QString lispAiPromptArgs = "";
    QString lispAiSearchQuery = "";
    QString lispAiRunArgs = "";
    QString lispAiLogArg = "";
    QString helpSearchQuery = "";
    QString helpAskQuestion = "";

    // Arguments can be hard-coded in a build like this:
//    qmlWindowSize = QSize(400, 800);
//    loadQmlVesc = true;
//    retryConn = true;

    for (int i = 0;i < args.size();i++) {
        // Skip the program argument
        if (i == 0) {
            continue;
        }

        QString str = args.at(i);

        // Skip path argument
        if (i >= args.size() && args.size() >= 3) {
            break;
        }

        bool dash = str.startsWith("-") && !str.startsWith("--");
        bool found = false;

        if ((dash && str.contains('h')) || str == "--help") {
            showHelp();
            return 0;
        }

        if (str == "--about") {
            qDebug() << Utility::aboutText();
            return 0;
        }

        if (str == "--version") {
            qDebug() << Utility::versionText();
            return 0;
        }

        if (str == "--tcpServer") {
            if ((i + 1) < args.size()) {
                i++;
                tcpPort = args.at(i).toInt();
                useTcp = true;
                found = true;
            }
        }

        if (str == "--retryConn") {
            retryConn = true;
            found = true;
        }

        if (str == "--loadQml") {
            if ((i + 1) < args.size()) {
                i++;
                loadQml = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No path to qml UI file";
                return 1;
            }
        }

        if (str == "--loadQmlVesc") {
            loadQmlVesc = true;
            found = true;
        }

        if (str == "--qmlAutoConn") {
            qmlAutoConn = true;
            found = true;
        }

        if (str == "--qmlFullscreen") {
            qmlFullscreen = true;
            found = true;
        }

        if (str == "--qmlOtherScreen") {
            qmlOtherScreen = true;
            found = true;
        }

        if (str == "--useMobileUi") {
            useMobileUi = true;
            found = true;
        }

        if (str == "--useBoardSetupWindow") {
            useBoardSetupWindow = true;
            found = true;
        }

        if (str.startsWith("-qmljsdebugger")) {
            found = true;
        }

        if (str == "--qmlRotation") {
            if ((i + 1) < args.size()) {
                i++;
                qmlRot = args.at(i).toDouble();
                found = true;
            } else {
                i++;
                qCritical() << "No rotation specified";
                return 1;
            }
        }

        if (str == "--qmlWindowSize") {
            if ((i + 1) < args.size()) {
                i++;
                auto p = args.at(i).split(":");
                if (p.size() == 2) {
                    qmlWindowSize.setWidth(p.at(0).toInt());
                    qmlWindowSize.setHeight(p.at(1).toInt());
                } else {
                    qCritical() << "Invalid size specified";
                    return 1;
                }

                found = true;
            } else {
                i++;
                qCritical() << "No size specified";
                return 1;
            }
        }

        if (str == "--tcpHub") {
            if ((i + 1) < args.size()) {
                i++;
                tcpPort = args.at(i).toInt();
                isTcpHub = true;
                found = true;
            }
        }

        if (str == "--buildPkg") {
            if ((i + 1) < args.size()) {
                i++;
                pkgArgs = args.at(i).split(":");
                found = true;
            }
        }

        if (str == "--buildPkgFromDesc") {
            if ((i + 1) < args.size()) {
                i++;
                pkgDesc = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No path to qml file";
                return 1;
            }
        }

        if (str == "--testPkgDesc") {
            if ((i + 1) < args.size()) {
                i++;
                pkgDescTests.append(args.at(i));
                found = true;
            }
        }

        if (str == "--xmlConfToCode") {
            if ((i + 1) < args.size()) {
                i++;
                xmlCodePath = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No path to xml file";
                return 1;
            }
        }

        if (str == "--vescPort") {
            if ((i + 1) < args.size()) {
                i++;
                vescPort = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No port specified";
                return 1;
            }
        }

        if (str == "--canFwd") {
            if ((i + 1) < args.size()) {
                i++;
                canFwd = args.at(i).toInt(),
                found = true;
            } else {
                i++;
                qCritical() << "No can id specified";
                return 1;
            }
        }

        if (str == "--getMcConf") {
            if ((i + 1) < args.size()) {
                i++;
                getMcConfPath = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No path specified";
                return 1;
            }
        }

        if (str == "--setMcConf") {
            if ((i + 1) < args.size()) {
                i++;
                setMcConfPath = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No path specified";
                return 1;
            }
        }

        if (str == "--getAppConf") {
            if ((i + 1) < args.size()) {
                i++;
                getAppConfPath = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No path specified";
                return 1;
            }
        }

        if (str == "--setAppConf") {
            if ((i + 1) < args.size()) {
                i++;
                setAppConfPath = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No path specified";
                return 1;
            }
        }

        if (str == "--getCustomConf") {
            if ((i + 1) < args.size()) {
                i++;
                getCustomConfPath = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No path specified";
                return 1;
            }
        }

        if (str == "--setCustomConf") {
            if ((i + 1) < args.size()) {
                i++;
                setCustomConfPath = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No path specified";
                return 1;
            }
        }

        if (str == "--uploadLisp") {
            if ((i + 1) < args.size()) {
                i++;
                lispPath = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No path specified";
                return 1;
            }
        }

        if (str == "--reduceLisp") {
            reduceLisp = true;
            found = true;
        }

        if (str == "--eraseLisp") {
            eraseLisp = true;
            found = true;
        }

        if (str == "--uploadFirmware") {
            if ((i + 1) < args.size()) {
                i++;
                firmwarePath = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No path specified";
                return 1;
            }
        }

        if (str == "--uploadBootloaderBuiltin") {
            uploadBootloaderBuiltin = true;
            found = true;
        }

        if (str == "--queryDeviceFwParams") {
            queryDeviceFwParams = true;
            found = true;
        }

        if (str == "--debugOutFile") {
            if ((i + 1) < args.size()) {
                i++;
                if (!m_debug_msg_file.isOpen()) {
                    m_debug_msg_file.setFileName(args.at(i));
                    if (m_debug_msg_file.open(QIODevice::WriteOnly | QIODevice::Text)) {
                        qInstallMessageHandler(myMessageOutput);
                    }
                }
                found = true;
            } else {
                i++;
                qCritical() << "No path specified";
                return 1;
            }
        }

        if (str == "--writeFileToSdCard") {
            if ((i + 1) < args.size()) {
                i++;
                auto p = args.at(i).split(":");
                if (p.size() == 2) {
                    fileForSdIn = p.at(0);
                    fileForSdOut = p.at(1);
                } else {
                    qCritical() << "Invalid paths specified";
                    return 1;
                }

                found = true;
            } else {
                i++;
                qCritical() << "No paths specified";
                return 1;
            }
        }

        if (str == "--packFirmware") {
            if ((i + 1) < args.size()) {
                i++;
                auto p = args.at(i).split(":");
                if (p.size() == 2) {
                    fwPackIn = p.at(0);
                    fwPackOut = p.at(1);
                } else {
                    qCritical() << "Invalid paths specified";
                    return 1;
                }

                found = true;
            } else {
                i++;
                qCritical() << "No paths specified";
                return 1;
            }
        }

        if (str == "--packLisp") {
            if ((i + 1) < args.size()) {
                i++;
                auto p = args.at(i).split(":");
                if (p.size() == 2) {
                    lispPackIn = p.at(0);
                    lispPackOut = p.at(1);
                } else {
                    qCritical() << "Invalid paths specified";
                    return 1;
                }

                found = true;
            } else {
                i++;
                qCritical() << "No paths specified";
                return 1;
            }
        }

        if (str == "--bridgeAppData") {
            bridgeAppData = true;
            found = true;
        }

        if (str == "--offscreen") {
            offscreen = true;
            found = true;
        }

        if (str == "--downloadPackageArchive") {
            downloadPackageArchive = true;
            found = true;
        }

        if (str == "--lispAiCheck" || str == "--lispAiPrompt" || str == "--lispAiSearch" || str == "--lispAiRun" ||
                str == "--lispAiLog" || str == "--helpSearch" || str == "--helpAsk") {
            if ((i + 1) < args.size()) {
                i++;
                QMap<QString, QString*> targets = {{"--lispAiCheck", &lispAiCheckPath},
                                                   {"--lispAiPrompt", &lispAiPromptArgs},
                                                   {"--lispAiSearch", &lispAiSearchQuery},
                                                   {"--lispAiRun", &lispAiRunArgs},
                                                   {"--lispAiLog", &lispAiLogArg},
                                                   {"--helpSearch", &helpSearchQuery},
                                                   {"--helpAsk", &helpAskQuestion}};
                *targets.value(str) = args.at(i);
                found = true;
            } else {
                i++;
                qCritical() << "No argument specified";
                return 1;
            }
        }

        if (!found) {
            if (dash) {
                qCritical() << "At least one of the flags is invalid:" << str;
            } else {
                qCritical() << "Invalid option:" << str;
            }

            showHelp();
            return 1;
        }
    }

    if (downloadPackageArchive) {
        QCoreApplication appTmp(argc, argv);
        CodeLoader loader;
        qDebug() << "Downloading package archive...";
        loader.downloadPackageArchive();
        qDebug() << "Package archive downloaded!";
    }

    if (!lispAiLogArg.isEmpty()) {
        QCoreApplication appTmp(argc, argv);
        QTextStream out(stdout);
        if (lispAiLogArg == "on" || lispAiLogArg == "off") {
            LispAiLog::setEnabled(lispAiLogArg == "on");
        } else if (lispAiLogArg == "clear") {
            LispAiLog::clear();
        } else if (lispAiLogArg.startsWith("zip:")) {
            if (!LispAiLog::exportZip(lispAiLogArg.mid(4))) {
                qCritical() << "Could not write" << lispAiLogArg.mid(4);
                return 1;
            }
        } else if (lispAiLogArg != "status") {
            qCritical() << "Unknown argument" << lispAiLogArg;
            return 1;
        }
        qint64 bytes = 0;
        const int num = LispAiLog::count(&bytes);
        out << "The log is " << (LispAiLog::enabled() ? "on" : "off") << ". " << num << " files with "
            << QString::number(double(bytes) / (1024.0 * 1024.0), 'f', 2) << " MB in " << LispAiLog::dir() << "\n";
        return 0;
    }

    if (!helpSearchQuery.isEmpty() || !helpAskQuestion.isEmpty()) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        QApplication appTmp(argc, argv);
        QTextStream out(stdout);
        VescInterface vesc;
        Utility::configLoadLatest(&vesc);
        KnowledgeBase kb;
        kb.read();
        HelpSearch search;
        search.build(kb, &vesc);

        if (!helpSearchQuery.isEmpty()) {
            // Several can be on a line each
            const QStringList queries = helpSearchQuery.split('\n', Qt::SkipEmptyParts);
            for (const auto &query: queries) {
                if (queries.size() > 1) {
                    out << "# " << query << "\n";
                }
                if (query.startsWith("find:")) {
                    // find:question|words|questions before it is what the model gets for a question
                    QVector<HelpSearch::Turn> earlier;
                    if (query.count('|') > 1) {
                        earlier.append({query.section('|', 2, 2), QString()});
                        if (query.count('|') > 2) {
                            earlier.append({query.section('|', 3), QString()});
                        }
                    }
                    for (const auto &i: search.find(query.section('|', 0, 0).mid(5), query.section('|', 1, 1), HelpSearch::maxTexts, earlier)) {
                        out << i.section << "\t" << i.title << "\t" << i.link << "\n";
                    }
                    continue;
                }
                if (query.startsWith("changes:")) {
                    for (const auto &i: search.searchChanges(query.mid(8), 10)) {
                        out << i.place << "\t" << i.title << "\t" << i.link << "\n";
                    }
                    continue;
                }
                if (!query.startsWith("related")) {
                    for (const auto &h: search.search(query, 12)) {
                        out << QString::number(h.score, 'f', 2) << "\t" << h.item->section << "\t" << h.item->title << "\t" << h.item->link << "\n";
                    }
                    continue;
                }
                // related10:name is what they are chosen from
                const int num = query.startsWith("related10:") ? 10 : 4;
                const QString name = query.section(':', 1);
                for (auto params: {vesc.mcConfig(), vesc.appConfig(), vesc.infoConfig()}) {
                    if (auto p = params->getParam(name)) {
                        for (const auto &h: search.related(p->longName, HelpDialog::paramLocation(params, name), QTextDocumentFragment::fromHtml(p->description).toPlainText(), num)) {
                            out << QString::number(h.score, 'f', 2) << "\t" << h.item->section << "\t" << h.item->title << "\t" << h.item->link << "\n";
                        }
                        break;
                    }
                }
            }
            return 0;
        }

        // The answers that are given are not asked for
        HelpAsk ask;
        QJsonArray sources;
        QVector<HelpSearch::Turn> conversation;
        QStringList questions = helpAskQuestion.split('\n', Qt::SkipEmptyParts);
        HelpSearch::Item page;
        if (questions.first().startsWith('@')) {
            page.link = questions.takeFirst().mid(1).trimmed();
            if (auto e = kb.entryByLink(QUrl(page.link))) {
                page.title = e->title;
                page.text = e->text;
            }
        }
        while (questions.size() > 1 && questions.at(1).startsWith('>')) {
            conversation.append({questions.at(0), questions.at(1).mid(1).trimmed()});
            questions.remove(0, 2);
        }
        if (questions.isEmpty()) {
            qCritical() << "No question";
            return 1;
        }
        QObject::connect(&ask, &HelpAsk::sources, &appTmp, [&](const QVector<HelpSearch::Item> &items) {
            sources = QJsonArray();
            for (const auto &i: items) {
                sources.append(QJsonArray({i.section, i.title, i.link, i.text}));
            }
        });
        QObject::connect(&ask, &HelpAsk::finished, &appTmp, [&](QString text, QString error) {
            out << QJsonDocument(QJsonObject({{"question", questions.first()}, {"sources", sources}, {"answer", text},
                                              {"words", ask.words()}, {"error", error}})).toJson(QJsonDocument::Compact) << "\n";
            out.flush();
            conversation.append({questions.takeFirst(), text});
            QTimer::singleShot(0, &appTmp, [&]() {
                if (questions.isEmpty()) {
                    appTmp.quit();
                } else {
                    ask.ask(questions.first(), &search, conversation, page);
                }
            });
        });
        ask.ask(questions.first(), &search, conversation, page);
        return appTmp.exec();
    }

    if (!lispAiCheckPath.isEmpty() || !lispAiPromptArgs.isEmpty() || !lispAiSearchQuery.isEmpty() ||
            !lispAiRunArgs.isEmpty()) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        QApplication appTmp(argc, argv);
        QTextStream out(stdout);
        QString platform = qEnvironmentVariable("LISPAI_PLATFORM");
        QString firmware = qEnvironmentVariable("LISPAI_FIRMWARE");

        if (!lispAiSearchQuery.isEmpty()) {
            auto &index = LispAiIndex::instance();
            out << index.size() << " pieces\n";
            const QStringList kinds = {"function", "section", "example", "glossary"};
            for (int k = 0; k < kinds.size(); k++) {
                for (const auto &h: index.search(lispAiSearchQuery, {LispAiIndex::Kind(k)}, 6, platform, firmware,
                                                  qEnvironmentVariable("LISPAI_HARDWARE"))) {
                    out << kinds.at(k) << "\t" << QString::number(h.score, 'f', 2) << "\t" << h.chunk->source
                        << "\t" << h.chunk->name << "\n";
                }
            }
            return 0;
        }

        if (!lispAiCheckPath.isEmpty()) {
            // The platform and firmware of the target can follow the path, as in file.lisp:ESC:6.05
            auto p = lispAiCheckPath.split(":");
            QFile f(p.value(0));
            if (!f.open(QIODevice::ReadOnly)) {
                qCritical() << "Could not open" << p.value(0);
                return 1;
            }

            bool error = false;
            QString code = QString::fromUtf8(f.readAll());

            // file.lisp::trial or file.lisp:scenario.json:trial prints what the code does when it runs. The task can
            // follow, as in file.lisp::trial:hillhold.
            if (p.value(2) == "trial") {
                QFile fs(p.value(1));
                QJsonObject scenario = fs.open(QIODevice::ReadOnly) ?
                            QJsonDocument::fromJson(fs.readAll()).object() : LispAiTrial::defaultScenario(code, p.value(3));
                LispAiTrial trial;
                LispAiTrial::Result r;
                QObject::connect(&trial, &LispAiTrial::finished, [&](LispAiTrial::Result res) {
                    r = res;
                    appTmp.quit();
                });
                if (!trial.start(code, scenario)) {
                    return 1;
                }
                appTmp.exec();
                out << QJsonDocument(QJsonObject({{"events", r.events}, {"errors", QJsonArray::fromStringList(r.errors)},
                                                  {"problems", QJsonArray::fromStringList(LispAiTrial::problems(r, p.value(3)))},
                                                  {"incomplete", r.incomplete}, {"at_rest", r.drivesAtRest}, {"ran", r.ran}})).toJson(QJsonDocument::Compact);
                return 0;
            }

            // file.lisp::apply:code.lisp prints the file with the code at the place that is marked in it
            if (p.value(2) == "apply") {
                QFile c(p.value(3));
                if (!c.open(QIODevice::ReadOnly)) {
                    qCritical() << "Could not open" << p.value(3);
                    return 1;
                }
                QString where;
                auto edit = LispAiEdit::fromMarked(code);
                out << edit.applied(edit.parts(QString::fromUtf8(c.readAll()), &where));
                qDebug().noquote() << where;
                return 0;
            }

            // file.lisp::fix prints the code with its brackets and function bodies fixed instead
            if (p.value(2) == "fix") {
                QString fixed = LispAiCheck::fixBrackets(code);
                fixed = LispAiCheck::fixCalls(LispAiCheck::fixNames(LispAiCheck::fixBodies(fixed), platform, firmware), QString());
                out << fixed;
                return fixed.isEmpty() ? 1 : 0;
            }

            // answer.txt::c prints the LispBM of an answer with code in C, as it is made for the request in the file
            // that can follow
            if (p.value(2) == "c") {
                QFile r(p.value(3));
                QString reason;
                QStringList params;
                const QString name = LispAiCheck::requestedFunction(r.open(QIODevice::ReadOnly) ?
                                                                        QString::fromUtf8(r.readAll()) : QString(),
                                                                    QString(), &params);
                out << LispAiCheck::translateC(code, name, params, &reason);
                if (!reason.isEmpty()) {
                    qCritical().noquote() << reason;
                }
                return reason.isEmpty() ? 0 : 1;
            }

            QString imported = LispAiCheck::importedCode(code, QFileInfo(f).absolutePath());
            for (const auto &i: LispAiCheck::check(code, imported, p.value(1), p.value(2))) {
                out << i.line << "\t" << (i.error ? "error" : "warning") << "\t" << i.text << "\n";
                error = error || i.error;
            }
            return error ? 1 : 0;
        }

        auto p = (lispAiRunArgs.isEmpty() ? lispAiPromptArgs : lispAiRunArgs).split(":");
        auto readFile = [](const QString &path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        };

        if (!lispAiRunArgs.isEmpty() && p.value(0) == "raw") {
            // raw:requestFile:systemFile sends only those two to the model, for trying another way to ask it
            LispAiClient client;
            QString text;
            QObject::connect(&client, &LispAiClient::finished, [&](QString answer, QString error) {
                text = answer;
                if (!error.isEmpty()) {
                    qCritical().noquote() << error;
                }
                appTmp.quit();
            });
            client.chat(QJsonArray({QJsonObject({{"role", "system"}, {"content", readFile(p.value(2))}}),
                                    QJsonObject({{"role", "user"}, {"content", readFile(p.value(1))}})}));
            appTmp.exec();
            out << QJsonDocument(QJsonObject({{"text", text}})).toJson();
            return text.isEmpty() ? 1 : 0;
        }

        if (!lispAiRunArgs.isEmpty()) {
            // A whole conversation with the server of the settings or of LISPAI_URL, for evaluating models
            const LispAiTask task = LispAiPrompt::task(p.value(0));
            if (task.id.isEmpty()) {
                qCritical() << "Unknown task" << p.value(0);
                return 1;
            }

            // The request file can hold a conversation, with each further request below a line that starts with ---.
            // After the dashes can be what the user did before that request: insert for the Insert button, which
            // puts the code of the last answer in the file and selects it, or the path of the file as it is then,
            // with the place marked. retry asks the request before again, with the text below it as what the user
            // says is wrong with the answer.
            QStringList requests = {QString()};
            QStringList steps = {QString()};
            for (const auto &line: readFile(p.value(1)).split('\n')) {
                if (line.startsWith("---")) {
                    requests.append(QString());
                    steps.append(line.mid(3).trimmed());
                } else {
                    requests.last() += line + "\n";
                }
            }
            int requestNow = 0;
            QJsonArray answers;

            QString request = requests.first().trimmed();
            QString code = readFile(p.value(2));
            // The file in the editor and the place in it
            LispAiEdit here = LispAiEdit::fromMarked(code);
            const QString dir = QFileInfo(p.value(2)).absolutePath();
            QString target;
            if (!platform.isEmpty()) {
                // As the panel names the controller that is connected, such as hardware Minim
                const QString hardware = qEnvironmentVariable("LISPAI_HARDWARE");
                target = (platform == "ESC" ? QString("VESC motor controller (ESC)") : "VESC " + platform) +
                         (hardware.isEmpty() ? QString() : ", hardware " + hardware) +
                         (firmware.isEmpty() ? QString() : ", firmware " + firmware);
            }

            LispAiConversation conv;
            QJsonArray turns;
            QJsonObject result;
            int exitCode = 1;
            QElapsedTimer timer;
            timer.start();

            QObject::connect(&conv, &LispAiConversation::status, [](QString s) { qDebug().noquote() << s; });
            QObject::connect(&conv, &LispAiConversation::answered,
                             [&](LispAiConversation::Answer a) {
                const auto &issues = a.issues;
                const QString &c = a.code;
                QJsonArray is;
                int errors = 0;
                int warnings = 0;
                for (const auto &i: issues) {
                    is.append(QJsonObject({{"line", i.line}, {"error", i.error}, {"text", i.text}}));
                    (i.error ? errors : warnings)++;
                }
                turns.append(QJsonObject({{"text", a.text}, {"code", c}, {"issues", is}, {"tried", a.tried},
                                          {"from_c", a.fromC}, {"replaced", a.replaced}, {"c", a.c}}));
                if (!a.fixing) {
                    result["final_code"] = c;
                    result["errors"] = errors;
                    result["warnings"] = warnings;
                    result["fix_attempts"] = a.attempt;
                    result["tried"] = a.tried;
                    result["final_file"] = a.file;
                    result["where"] = a.where;
                    exitCode = (errors == 0 && (!c.isEmpty() || !task.writesCode)) ? 0 : 1;
                    // inserted is the file after the Insert button
                    answers.append(QJsonObject({{"request", requests.at(requestNow).trimmed()}, {"text", a.text},
                                                {"code", c}, {"file", a.file}, {"where", a.where}, {"errors", errors},
                                                {"issues", is}, {"fix_attempts", a.attempt}, {"tried", a.tried},
                                                {"inserted", c.isEmpty() ? QString() : here.applied(here.parts(c))}}));
                    requestNow++;
                    if (requestNow >= requests.size()) {
                        appTmp.quit();
                        return;
                    }

                    const QString step = steps.at(requestNow);
                    if (step == "retry") {
                        conv.retry(requests.at(requestNow).trimmed());
                        return;
                    }
                    if (step == "insert" && !c.isEmpty()) {
                        // As the panel does it, with the largest part of the new code selected
                        const auto parts = here.parts(c);
                        int from = 0;
                        int to = 0;
                        int moved = 0;
                        for (const auto &part: parts) {
                            if (part.text.size() > to - from) {
                                from = part.from + moved;
                                to = from + part.text.size();
                            }
                            moved += part.text.size() - (part.to - part.from);
                        }
                        here = LispAiEdit(here.applied(parts), from, to);
                    } else if (step != "insert" && !step.isEmpty()) {
                        here = LispAiEdit::fromMarked(readFile(step));
                    }
                    conv.followUp(requests.at(requestNow).trimmed(), here, LispAiCheck::importedCode(here.file, dir));
                }
            });
            QObject::connect(&conv, &LispAiConversation::failed, [&](QString text, QString error) {
                turns.append(QJsonObject({{"text", text}}));
                result["error"] = error;
                exitCode = 1;
                appTmp.quit();
            });

            // The file to explain, or the one that the code goes in, with the place marked
            LispAiEdit edit = here;
            if (!edit.hasSelection() && task.usesCode) {
                edit = LispAiEdit();
                code = here.file;
            } else {
                code.clear();
            }
            conv.start(task, request, code, edit,
                       LispAiCheck::importedCode(code + edit.file, dir), target, platform, firmware);
            appTmp.exec();

            result["task"] = task.id;
            result["request"] = request;
            result["answers"] = answers;
            result["turns"] = turns;
            result["seconds"] = timer.elapsed() / 1000.0;
            out << QJsonDocument(result).toJson();
            return exitCode;
        }

        for (const auto &task: LispAiPrompt::tasks()) {
            if (task.id == p.value(0)) {
                QStringList docs;
                QString code = readFile(p.value(2));
                LispAiEdit edit = LispAiEdit::fromMarked(code);
                if (!edit.hasSelection() && task.usesCode) {
                    edit = LispAiEdit();
                } else {
                    code.clear();
                }
                QString request = readFile(p.value(1));
                auto t = LispAiPrompt::taskFor(task, request, edit);
                qDebug() << "Task:" << t.id;
                const QString hardware = qEnvironmentVariable("LISPAI_HARDWARE");
                bool inC = LispAiConversation::cPrograms() &&
                        LispAiPrompt::asksForCProgram(t, request, code, edit);
                QString user = LispAiPrompt::userMessage(t, request, code, edit,
                                                         hardware.isEmpty() ? QString() : "hardware " + hardware, platform,
                                                         firmware,
                                                         LispAiConversation::budget(), &docs,
                                                         LispAiCheck::importedCode(code + edit.file,
                                                             QFileInfo(p.value(2)).absolutePath()), QString(), &inC);
                const QString system = inC ? LispAiPrompt::cProgramSystemPrompt() :
                                             LispAiPrompt::systemPrompt(edit.isInside() && task.writesCode,
                                                                        !task.writesCode);
                QJsonArray messages = {QJsonObject({{"role", "system"}, {"content", system}}),
                                       QJsonObject({{"role", "user"}, {"content", user}})};
                out << QJsonDocument(messages).toJson();
                if (LispAiConversation::cFunctions() && LispAiPrompt::asksForFunction(t, request, edit)) {
                    // What follows when the answer to the messages above only calculates
                    QStringList params;
                    const QString name = LispAiCheck::requestedFunction(request, QString(), &params);
                    qDebug().noquote() << "Asked for in C too:" << LispAiPrompt::cSystemPrompt() << "\n" <<
                                          LispAiPrompt::cMessage(request, name, params);
                }
                qDebug() << "Reference:" << docs.join(", ");
                return 0;
            }
        }

        qCritical() << "Unknown task" << p.value(0);
        return 1;
    }

    if (!xmlCodePath.isEmpty()) {
        ConfigParams conf;
        if (!conf.loadParamsXml(xmlCodePath)) {
            qCritical() << "Could not parse XML-file" << xmlCodePath;
            return 1;
        }

        QString nameConfig = "device_config";
        if (conf.hasParam("config_name") && conf.getParam("config_name")->type == CFG_T_QSTRING) {
            nameConfig = conf.getParamQString("config_name");
        }

        QFileInfo fi(xmlCodePath);
        xmlCodePath.chop(fi.fileName().length());
        QString pathDefines = xmlCodePath + "conf_default.h";
        QString pathParser = xmlCodePath + "confparser.c";
        QString pathCompressed = xmlCodePath + "confxml.c";

        bool ok = true;
        ok = Utility::createCompressedConfigC(&conf, nameConfig, pathCompressed) && ok;
        ok = Utility::createParamParserC(&conf, nameConfig, pathParser) && ok;
        ok = conf.saveCDefines(pathDefines, true) && ok;

        if (ok) {
            qDebug() << "Done!";
            return 0;
        } else {
            qCritical() << "Errors while generating files.";
            return 2;
        }
    }

    if (!fwPackIn.isEmpty()) {
        if (!fwPackIn.endsWith(".bin", Qt::CaseInsensitive)) {
            qWarning() << "Warning: Unexpected file extension for a firmware-file.";
        }

        QFile fIn(fwPackIn);
        if (!fIn.open(QIODevice::ReadOnly)) {
            qWarning() << QString("Could not open %1 for reading.").arg(fwPackIn);
            return 1;
        }

        QByteArray newFirmware = Utility::removeFirmwareHeader(fIn.readAll());
        fIn.close();

        QFile fOut(fwPackOut);
        if (!fOut.open(QIODevice::WriteOnly)) {
            qWarning() << QString("Could not open %1 for writing.").arg(fwPackOut);
            return 1;
        }

        int szTot = newFirmware.size();

        bool useHeatshrink = false;
        if (szTot > 393208 && szTot < 700000) { // If fw is much larger it is probably for the esp32
            useHeatshrink = true;
            qDebug() << "Firmware is big, using heatshrink compression library";
            int szOld = szTot;
            HeatshrinkIf hs;
            newFirmware = hs.encode(newFirmware);
            szTot = newFirmware.size();
            qDebug() << "New size:" << szTot << "(" << 100.0 * (double)szTot / (double)szOld << "%)";

            if (szTot > 393208) {
                qWarning() << "Firmware too big" <<
                            "The firmware you are trying to upload is too large for the bootloader even after compression.";
                return -1;
            }
        }

        if (szTot > 8000000) {
            qWarning() << "Firmware too big" <<
                        "The firmware you are trying to upload is unreasonably "
                        "large, most likely it is an invalid file";
            return -2;
        }

        quint16 crc = Packet::crc16((const unsigned char*)newFirmware.constData(),
                                    uint32_t(newFirmware.size()));
        VByteArray sizeCrc;
        if (useHeatshrink) {
            uint32_t szShift = 0xCC;
            szShift <<= 24;
            szShift |= szTot;
            sizeCrc.vbAppendUint32(szShift);
        } else {
            sizeCrc.vbAppendUint32(szTot);
        }
        sizeCrc.vbAppendUint16(crc);
        newFirmware.prepend(sizeCrc);
        fOut.write(newFirmware);
        fOut.close();

        qDebug() << "Done!";
        return 0;
    }

    if (!lispPackIn.isEmpty()) {
        if (!lispPackIn.endsWith(".lbm", Qt::CaseInsensitive)
                && !lispPackIn.endsWith(".lisp", Qt::CaseInsensitive)) {
            qWarning() << "Warning: Unexpected file extension for a LispBM file.";
        }

        QFile fIn(lispPackIn);
        if (!fIn.open(QIODevice::ReadOnly)) {
            qWarning() << QString("Could not open %1 for reading.").arg(lispPackIn);
            return 1;
        }

        QFile fOut(lispPackOut);
        if (!fOut.open(QIODevice::WriteOnly)) {
            qWarning() << QString("Could not open %1 for writing.").arg(lispPackOut);
            return 1;
        }

        CodeLoader loader;
        QFileInfo fi(fIn);
        VByteArray vb = loader.lispPackImports(fIn.readAll(), fi.canonicalPath(), reduceLisp);
        fIn.close();

        quint16 crc = Packet::crc16((const unsigned char*)vb.constData(), uint32_t(vb.size()));
        VByteArray data;
        data.vbAppendUint32(vb.size() - 2);
        data.vbAppendUint16(crc);
        data.append(vb);

        fOut.write(data);
        fOut.close();

        qDebug() << "Done!";
        return 0;
    }

    if (!pkgArgs.isEmpty()) {
        if (pkgArgs.size() < 4) {
            qWarning() << "Invalid arguments";
            return 1;
        }

        CodeLoader loader;
        QString pkgPath = pkgArgs.at(0);
        lispPath = pkgArgs.at(1);
        QString qmlPath = pkgArgs.at(2);
        bool isFullscreen = pkgArgs.at(3).toInt();

        QString mdPath;
        QString name;

        VescPackage pkg;

        if (pkgArgs.size() >= 6) {
            mdPath = pkgArgs.at(4);
            name = pkgArgs.at(5);

            QFile f(mdPath);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                qWarning() << "Could not open markdown file.";
                return 1;
            }

            QString desc = QString::fromUtf8(f.readAll());
            f.close();

            pkg.name = name;
            pkg.description_md = desc;
            pkg.description = Utility::md2html(desc);
        } else {
            QFile f(pkgPath);
            if (!f.open(QIODevice::ReadOnly)) {
                qWarning() << QString("Could not open %1 for reading.").arg(pkgPath);
                return 1;
            }

            pkg = loader.unpackVescPackage(f.readAll());
            f.close();

            qDebug() << "Opened package" << pkg.name;
        }

        if (!lispPath.isEmpty()) {
            QFile f(lispPath);
            if (!f.open(QIODevice::ReadOnly)) {
                qWarning() << "Could not open LispBM file for reading.";
                return 1;
            }

            QFileInfo fi(f);
            pkg.lispData = loader.lispPackImports(f.readAll(), fi.canonicalPath(), reduceLisp);
            // Empty array means an error. Otherwise, CodeLoader.lispPackImports() always returns data.
            if (pkg.lispData.isEmpty()) {
                qWarning() << "Errors when processing LispBM imports.";
                return 1;
            }
            f.close();

            qDebug() << "Read LispBM script done";
        }

        if (!qmlPath.isEmpty()) {
            QFile f(qmlPath);
            if (!f.open(QIODevice::ReadOnly)) {
                qWarning() << "Could not open qml file for reading.";
                return 1;
            }

            pkg.qmlFile = f.readAll();
            pkg.qmlIsFullscreen =isFullscreen;
            f.close();

            qDebug() << "Read qml script done";
        }

        QFile file(pkgPath);
        if (!file.open(QIODevice::WriteOnly)) {
            qWarning() << QString("Could not open %1 for writing.").arg(pkgPath);
            return 1;
        }

        file.write(loader.packVescPackage(pkg));
        file.close();

        const int flashBlockSize = 128 * 1024;

        if (!pkg.qmlFile.isEmpty()) {
            int compressedQmlSize = loader.qmlCompress(pkg.qmlFile).size();
            qDebug().noquote() << QString("Compressed QML size : %1 / %2 bytes (%3%)")
                        .arg(compressedQmlSize).arg(flashBlockSize)
                        .arg(100.0 * compressedQmlSize / flashBlockSize, 0, 'f', 1);
        }

        if (!pkg.lispData.isEmpty()) {
            int lispSize = pkg.lispData.size();
            qDebug().noquote() << QString("Lisp data size      : %1 / %2 bytes (%3%)")
                        .arg(lispSize).arg(flashBlockSize)
                        .arg(100.0 * lispSize / flashBlockSize, 0, 'f', 1);
        }

        qDebug() << "Package Saved!";
        return 0;
    }

    double scale = set.value("app_scale_factor", 1.0).toDouble();

#ifdef Q_OS_ANDROID
    scale = 1.0;
#endif

    if (scale > 1.01 || scale < 0.99) {
        qputenv("QT_SCALE_FACTOR", QString::number(scale).toLocal8Bit());
    }
#endif

    // The 3D views are OpenGL widgets, and a window cannot mix them with QML drawn by another graphics API
#if (defined(Q_OS_WIN) || defined(Q_OS_MACOS)) && QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif

    QCoreApplication *app;

#ifdef USE_MOBILE
    QApplication *a = new QApplication(argc, argv);
    app = a;

    addFonts();

    QmlUi *qml = new QmlUi;
    qml->startQmlUi();

    // As background running is allowed, make sure to not update the GUI when
    // running in the background.
    QObject::connect(a, &QApplication::applicationStateChanged, [&qml](Qt::ApplicationState state) {
        if(state == Qt::ApplicationHidden) {
            qml->setVisible(false);
        } else {
            qml->setVisible(true);
        }
    });
#else
    VescInterface *vesc = nullptr;
    TcpHub *tcpHub = nullptr;
    MainWindow *w = nullptr;
    BoardSetupWindow *bw = nullptr;
    QmlUi *qmlUi = nullptr;
    QString qmlStr;

    bool serialAutoconnect = vescPort.isEmpty();

    QTimer connTimer;
    connTimer.setInterval(1000);
    QObject::connect(&connTimer, &QTimer::timeout, [&]() {
        if (!vesc->isPortConnected()) {
            if (qmlUi != nullptr) {
                qmlUi->clearQmlCache();

                QTimer::singleShot(10, [&]() {
                    qmlUi->emitReloadCustomGui("qrc:/res/qml/DynamicLoader.qml");
                });
            }

            bool ok = false;
            if (serialAutoconnect) {
                ok = vesc->autoconnect();
            } else {
                ok = vesc->connectSerial(vescPort);
            }

            if (ok) {
                qDebug() << "Connected";
            } else {
                qDebug() << "Could not connect";

                if (!retryConn) {
                    qApp->quit();
                }
            }
        }
    });

    bool isMcConf = !getMcConfPath.isEmpty() || !setMcConfPath.isEmpty();
    bool isAppConf = !getAppConfPath.isEmpty() || !setAppConfPath.isEmpty();
    bool isCustomConf = !getCustomConfPath.isEmpty() || !setCustomConfPath.isEmpty();

    if (isMcConf || isAppConf || isCustomConf || !lispPath.isEmpty() ||
            eraseLisp || !firmwarePath.isEmpty() || uploadBootloaderBuiltin ||
            queryDeviceFwParams || !fileForSdIn.isEmpty() || bridgeAppData) {
        if (offscreen) {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
        app = new QCoreApplication(argc, argv);
        vesc = new VescInterface;
        vesc->setBlockFwSwap(true);
        vesc->setIgnoreCustomConfigs(!isCustomConf);
        vesc->setShowFwUpdateAvailable(false);

        vesc->fwConfig()->loadParamsXml(Utility::configPath("fw.xml"));
        Utility::configLoadLatest(vesc);

        if (bridgeAppData) {
            QObject::connect(vesc->commands(), &Commands::customAppDataReceived, [] (QByteArray data) {
                fprintf(stdout, "%s", data.constData());
                fflush(stdout);
            });
        }

        QObject::connect(vesc, &VescInterface::statusMessage, [firmwarePath]
                         (const QString &msg, bool isGood) {
            if (isGood) {
                qDebug() << msg;
            } else {
                // Firmware upload tends to end with a serial port error when jumping to the bootloader, do not print it
                if (firmwarePath.isEmpty() || !msg.startsWith("Serial port error")) {
                    qWarning() << msg;
                }
            }
        });

        QObject::connect(vesc, &VescInterface::messageDialog, []
                         (const QString &title, const QString &msg, bool isGood, bool richText) {
            (void)richText;
            if (isGood) {
                qDebug() << title << ":" << msg;
            } else {
                qWarning() << title << ":" << msg;
            }
        });

        QObject::connect(vesc, &VescInterface::fwUploadStatus, []
                         (const QString &status, double progress, bool isOngoing) {
            (void)status;
            (void)isOngoing;

            static double progress_last = 0.0;
            progress *= 100.0;

            if (progress < progress_last) {
                progress_last = 0.0;
            }

            if (progress > 0.5 && (progress - progress_last) >= 1.0) {
                fprintf(stderr, "%s", QString("\rUpload progress: %1%").arg(floor(progress)).toLatin1().data());
                progress_last = progress;
            }
        });

        QObject::connect(vesc->commands(), &Commands::fileProgress, []
                         (int32_t prog, int32_t tot, double percentage, double bytesPerSec) {
            (void)prog;
            (void)tot;

            fprintf(stderr, "%s", QString("\rUpload progress: %1% (%2 kbps)").
                    arg(floor(percentage)).arg(bytesPerSec / 1024).toLatin1().data());
        });

        QTimer::singleShot(10, [&]() {
            int exitCode = 0;
            bool ok = false;
            if (serialAutoconnect) {
                ok = vesc->autoconnect();
            } else {
                ok = vesc->connectSerial(vescPort);
                if (ok) {
                    ok = Utility::waitSignal(vesc, SIGNAL(fwRxChanged(bool, bool)), 1000);
                    if (!ok) {
                        qWarning() << "Could not read firmware version";
                    }
                }
            }

            if (ok) {
                qDebug() << "Connected";
                Utility::sleepWithEventLoop(100);

                if (canFwd >= 0) {
                    vesc->commands()->setSendCan(true, canFwd);
                } else if (!serialAutoconnect) {
                    //Ensure we talk to the USB connected Vesc, if no CAN id was specified and we are not autoconnecting
                    //If autoconnecting then we will use the last CAN id in settings
                    vesc->commands()->setSendCan(false, 0);
                }

                if (vesc->commands()->getSendCan()) {
                    qDebug() << "Sending to CAN ID" << vesc->commands()->getCanSendId();
                }

                CodeLoader loader;
                loader.setVesc(vesc);

                if (eraseLisp) {
                    if (loader.lispErase(16)) {
                        qDebug() << "LispBM erase OK!";
                    } else {
                        qWarning() << "Could not erase LispBM";
                        exitCode = -10;
                    }
                }

                if (!lispPath.isEmpty()) {
                    QFile f(lispPath);
                    if (f.open(QIODevice::ReadOnly)) {
                        QFileInfo fi(f);
                        VByteArray lispData = loader.lispPackImports(f.readAll(), fi.canonicalPath(), reduceLisp);
                        f.close();

                        if (!lispData.isEmpty()) {
                            bool ok = loader.lispErase(lispData.size() + 100);
                            if (ok) {
                                ok = loader.lispUpload(lispData);
                            } else {
                                qWarning() << "Could not erase LispBM";
                                exitCode = -10;
                            }
                            if (ok) {
                                qDebug() << "LispBM upload OK!";
                                vesc->commands()->lispSetRunning(1);
                                Utility::sleepWithEventLoop(100);
                            } else {
                                qWarning() << "Could not upload LispBM";
                                exitCode = -11;
                            }
                        } else {
                            qWarning() << "Empty or invalid LispBM file.";
                            exitCode = -12;
                        }
                    } else {
                        qWarning() << "Could not open LispBM file for reading.";
                        exitCode = -13;
                    }
                }

                if (!fileForSdIn.isEmpty()) {
                    QFile f(fileForSdIn);
                    QFileInfo fi(f);
                    if (f.open(QIODevice::ReadOnly)) {
                        QFileInfo fi(f);
                        vesc->commands()->fileBlockMkdir(fileForSdOut);
                        QString target = fileForSdOut + "/" + fi.fileName();
                        if (vesc->commands()->fileBlockWrite(target.replace("//", "/"), f.readAll())) {
                            qDebug() << "Done!";
                        } else {
                            qWarning() << "Could not write file";
                            exitCode = -51;
                        }

                        f.close();
                    } else {
                        qWarning() << "Could not open file for reading.";
                        exitCode = -50;
                    }
                }

                if (isMcConf || isAppConf || isCustomConf || queryDeviceFwParams) {
                    bool res = vesc->customConfigRxDone();
                    if (!res) {
                        res = Utility::waitSignal(vesc, SIGNAL(customConfigLoadDone()), 4000);
                    }

                    if (res) {
                        if (isMcConf) {
                            ConfigParams *p = vesc->mcConfig();
                            vesc->commands()->getMcconf();
                            res = Utility::waitSignal(p, SIGNAL(updated()), 4000);

                            if (res) {
                                if (!setMcConfPath.isEmpty()) {
                                    res = p->loadXml(setMcConfPath, "MCConfiguration");

                                    if (res) {
                                        vesc->commands()->setMcconf(false);
                                        res = Utility::waitSignal(vesc->commands(), SIGNAL(ackReceived(QString)), 4000);

                                        if (res) {
                                            qDebug() << "Wrote XML from" << setMcConfPath;
                                        } else {
                                            qWarning() << "Could not write config";
                                            exitCode = -4;
                                        }
                                    } else {
                                        qWarning() << "Could not load XML from" << setMcConfPath;
                                        exitCode = -3;
                                    }
                                } else {
                                    res = p->saveXml(getMcConfPath, "MCConfiguration");

                                    if (res) {
                                        qDebug() << "Saved XML to" << getMcConfPath;
                                    } else {
                                        qWarning() << "Could not save XML";
                                        exitCode = -3;
                                    }
                                }
                            } else {
                                qWarning() << "Could not load config";
                                exitCode = -2;
                            }
                        }

                        if (isAppConf) {
                            ConfigParams *p = vesc->appConfig();
                            vesc->commands()->getAppConf();
                            res = Utility::waitSignal(p, SIGNAL(updated()), 4000);

                            if (res) {
                                if (!setAppConfPath.isEmpty()) {
                                    res = p->loadXml(setAppConfPath, "APPConfiguration");

                                    if (res) {
                                        vesc->commands()->setAppConf();
                                        res = Utility::waitSignal(vesc->commands(), SIGNAL(ackReceived(QString)), 4000);

                                        if (res) {
                                            qDebug() << "Wrote XML from" << setAppConfPath;
                                        } else {
                                            qWarning() << "Could not write config";
                                            exitCode = -4;
                                        }
                                    } else {
                                        qWarning() << "Could not load XML from" << setAppConfPath;
                                        exitCode = -3;
                                    }
                                } else {
                                    res = p->saveXml(getAppConfPath, "APPConfiguration");

                                    if (res) {
                                        qDebug() << "Saved XML to" << getAppConfPath;
                                    } else {
                                        qWarning() << "Could not save XML";
                                        exitCode = -3;
                                    }
                                }
                            } else {
                                qWarning() << "Could not load config";
                                exitCode = -2;
                            }
                        }

                        if (isCustomConf) {
                            ConfigParams *p = vesc->customConfig(0);
                            vesc->commands()->customConfigGet(0, false);
                            res = Utility::waitSignal(p, SIGNAL(updated()), 4000);

                            if (res) {
                                if (!setCustomConfPath.isEmpty()) {
                                    res = p->loadXml(setCustomConfPath, "CustomConfiguration");

                                    if (res) {
                                        vesc->commands()->customConfigSet(0, p);
                                        res = Utility::waitSignal(vesc->commands(), SIGNAL(ackReceived(QString)), 4000);

                                        if (res) {
                                            qDebug() << "Wrote XML from" << setCustomConfPath;
                                        } else {
                                            qWarning() << "Could not write config";
                                            exitCode = -4;
                                        }
                                    } else {
                                        qWarning() << "Could not load XML from" << setCustomConfPath;
                                        exitCode = -3;
                                    }
                                } else {
                                    res = p->saveXml(getCustomConfPath, "CustomConfiguration");

                                    if (res) {
                                        qDebug() << "Saved XML to" << getCustomConfPath;
                                    } else {
                                        qWarning() << "Could not save XML";
                                        exitCode = -3;
                                    }
                                }
                            } else {
                                qWarning() << "Could not load config";
                                exitCode = -2;
                            }
                        }
                    } else {
                        qWarning() << "Could not load config";
                        exitCode = -1;
                    }
                }

                if (queryDeviceFwParams) {
                    FW_RX_PARAMS params;
                    Utility::getFwVersionBlocking(vesc, &params);

                    QString fwStr;
                    QString strUuid = Utility::uuid2Str(params.uuid, true);

                    if (params.major >= 0) {
                        fwStr = QString("FW: V%1.%2").arg(params.major).arg(params.minor, 2, 10, QLatin1Char('0'));
                        if (!params.fwName.isEmpty()) {
                            fwStr += " (" + params.fwName + ")";
                        }

                        if (!params.hw.isEmpty()) {
                            fwStr += ", Hw: " + params.hw;
                        }

                        if (!strUuid.isEmpty()) {
                            fwStr += ", UUID: " + strUuid;
                        }

                        fwStr += ", isTestFw: " + QString::number(params.isTestFw);
                        fwStr += ", hwType: " + params.hwTypeStr();
                        fwStr += ", hwConfCrc: " + QString::number(params.hwConfCrc);
                        fwStr += ", lbmBcVersion: " + QString::number(params.lbmBcVersion);
                    }
                    qInfo() << fwStr;
                }

                if (uploadBootloaderBuiltin) {
                    FW_RX_PARAMS params = vesc->getLastFwRxParams();
                    QString path = "";

                    switch (params.hwType) {
                    case HW_TYPE_VESC:
                        path = "://res/bootloaders/generic.bin";
                        break;

                    case HW_TYPE_VESC_BMS:
                        path = "://res/bootloaders_bms/generic.bin";
                        break;

                    case HW_TYPE_CUSTOM_MODULE:
                        QByteArray endEsp;
                        endEsp.append('\0');
                        endEsp.append('\0');
                        endEsp.append('\0');
                        endEsp.append('\0');

                        if (!params.uuid.endsWith(endEsp)) {
                            if (params.hw == "hm1") {
                                path = "://res/bootloaders_bms/generic.bin";
                            } else {
                                path = "://res/bootloaders_custom_module/stm32g431/stm32g431.bin";
                            }
                        }
                        break;
                    }

                    if (!path.isEmpty()) {
                        QFile f(path);
                        if (f.open(QIODevice::ReadOnly)) {
                            auto fwData = f.readAll();
                            qDebug() << "Erasing old bootloader...";
                            if (vesc->fwUpload(fwData, true, false, false)) {
                                fprintf(stderr, "\r\n");
                                qDebug() << "Bootloader upload OK!";
                            } else {
                                qWarning() << "Bootloader upload failed.";
                                exitCode = -20;
                            }
                        } else {
                            qWarning() << "Could not open bootloader file for reading.";
                            exitCode = -21;
                        }
                    } else {
                        qWarning() << "No included bootloader found.";
                        exitCode = -30;
                    }
                }

                if (!firmwarePath.isEmpty()) {
                    QFile f(firmwarePath);
                    if (f.open(QIODevice::ReadOnly)) {
                        auto fwData = f.readAll();
                        qDebug() << "Erasing firmware buffer...";
                        if (vesc->fwUpload(fwData, false, false, false)) {
                            fprintf(stderr, "\r\n");
                            qDebug() << "Firmware upload OK!";
                        } else {
                            qWarning() << "Firmware upload failed.";
                            exitCode = -20;
                        }
                    } else {
                        qWarning() << "Could not open firmware file for reading.";
                        exitCode = -21;
                    }
                }
            } else {
                qWarning() << "Could not connect";
                exitCode = -1;
            }

            if (!bridgeAppData) {
                qApp->exit(exitCode);
            }
        });
    } else if (!pkgDesc.isEmpty()) {
        app = new QCoreApplication(argc, argv);

        QTimer::singleShot(10, [pkgDesc, &pkgDescTests, reduceLisp]() {
            CodeLoader loader;
            VescPackage pkg;

            if (loader.createPackageFromDescription(pkgDesc, &pkg, reduceLisp)) {
                int retCode = 0;

                if (!pkgDescTests.isEmpty()) {
                    qDebug() << "== Running isCompatible with testPkgDesc tests ==";
                }

                foreach (auto str, pkgDescTests) {
                    auto args = str.split(":");
                    // hwtype:hwname:optfwname
                    if (args.size() >= 2) {
                        FW_RX_PARAMS rxp;

                        if (args.at(0).toLower() == "vesc") {
                            rxp.hwType = HW_TYPE_VESC;
                        } else if (args.at(0).toLower() == "vesc bms") {
                            rxp.hwType = HW_TYPE_VESC_BMS;
                        } else {
                            rxp.hwType = HW_TYPE_CUSTOM_MODULE;
                        }

                        rxp.hw = args.at(1);

                        if (args.size() >= 3) {
                            rxp.fwName = args.at(2);
                        }

                        bool runOk = false;
                        bool isCompatibleRes = CodeLoader::shouldShowPackageFromRxp(pkg, rxp, &runOk);

                        if (!runOk) {
                            retCode = 1;
                            break;
                        }

                        qDebug() << str << "=>" <<
                            "HW Type:" << rxp.hwTypeStr() <<
                            "HW Name:" << rxp.hw <<
                            "FW Name:" << rxp.fwName <<
                            "isCompatible() =>" << isCompatibleRes;
                    } else {
                        qWarning() << "Invalid package test" << str;
                    }
                }

                qApp->exit(retCode);
            } else {
                qWarning() << "Could not save package.";
                qApp->exit(1);
            }
        });
    } else if (useTcp) {
        if (offscreen) {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
        app = new QCoreApplication(argc, argv);
        vesc = new VescInterface;
        vesc->fwConfig()->loadParamsXml(Utility::configPath("fw.xml"));
        Utility::configLoadLatest(vesc);

        QTimer::singleShot(10, [&]() {
            if (vesc->tcpServerStart(tcpPort)) {
                connTimer.start();
            } else {
                qCritical() << "Could not start TCP server on port" << tcpPort;
                qApp->quit();
            }
        });

        QObject::connect(vesc, &VescInterface::statusMessage, [&](QString msg, bool isGood) {
            if (isGood) {
                qDebug() << msg;
            } else  {
                qWarning() << msg;
            }
        });
    } else if (isTcpHub) {
        if (offscreen) {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
        app = new QCoreApplication(argc, argv);
        tcpHub = new TcpHub;
        if (tcpHub->start(tcpPort)) {
            qDebug() << "TcpHub started";
        } else {
            qCritical() << "Could not start TcpHub on port" << tcpPort;
            qApp->quit();
        }
    } else if (downloadPackageArchive) {
        return 0;
    } else {
        QApplication *a = new QApplication(argc, argv);
        app = a;

#ifdef Q_OS_WIN
        WinTouchpad::install();
#endif

        addFonts();

        // The desktop UI is one dark frame with the page as a panel in it, so its surfaces are a step
        // darker than the ones of the mobile UI, which a loaded QML UI uses too
        if (!useMobileUi && loadQml.isEmpty() && !loadQmlVesc) {
            Utility::setAppQColor("darkBackground", isDark ? QColor(25,24,28) : QColor(250,250,251));
            Utility::setAppQColor("normalBackground", isDark ? QColor(34,33,38) : QColor(255,255,255));
            Utility::setAppQColor("cardBackground", Utility::getAppQColor("normalBackground"));
            Utility::setAppQColor("lightBackground", isDark ? QColor(45,44,50) : QColor(239,239,242));
            Utility::setAppQColor("raisedBackground", Utility::getAppQColor("lightBackground"));
            Utility::setAppQColor("lightestBackground", isDark ? QColor(58,57,64) : QColor(226,226,231));
            Utility::setAppQColor("plotBackground", Utility::getAppQColor("wellBackground"));
            Utility::setAppQColor("titleText", isDark ? QColor(244,244,245) : QColor(17,17,20));
            Utility::setAppQColor("lightText", isDark ? QColor(200,199,205) : QColor(51,51,58));
            Utility::setAppQColor("disabledText", isDark ? QColor(104,103,111) : QColor(154,154,163));
            Utility::setAppQColor("plot_graph5", isDark ? QColor(210,210,127) : QColor(170,160,40));
            Utility::setAppQColor("plot_graph11", isDark ? QColor(250,250,200) : QColor(51,51,58));
            // Opaque, so that the corners of a rounded border do not overlap darker: accentEdge over raisedBackground,
            // warningEdge over cardBackground
            Utility::setAppQColor("accentEdge", isDark ? QColor(152,69,41) : QColor(235,152,123));
            Utility::setAppQColor("warningEdge", isDark ? QColor(82,65,41) : QColor(242,225,196));

            // The colors of VESC Tool before the visual update: neutral greys and a blue accent
            if (set.value("classicColors", false).toBool()) {
                if (isDark) {
                    Utility::setAppQColor("frameBackground", QColor(30,30,30));
                    Utility::setAppQColor("wellBackground", QColor(36,36,36));
                    Utility::setAppQColor("plotBackground", QColor(36,36,36));
                    Utility::setAppQColor("darkBackground", QColor(40,40,40));
                    Utility::setAppQColor("normalBackground", QColor(48,48,48));
                    Utility::setAppQColor("cardBackground", QColor(48,48,48));
                    Utility::setAppQColor("lightBackground", QColor(62,62,62));
                    Utility::setAppQColor("raisedBackground", QColor(62,62,62));
                    Utility::setAppQColor("lightestBackground", QColor(78,78,78));
                    Utility::setAppQColor("lightText", QColor(230,230,230));
                }
                QColor accent = isDark ? QColor(0,161,221) : QColor(0,114,178);
                Utility::setAppQColor("accent", accent);
                Utility::setAppQColor("accentFill", QColor(0,107,153));
                Utility::setAppQColor("accentDim", QColor(accent.red(), accent.green(), accent.blue(), 40));
                Utility::setAppQColor("accentEdge", isDark ? QColor(28,116,149) : QColor(108,170,205));
                Utility::setAppQColor("accentText", isDark ? QColor(92,200,240) : QColor(0,90,150));
                qputenv("QT_QUICK_CONTROLS_MATERIAL_ACCENT", accent.name().toLatin1());
            }
        }
        // The same for the lines of the style sheet. A border lies half on its own surface and half on the one
        // around it: line for a key or step on a card, a field on a card, a card on the page and the page on the
        // frame, lineStrong on a raised surface, a card and a well
        Utility::setAppQColor("lineKey", isDark ? QColor(55,54,58) : QColor(224,224,225));
        Utility::setAppQColor("lineField", isDark ? QColor(43,42,46) : QColor(225,225,226));
        Utility::setAppQColor("lineCard", isDark ? QColor(46,45,49) : QColor(229,229,229));
        Utility::setAppQColor("lineFrame", isDark ? QColor(37,36,40) : QColor(219,219,221));
        Utility::setAppQColor("lineStrongSolid", isDark ? QColor(78,77,82) : QColor(192,192,195));
        Utility::setAppQColor("lineStrongCard", isDark ? QColor(69,68,72) : QColor(205,205,205));
        Utility::setAppQColor("lineStrongWell", isDark ? QColor(55,54,58) : QColor(194,194,196));
        Utility::setAppQColor("gaugeBackground", isDark ? QColor(6,6,8) : Utility::getAppQColor("wellBackground"));

        // Style
        QStyle *myStyle = new Style_tweaks("Fusion");
        a->setStyle(myStyle);
        // Otherwise the standard palette and the window frame follow the system appearance
        a->styleHints()->setColorScheme(isDark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);

        QPalette palette;
        palette.setColor(QPalette::Window, Utility::getAppQColor("darkBackground"));
        palette.setColor(QPalette::WindowText, Utility::getAppQColor("lightText"));
        palette.setColor(QPalette::Base, Utility::getAppQColor("wellBackground"));
        palette.setColor(QPalette::AlternateBase, Utility::getAppQColor("cardBackground"));
        palette.setColor(QPalette::ToolTipBase, Utility::getAppQColor("raisedBackground"));
        palette.setColor(QPalette::ToolTipText, Utility::getAppQColor("titleText"));
        palette.setColor(QPalette::Text, Utility::getAppQColor("titleText"));
        palette.setColor(QPalette::PlaceholderText, Utility::getAppQColor("mutedText"));
        palette.setColor(QPalette::Dark, Utility::getAppQColor("frameBackground"));
        palette.setColor(QPalette::Shadow, Utility::getAppQColor("frameBackground"));
        palette.setColor(QPalette::Button, Utility::getAppQColor("raisedBackground"));
        palette.setColor(QPalette::ButtonText, Utility::getAppQColor("titleText"));
        palette.setColor(QPalette::Highlight, Utility::getAppQColor("midAccent"));
        palette.setColor(QPalette::HighlightedText, Utility::getAppQColor("white"));
        palette.setColor(QPalette::Link, Utility::getAppQColor("infoText"));
        palette.setColor(QPalette::LinkVisited, Utility::getAppQColor("infoText"));
        for (QPalette::ColorRole role: {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::HighlightedText}) {
            palette.setColor(QPalette::Disabled, role, Utility::getAppQColor("disabledText"));
        }
        qApp->setPalette(palette);

        // The style sheet names the app colors and the theme icons with an at sign
        QFile styleFile(":/res/style.qss");
        styleFile.open(QIODevice::ReadOnly);
        QString style = styleFile.readAll();
        style.replace("@icons", Utility::getThemePath() + "desktop/icons");
        QRegularExpression colorName("@(\\w+)");
        for (auto m = colorName.match(style);m.hasMatch();m = colorName.match(style)) {
            style.replace(m.capturedStart(), m.capturedLength(), Utility::getAppHexColor(m.captured(1)));
        }
        qApp->setStyleSheet(style);

        // Register this to not stop on the import statement when reusing components
        // from the mobile UI. In the mobile UI these are provided as singletons, whereas
        // in the desktop GUI they are provided as context properties.
        qmlRegisterType<VescInterface>("Vedder.vesc.vescinterface", 1, 0, "VescIf2");
        qmlRegisterType<Utility>("Vedder.vesc.utility", 1, 0, "Utility2");

        if (!loadQml.isEmpty() || loadQmlVesc) {
            vesc = new VescInterface;
            vesc->fwConfig()->loadParamsXml(Utility::configPath("fw.xml"));
            Utility::configLoadLatest(vesc);

            if (loadQmlVesc) {
                QObject::connect(vesc, &VescInterface::qmlLoadDone, [&]() {
                    if (vesc->qmlAppLoaded()) {
                        qmlStr = vesc->qmlApp();
                    } else if (vesc->qmlHwLoaded()) {
                        qmlStr = vesc->qmlHw();
                    } else {
                        qmlStr = "";
                    }

                    qmlUi->clearQmlCache();

                    QTimer::singleShot(10, [&]() {
                        qmlUi->emitReloadCustomGui("qrc:/res/qml/DynamicLoader.qml");
                    });

                    QTimer::singleShot(1000, [&]() {
                        qmlUi->emitReloadQml(qmlStr);
                    });
                });

                connTimer.start();
            } else {
                QFile qmlFile(loadQml);
                if (qmlFile.exists() && qmlFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    QFileInfo fi(loadQml);

                    qmlStr = QString::fromUtf8(qmlFile.readAll());
                    qmlFile.close();

                    qmlStr.prepend("import \"qrc:/mobile\";");
                    qmlStr.prepend("import Vedder.vesc.vescinterface 1.0;");
                    qmlStr.prepend("import \"file:/" + fi.canonicalPath() + "\";");

                    QTimer::singleShot(10, [&]() {
                        qmlUi->emitReloadCustomGui("qrc:/res/qml/DynamicLoader.qml");
                    });

                    QTimer::singleShot(1000, [&]() {
                        qmlUi->emitReloadQml(qmlStr);
                        if (qmlAutoConn) {
                            connTimer.start();
                        }
                    });
                } else {
                    qCritical() << "Could not open" << loadQml;
                    delete app;
                    delete vesc;
                    return -1;
                }
            }

            qmlUi = new QmlUi;
            qmlUi->startCustomGui(vesc, "qrc:/res/qml/MainLoader.qml",
                                  qmlWindowSize.width(), qmlWindowSize.height());

            if (qmlFullscreen) {
                qmlUi->emitToggleFullscreen();
            }

            if (qmlOtherScreen) {
                qmlUi->emitMoveToOtherScreen();
            }

            qmlUi->emitRotateScreen(qmlRot);

            QObject::connect(vesc, &VescInterface::statusMessage, [&](QString msg, bool isGood) {
                if (isGood) {
                    qDebug() << msg;
                } else  {
                    qWarning() << msg;
                }
            });
        } else if (useMobileUi) {
            qmlUi = new QmlUi;
            qmlUi->startQmlUi();
        } else if (useBoardSetupWindow){
            bw = new BoardSetupWindow;
            bw->show();
        } else {
            QPixmapCache::setCacheLimit(256000);
            w = new MainWindow;
            w->show();
        }
    }
#endif
#ifdef Q_OS_IOS
    SetIosParams();
#endif

    int res = app->exec();

#ifdef USE_MOBILE
    delete qml;
#else
    if (vesc) {
        delete vesc;
    }

    if (tcpHub) {
        delete tcpHub;
    }

    if (w) {
        delete w;
    }

    if (qmlUi) {
        delete qmlUi;
    }
#endif

    delete app;

    if (m_debug_msg_file.isOpen()) {
        m_debug_msg_file.close();
    }

    return res;
}

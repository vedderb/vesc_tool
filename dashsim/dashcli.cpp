/*
    Copyright 2026 Benjamin Vedder	benjamin@vedder.se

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

#include "dashcli.h"
#include "dashsim.h"
#include "codeloader.h"
#include "mobile/qmlui.h"
#include "tcpserversimple.h"
#include "utility.h"
#include "vescinterface.h"
#include "virtualvesc.h"
#include <QApplication>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <clocale>
#include <cmath>
#include <iostream>

namespace {
struct Action {
    double time;
    QString name, arg;
    QString dir; // That the paths are from
    QPointer<QLocalSocket> client; // Gets the answer
};

QString printed; // Since the last answer to a client

void out(double time, const QString &text)
{
    const QStringList lines = text.split('\n', Qt::SkipEmptyParts);
    for (const QString &line: lines) {
        const QString str = QString("[%1] %2\n").arg(time, 7, 'f', 3).arg(line);
        printf("%s", str.toUtf8().constData());
        printed = printed.right(1000000) + str;
    }
    fflush(stdout);
}

QString localName(const QString &name)
{
    return "vesc_tool_sim_" + name;
}

// As it is uploaded by VESC Tool, which by default compiles the functions to bytecode
QByteArray readCode(const QString &path, bool reduce, bool compile)
{
    CodeLoader loader;
    QByteArray res;
    QFile file(path);
    if (path.endsWith(".vescpkg", Qt::CaseInsensitive)) {
        res = loader.unpackVescPackageFromPath(path).lispData;
    } else if (path.endsWith(".bin") && file.open(QIODevice::ReadOnly)) {
        return file.readAll(); // As it is on a device
    } else if (file.open(QIODevice::ReadOnly)) {
        res = loader.lispPackImports(file.readAll(), QFileInfo(file).canonicalPath(), reduce);
    }
    return compile && res.size() > 2 ? loader.lispCompile(res) : res;
}

bool savePicture(DashSim *dash, const QString &path)
{
    std::vector<uint32_t> rgb;
    uint32_t frame = 0;
    dash->picture(rgb, &frame);
    const auto &info = DashSim::info(dash->type());
    QImage img(reinterpret_cast<const uchar*>(rgb.data()), info.width, info.height, QImage::Format_RGB32);
    return img.save(path);
}

// As --loadQml does it, and as it is in a package
QString readPage(const QString &path)
{
    if (path.endsWith(".vescpkg", Qt::CaseInsensitive)) {
        return CodeLoader().unpackVescPackageFromPath(path).qmlFile;
    }
    QFile file(path);
    const QString qml = file.open(QIODevice::ReadOnly | QIODevice::Text) ? QString::fromUtf8(file.readAll()) : "";
    return qml.isEmpty() ? qml : "import \"file:/" + QFileInfo(file).canonicalPath() + "\";"
                                 "import Vedder.vesc.vescinterface 1.0;import \"qrc:/mobile\";" + qml;
}

// What DynamicLoader.qml has loaded
QQuickItem *findPage(QmlUi *ui)
{
    auto window = ui->customGuiWindow();
    auto container = window ? window->findChild<QQuickItem*>("container") : nullptr;
    return container ? container->childItems().value(0) : nullptr;
}
}

int DashCli::run(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    if (!qEnvironmentVariableIsSet("QT_QUICK_BACKEND")) {
        qputenv("QT_QUICK_BACKEND", "software"); // Works without a graphical desktop
    }
    QApplication app(argc, argv);
    setlocale(LC_NUMERIC, "C"); // Qt sets the one of the system, which can have a decimal comma

    int typeNow = -1;
    for (auto t: {DashSim::Dash35B, DashSim::Dash35S, DashSim::Dash16}) {
        typeNow = type.toLower() == DashSim::info(t).id ? t : typeNow;
    }
    if (typeNow < 0) {
        fprintf(stderr, "Unknown display %s, use 35b, 35s or 16\n", qPrintable(type));
        return 1;
    }

    // Read everything before the start, so that mistakes show at once
    QList<Action> todo;
    const QStringList names = {"press", "png", "lisp", "load", "gnss", "qmlpng", "qml", "sim", "report", "reset", "quit"};
    // Adds the actions with their time from now, or returns the one that is not understood
    auto addActions = [&](const QStringList &list, double now, const QString &dir) {
        QList<Action> added;
        for (const QString &a: list) {
            bool ok = false;
            const QString text = a.section(':', 1).trimmed();
            Action action = {a.section(':', 0, 0).toDouble(&ok) + now, text.section(' ', 0, 0), text.section(' ', 1), dir, nullptr};
            if (action.name == "press") {
                bool okButton = false, okTime = true;
                int button = action.arg.section(' ', 0, 0).toInt(&okButton);
                if (!action.arg.section(' ', 1).isEmpty()) {
                    action.arg.section(' ', 1).toDouble(&okTime);
                }
                ok = ok && okButton && okTime && button >= 0 && button < DashSim::info(DashSim::Type(typeNow)).buttons;
            } else if (action.name.startsWith("qml")) {
                ok = ok && !loadQml.isEmpty();
            }
            if (!ok || !names.contains(action.name)) {
                return a;
            }
            added.append(action);
        }
        todo += added;
        std::stable_sort(todo.begin(), todo.end(), [](const Action &a, const Action &b) { return a.time < b.time; });
        return QString();
    };
    const QString wrong = addActions(actions, 0.0, "");
    if (!wrong.isEmpty()) {
        fprintf(stderr, "Not understood: --simDo \"%s\"\n", qPrintable(wrong));
        return 1;
    }

    QByteArray code, codeMain;
    for (auto c: {std::make_pair(&lisp, &code), std::make_pair(&lispMain, &codeMain)}) {
        if (!c.first->isEmpty()) {
            *c.second = readCode(*c.first, reduceLisp, compile);
            if (c.second->size() <= 2) {
                fprintf(stderr, "Could not read Lisp code from %s\n", qPrintable(*c.first));
                return 1;
            }
        }
    }

    if (!filesDir.isEmpty() && (typeNow != DashSim::Dash35S || !QFileInfo(filesDir).isDir())) {
        fprintf(stderr, "--simFiles needs the display 35s and a folder that exists\n");
        return 1;
    }

    const QString page = loadQml.isEmpty() ? "" : readPage(loadQml);
    if (page.isEmpty() && !loadQml.isEmpty()) {
        fprintf(stderr, "Could not read a QML page from %s\n", qPrintable(loadQml));
        return 1;
    }

    // The code and settings of the user in VESC Tool are not touched
    QTemporaryDir temp;
    const QString dir = dataDir.isEmpty() ? temp.path() : QFileInfo(dataDir).absoluteFilePath();
    VirtualVesc::setDataDir(dir);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir);

    // The page uses all of VESC Tool, which has a Virtual VESC
    std::unique_ptr<VescInterface> vescIf(page.isEmpty() ? nullptr : new VescInterface);
    std::unique_ptr<VirtualVesc> vescOnly(vescIf ? nullptr : new VirtualVesc);
    VirtualVesc &vesc = vescIf ? *vescIf->virtualVesc() : *vescOnly;
    vesc.dashSelect(typeNow, factoryNew);
    DashSim *dash = vesc.dash();
    if (!filesDir.isEmpty()) {
        dash->setFiles(QFileInfo(filesDir).filesystemAbsoluteFilePath());
    }

    // The time of the chip, which is behind when this computer is too slow. The chip starts at 0 again with new code,
    // and has no time while it is stopped.
    double now = 0.0, chipLast = 0.0;
    QElapsedTimer wall;
    wall.start();
    auto updateTime = [&]() {
        const double chip = dash->time(), step = chip - chipLast, wallStep = wall.restart() * 1e-3;
        now += step > 0.0 ? step : (step < 0.0 || !dash->report().running ? wallStep : 0.0);
        chipLast = chip;
    };

    QObject::connect(&vesc, &VirtualVesc::lispPrint, &app, [&](int canId, const QString &str) {
        out(now, canId == VirtualVesc::DASH_CAN_ID ? str : (canId < 0 ? QString("ESC: ") : QString("CAN ID %1: ").arg(canId)) + str);
    });
    bool echo = true;
    QObject::connect(&vesc, &VirtualVesc::terminalPrint, &app, [&](const QString &str) {
        if (echo) {
            out(now, str);
        }
    });

    TcpServerSimple server;
    if (tcpPort >= 0) {
        if (!server.startServer(tcpPort)) {
            fprintf(stderr, "Could not start the TCP server: %s\n", qPrintable(server.errorString()));
            return 1;
        }
        QObject::connect(&server, &TcpServerSimple::dataRx, &vesc, &VirtualVesc::processData);
        QObject::connect(&vesc, &VirtualVesc::dataToSend, &server, [&](const QByteArray &data) {
            server.sendData(data);
        });
        out(0.0, QString("TCP server on port %1, connect VESC Tool to it").arg(server.lastPort()));
    }

    vesc.start();
    if ((!codeMain.isEmpty() && !vesc.storeLisp(-1, codeMain)) ||
        (!code.isEmpty() && !vesc.storeLisp(VirtualVesc::DASH_CAN_ID, code))) {
        fprintf(stderr, "The code does not fit on the device\n");
        return 1;
    }

    QmlUi ui;
    if (vescIf) {
        QObject::connect(vescIf.get(), &VescInterface::statusMessage, &app, [&](const QString &msg, bool) {
            out(now, "VESC Tool: " + msg);
        });
        QObject::connect(vescIf.get(), &VescInterface::messageDialog, &app, [&](const QString &title, const QString &msg) {
            out(now, "VESC Tool: " + title + ": " + msg);
        });
        addFonts();
        vescIf->fwConfig()->loadParamsXml(Utility::configPath("fw.xml"));
        Utility::configLoadLatest(vescIf.get());
        vescIf->connectVirtual();
        vescIf->commands()->setSendCan(true, VirtualVesc::DASH_CAN_ID);

        // As in main.cpp, for the import statements of the pages
        qmlRegisterType<VescInterface>("Vedder.vesc.vescinterface", 1, 0, "VescIf2");
        qmlRegisterType<Utility>("Vedder.vesc.utility", 1, 0, "Utility2");
        ui.startCustomGui(vescIf.get(), "qrc:/res/qml/MainLoader.qml", qmlSize.width(), qmlSize.height());
        ui.emitReloadCustomGui("qrc:/res/qml/DynamicLoader.qml");
        ui.emitReloadQml(page);
    }

    const double end = time > 0.0 ? time : (tcpPort >= 0 || !serverName.isEmpty() ? INFINITY : 10.0);
    int failed = 0;
    auto result = [&]() {
        const auto report = dash->report();
        return failed > 0 || report.errors > 0 || !report.warnings.empty() ? 2 : 0;
    };
    auto answer = [&](QLocalSocket *client, int code, const QString &text) {
        QDataStream(client) << code << text;
        client->disconnectFromServer();
    };
    QLocalServer local;
    if (!serverName.isEmpty()) {
        const QString name = localName(serverName);
        QLocalSocket other;
        other.connectToServer(name);
        local.setSocketOptions(QLocalServer::UserAccessOption);
        if (other.waitForConnected(500) || (!local.listen(name) && !(QLocalServer::removeServer(name) && local.listen(name)))) {
            fprintf(stderr, "Could not start the server %s, or it runs already\n", qPrintable(serverName));
            return 1;
        }
        QObject::connect(&local, &QLocalServer::newConnection, &app, [&]() {
            auto client = local.nextPendingConnection();
            QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
            QObject::connect(client, &QLocalSocket::readyRead, &app, [&, client]() {
                QDataStream in(client);
                QString dir;
                QStringList list;
                in.startTransaction();
                in >> dir >> list;
                if (!in.commitTransaction()) {
                    return;
                }
                const QString wrong = addActions(list, now, dir);
                if (!wrong.isEmpty()) {
                    answer(client, 1, "Not understood: --simDo \"" + wrong + "\"\n");
                    return;
                }
                // After the last one, with some time for what it prints
                double last = now;
                for (const Action &a: todo) {
                    last = a.dir == dir ? qMax(last, a.time) : last;
                }
                todo.append({last + 0.3, "answer", "", dir, client});
            });
        });
        out(0.0, "Runs until it is stopped, control it with --simTo " + serverName);
    }
    auto problem = [&](const QString &text) {
        failed++;
        out(now, "Problem: " + text);
    };
    auto pagePicture = [&](const QString &path) {
        if (findPage(&ui) && ui.customGuiWindow()->grabWindow().save(path)) {
            out(now, "Saved " + path);
        } else {
            problem("could not save " + path);
        }
    };
    auto pageRun = [&](const QString &code) {
        out(now, code);
        QQuickItem *item = findPage(&ui);
        if (!item) {
            problem("the page is not loaded");
            return;
        }
        QQmlExpression expression(QQmlEngine::contextForObject(item), item, code);
        const QVariant res = expression.evaluate();
        if (expression.hasError()) {
            problem(expression.error().description());
        } else if (res.isValid()) {
            out(now, "> " + res.toString());
        }
    };
    QTimer timer;
    timer.setInterval(2);
    QObject::connect(&timer, &QTimer::timeout, &app, [&]() {
        updateTime();
        while (!todo.isEmpty() && todo.first().time <= now) {
            Action a = todo.takeFirst();
            if (a.name.endsWith("png") || a.name == "load") {
                a.arg = QDir(a.dir).filePath(a.arg);
            }
            if (a.name == "answer") {
                if (a.client) {
                    answer(a.client, result(), printed);
                }
                printed.clear();
            } else if (a.name == "load") {
                const QByteArray code = readCode(a.arg, reduceLisp, compile);
                if (code.size() > 2 && vesc.storeLisp(VirtualVesc::DASH_CAN_ID, code)) {
                    dash->reportReset();
                    failed = 0;
                    out(now, "Runs " + a.arg);
                } else {
                    problem("could not load " + a.arg);
                }
            } else if (a.name == "press") {
                const int button = a.arg.section(' ', 0, 0).toInt();
                const double hold = a.arg.section(' ', 1).isEmpty() ? 0.1 : a.arg.section(' ', 1).toDouble();
                dash->press(button, hold);
                out(now, QString("Button %1 pressed for %2 s").arg(button).arg(hold));
            } else if (a.name == "png") {
                bool ok = savePicture(dash, a.arg);
                failed += !ok;
                out(now, (ok ? "Saved " : "Problem: could not save ") + a.arg);
            } else if (a.name == "qmlpng") {
                // Not from here, as this timer waits while a function of the page does, e.g. to write a file
                QMetaObject::invokeMethod(&app, [&, a]() { pagePicture(a.arg); }, Qt::QueuedConnection);
            } else if (a.name == "qml") {
                QMetaObject::invokeMethod(&app, [&, a]() { pageRun(a.arg); }, Qt::QueuedConnection);
            } else if (a.name == "gnss") {
                vesc.simCmd("gnss " + a.arg);
            } else if (a.name == "lisp") {
                out(now, a.arg);
                dash->eval(a.arg.toUtf8().constData(), false);
            } else if (a.name == "sim") {
                vesc.simCmd(a.arg);
            } else if (a.name == "report") {
                out(now, QString::fromLatin1(dash->reportText().c_str()));
            } else if (a.name == "reset") {
                dash->reportReset();
            } else if (a.name == "quit") {
                app.quit();
                return;
            }
        }
        if (now >= end || dash->report().crashed) {
            app.quit();
        }
    });
    timer.start();
    app.exec();

    if (vescIf && !findPage(&ui)) {
        problem("the page could not be loaded");
    }
    ui.stopCustomGui();
    app.sendPostedEvents(nullptr, QEvent::DeferredDelete); // While what the page uses is still there
    echo = false;
    const int res = result();
    printf("\n%s", dash->reportText().c_str());
    fflush(stdout);
    vesc.resetState();
    return res;
}

int DashCli::send(int argc, char *argv[], const QString &name)
{
    QCoreApplication app(argc, argv);
    QLocalSocket socket;
    socket.connectToServer(localName(name));
    if (!socket.waitForConnected(2000)) {
        fprintf(stderr, "There is no simulation with --simServer %s\n", qPrintable(name));
        return 1;
    }
    QDataStream stream(&socket);
    stream << QDir::currentPath() << actions;

    int code = 0;
    QString text;
    do { // Until the answer is complete, or the simulation ends
        stream.startTransaction();
        stream >> code >> text;
    } while (!stream.commitTransaction() && socket.waitForReadyRead(-1));
    (code == 1 ? std::cerr : std::cout) << text.toStdString();
    return code;
}

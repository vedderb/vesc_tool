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
#include "tcpserversimple.h"
#include "utility.h"
#include "virtualvesc.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <clocale>
#include <cmath>

namespace {
struct Action {
    double time;
    QString name, arg;
};

void out(double time, const QString &text)
{
    const QStringList lines = text.split('\n', Qt::SkipEmptyParts);
    for (const QString &line: lines) {
        printf("[%7.3f] %s\n", time, line.toUtf8().constData());
    }
    fflush(stdout);
}

// As it is uploaded by VESC Tool, which by default compiles the functions to bytecode
QByteArray readCode(const QString &path, bool reduce, bool compile)
{
    CodeLoader loader;
    QByteArray res;
    QFile file(path);
    if (path.endsWith(".vescpkg", Qt::CaseInsensitive)) {
        res = loader.unpackVescPackageFromPath(path).lispData;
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
}

int DashCli::run(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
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
    const QStringList names = {"press", "png", "lisp", "sim", "report", "reset", "quit"};
    for (const QString &a: actions) {
        bool ok = false;
        const QString text = a.section(':', 1).trimmed();
        Action action = {a.section(':', 0, 0).toDouble(&ok), text.section(' ', 0, 0), text.section(' ', 1)};
        if (action.name == "press") {
            bool okButton = false, okTime = true;
            int button = action.arg.section(' ', 0, 0).toInt(&okButton);
            if (!action.arg.section(' ', 1).isEmpty()) {
                action.arg.section(' ', 1).toDouble(&okTime);
            }
            ok = ok && okButton && okTime && button >= 0 && button < DashSim::info(DashSim::Type(typeNow)).buttons;
        }
        if (!ok || !names.contains(action.name)) {
            fprintf(stderr, "Not understood: --simDo \"%s\"\n", qPrintable(a));
            return 1;
        }
        todo.append(action);
    }
    std::stable_sort(todo.begin(), todo.end(), [](const Action &a, const Action &b) { return a.time < b.time; });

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

    // The code and settings of the user in VESC Tool are not touched
    QTemporaryDir temp;
    VirtualVesc::setDataDir(dataDir.isEmpty() ? temp.path() : QFileInfo(dataDir).absoluteFilePath());

    VirtualVesc vesc;
    vesc.dashSelect(typeNow, factoryNew);
    DashSim *dash = vesc.dash();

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

    const double end = time > 0.0 ? time : (tcpPort >= 0 ? INFINITY : 10.0);
    int failed = 0;
    QTimer timer;
    timer.setInterval(2);
    QObject::connect(&timer, &QTimer::timeout, &app, [&]() {
        updateTime();
        while (!todo.isEmpty() && todo.first().time <= now) {
            const Action a = todo.takeFirst();
            if (a.name == "press") {
                const int button = a.arg.section(' ', 0, 0).toInt();
                const double hold = a.arg.section(' ', 1).isEmpty() ? 0.1 : a.arg.section(' ', 1).toDouble();
                dash->press(button, hold);
                out(now, QString("Button %1 pressed for %2 s").arg(button).arg(hold));
            } else if (a.name == "png") {
                bool ok = savePicture(dash, a.arg);
                failed += !ok;
                out(now, (ok ? "Saved " : "Problem: could not save ") + a.arg);
            } else if (a.name == "lisp") {
                out(now, a.arg);
                dash->eval(a.arg.toUtf8().constData(), false);
            } else if (a.name == "sim") {
                vesc.terminalCmd("sim " + a.arg);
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

    echo = false;
    const auto report = dash->report();
    printf("\n%s", dash->reportText().c_str());
    fflush(stdout);
    vesc.resetState();
    return failed > 0 || report.errors > 0 || !report.warnings.empty() ? 2 : 0;
}

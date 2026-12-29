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

#include "dashcheck.h"
#include "dashsim.h"
#include "codeloader.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QProcess>
#include <QRegularExpression>
#include <QThread>
#include <QTimer>

namespace {
// Every button short, double and long, then many of them quickly. A long press of the last one, which can turn the
// display off, comes at the end.
QStringList pressAll(int buttons, double *end)
{
    QStringList res;
    double t = 5.0;
    for (int b = 0;b < buttons;b++) {
        res += {QString("%1:press %2").arg(t).arg(b), QString("%1:sim button %2 double").arg(t + 1.0).arg(b)};
        if (b < buttons - 1) {
            res.append(QString("%1:press %2 1.3").arg(t + 2.0).arg(b));
        }
        t += 4.0;
    }
    uint32_t random = 1;
    for (int i = 0;i < 40;i++) {
        random = random * 1664525 + 1013904223;
        res.append(QString("%1:press %2 0.05").arg(t).arg((random >> 16) % buttons));
        t += 0.3;
    }
    res.append(QString("%1:press %2 1.3").arg(t + 1.0).arg(buttons - 1));
    *end = t + 4.0;
    return res;
}

QString quoted(const QString &arg)
{
    return arg.contains(' ') ? "\"" + arg + "\"" : arg;
}
}

void DashCheck::start(const QString &display, const QString &lisp, const QString &lispMain, const QString &files, const QString &dir,
                      bool quick)
{
    mDir = QDir(dir).absolutePath();
    QDir().mkpath(mDir);
    mStarted = mDone = 0;

    CodeLoader::loadPackageArchiveResource();
    const QString dashEsc = "://vesc_packages/dash_esc/dash_esc.vescpkg";
    const QString esc = lispMain.isEmpty() && QFile::exists(dashEsc) ? dashEsc : lispMain;
    const QStringList withEsc = esc.isEmpty() ? QStringList() : QStringList({"--simLispMain", esc});
    const auto &info = DashSim::info(display == "35s" ? DashSim::Dash35S : (display == "16" ? DashSim::Dash16 : DashSim::Dash35B));

    auto add = [&](const QString &name, const QStringList &args, const QStringList &actions, double time = 20.0) {
        Case c;
        c.name = name;
        c.args = QStringList({"--simDash", display, "--simLisp", lisp, "--simTime", QString::number(time)}) + args;
        c.picture = QString("%1/%2_%3.png").arg(mDir).arg(mCases.size() + 1, 2, 10, QChar('0')).
                arg(QString(name).toLower().replace(QRegularExpression("[^a-z0-9]+"), "_"));
        for (const QString &a: actions + QStringList({QString("%1:png %2").arg(time - 0.5).arg(c.picture)})) {
            c.args += {"--simDo", a};
        }
        mCases.append(c);
    };

    mCases.clear();
    if (quick) {
        QStringList actions = {"0:sim scenario stopgo"};
        for (int b = 0;b < info.buttons;b++) {
            actions.append(QString("%1:press %2 0.15").arg(3 + b).arg(b));
        }
        // Ten seconds are what tells if it is too slow
        add("Trial", withEsc, actions, 11.0);
        startNext();
        return;
    }

    double end = 0.0;
    const QStringList presses = pressAll(info.buttons, &end);
    add("All buttons", withEsc, presses, end);
    mCases.last().dark = true;
    add("Riding", withEsc, {"0:sim scenario stopgo"});
    add("No package on the ESC", {}, {"0:sim scenario stopgo"});
    add("New display with WiFi and BLE on", withEsc + QStringList({"--simNew"}), {});
    add("CAN-bus lost and back", withEsc, {"6:sim can off", "13:sim can on"});
    add("Started before the ESC", withEsc, {"0:sim can off", "8:sim can on"});
    add("No BMS", withEsc, {"0:sim bms off"});
    add("Restart", withEsc, {"8:lisp (reboot)"});
    add("Charging", withEsc, {"0:sim scenario idle", "0:sim set soc 99", "4:sim set charge 8"});
    add("Hot, empty, fast, backwards and a fault", withEsc,
        {"3:sim force temp_fet 100", "4:sim force temp_motor 130", "5:sim force soc 0", "5:sim force voltage 33",
         "7:sim force speed 130", "10:sim force speed -8", "13:sim force speed 0", "13:sim fault 5"});
    if (display == "35s") {
        add("Position lost and back", withEsc, {"2:gnss 59.33 18.07 15 90", "8:gnss off", "14:gnss 59.33 18.08 15 0"});
    }
    if (info.lever) {
        add("Lever", withEsc, {"4:sim lever 50", "6:sim lever 100", "9:sim lever 5", "11:sim lever 0"});
    }
    if (!files.isEmpty()) {
        add("With the memory card", withEsc + QStringList({"--simFiles", files}), {"2:gnss 59.33 18.07 15 90"});
    }

    // Half of the cores, as a display that is slowed down by the others would not show what the code does
    for (int i = 0;i < qMax(1, QThread::idealThreadCount() / 2);i++) {
        startNext();
    }
}

void DashCheck::startNext()
{
#if QT_CONFIG(process) // Not on iOS
    if (mStarted >= mCases.size()) {
        return;
    }
    const int ind = mStarted++;
    const QString program = QCoreApplication::applicationFilePath();
    Case &c = mCases[ind];
    c.command = quoted(program);
    for (const QString &a: std::as_const(c.args)) {
        c.command += " " + quoted(a);
    }

    auto p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    // One that hangs
    QTimer::singleShot(180000, p, &QProcess::kill);
    connect(p, &QProcess::errorOccurred, this, [p](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            emit p->finished(1, QProcess::CrashExit);
        }
    });
    connect(p, &QProcess::finished, this, [this, p, ind](int code, QProcess::ExitStatus status) {
        Case &c = mCases[ind];
        const QString text = c.text = QString::fromUtf8(p->readAll());
        QFile file(QString(c.picture).replace(".png", ".txt"));
        if (file.open(QIODevice::WriteOnly)) {
            file.write((c.command + "\n\n" + text).toUtf8());
        }

        for (const QString &line: text.split('\n')) {
            if (line.startsWith("Problem: ") || (line.contains("Error: ") && c.problems.size() < 3)) {
                c.problems.append(line.trimmed());
            } else if (line.startsWith("Note: ")) {
                c.notes.append(line);
            }
        }
        const QImage img(c.picture);
        const QImage plain = img.scaled(1, 1).scaled(img.size());
        if (status != QProcess::NormalExit || code == 1 || img.isNull()) {
            c.problems.append(tr("The simulation did not run to the end"));
        } else if (!c.dark && text.contains(", backlight 0 %")) {
            c.problems.append(tr("The backlight is off at the end"));
        } else if (!c.dark && img == plain.convertToFormat(img.format())) {
            c.problems.append(tr("The picture is empty at the end"));
        }
        c.done = true;
        mDone++;
        p->deleteLater();
        emit caseDone(ind);
        if (isRunning()) {
            startNext();
        } else {
            emit finished();
        }
    });
    p->start(program, c.args);
#endif
}

int DashCheck::runCli(int argc, char *argv[], const QString &display, const QString &lisp, const QString &lispMain,
                      const QString &files, const QString &dir)
{
    QCoreApplication app(argc, argv);
    DashCheck check;
    int bad = 0;
    QStringList notes;
    connect(&check, &DashCheck::caseDone, &app, [&](int ind) {
        const Case &c = check.cases().at(ind);
        bad += !c.problems.isEmpty();
        notes += c.notes;
        printf("%s %s\n", c.problems.isEmpty() ? "OK     " : "PROBLEM", qPrintable(c.name));
        for (const QString &p: c.problems) {
            printf("        %s\n", qPrintable(p));
        }
        fflush(stdout);
    });
    connect(&check, &DashCheck::finished, &app, &QCoreApplication::quit);
    check.start(display, lisp, lispMain, files, dir);
    app.exec();
    notes.removeDuplicates();
    for (const QString &n: std::as_const(notes)) {
        printf("%s\n", qPrintable(n));
    }
    printf("%d of %d are fine. Look at the pictures in %s, and see the text files there for what was printed.\n",
           int(check.cases().size()) - bad, int(check.cases().size()), qPrintable(QDir(dir).absolutePath()));
    return bad > 0 ? 2 : 0;
}

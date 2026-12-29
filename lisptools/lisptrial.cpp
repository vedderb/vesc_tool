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

#include "lisptrial.h"
#include "codeloader.h"
#include "ctolisp.h"
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <cmath>
#include <cstring>

#ifdef HAS_LISPBM
#include "lispBM/vl_api.h"
#endif

std::atomic<bool> LispTrial::sBusy{false};

LispTrial::LispTrial(QObject *parent) : QObject(parent)
{
    connect(&mTimer, &QTimer::timeout, this, &LispTrial::step);
}

LispTrial::~LispTrial()
{
    stop();
}

bool LispTrial::isAvailable()
{
#ifdef HAS_LISPBM
    return true;
#else
    return false;
#endif
}

const QSet<QString> &LispTrial::functions()
{
    static QSet<QString> names;
#ifdef HAS_LISPBM
    if (names.isEmpty() && !sBusy.exchange(true)) {
        LispTrial t;
        if (t.initRuntime()) {
            vl5_api.names(&names, [](void *res, const char *name) { static_cast<QSet<QString>*>(res)->insert(name); });
        }
        sBusy = false;
    }
#else
    // Without LispBM those that the documentation does not have
    names = {"disp-orientation", "disp-set-bl", "exp", "foc-set-fw-override", "hide-trapped-error", "img-render-jpg", "is-inf",
             "is-nan", "me-defun", "me-defunret", "me-loopfor", "me-loopforeach", "me-looprange", "me-loopwhile", "prof-result",
             "prof-trig", "random", "reset-timeout", "seed", "set-eval-quota", "set-insert", "set-union", "show-trapped-error"};
#endif
    return names;
}

static bool readsThrottle(const QString &code)
{
    static const QRegularExpression throttleRx("\\(get-(adc|adc-decoded|ppm)\\b");
    return code.contains(throttleRx);
}

QJsonObject LispTrial::defaultScenario(const QString &code, const QString &taskId, bool limits)
{
    auto points = [](std::initializer_list<double> v) {
        QJsonArray res;
        for (auto it = v.begin(); it != v.end(); it += 2) {
            res.append(QJsonArray({*it, *(it + 1)}));
        }
        return res;
    };

    QJsonObject signal = {
        {"adc0", points({0.0, 0.8, 0.3, 0.8, 1.0, 3.0, 1.5, 3.0, 1.8, 0.8})},
        {"adc-decoded0", points({0.0, 0.0, 0.3, 0.0, 1.0, 1.0, 1.5, 1.0, 1.8, 0.0})},
        {"adc1", points({0.0, 0.8, 0.3, 0.8, 1.0, 3.0, 1.5, 3.0, 1.8, 0.8})},
        {"adc-decoded1", points({0.0, 0.0, 0.3, 0.0, 1.0, 1.0, 1.5, 1.0, 1.8, 0.0})},
        {"ppm", points({0.0, 0.0, 0.3, 0.0, 1.0, 1.0, 1.4, 1.0, 1.8, -1.0, 2.1, -1.0, 2.2, 0.0})},
        {"temp-fet", points({0.0, 35.0, 0.4, 35.0, 1.4, 105.0, 2.2, 35.0})},
        {"temp-mot", points({0.0, 45.0, 0.4, 45.0, 1.4, 125.0, 2.2, 45.0})},
        {"vin", points({0.0, 50.4, 0.4, 50.4, 1.0, 30.0, 1.6, 52.0, 2.2, 50.4})},
        {"speed", points({0.0, 0.0, 0.4, 0.0, 1.5, 8.0, 2.2, 0.0})},
        {"rpm", points({0.0, 0.0, 0.4, 0.0, 1.5, 9000.0, 2.2, 0.0})},
        {"gpio", points({0.0, 1.0, 0.5, 1.0, 0.51, 0.0, 0.7, 0.0, 0.71, 1.0})}, // A button that pulls it down
        {"duty", points({0.0, 0.0, 0.4, 0.0, 1.5, 0.7, 2.2, 0.0})},
        {"current", points({0.0, 0.0, 0.4, 0.0, 1.0, 40.0, 1.6, -10.0, 2.2, 0.0})},
        {"current-in", points({0.0, 0.0, 0.4, 0.0, 1.0, 15.0, 1.6, -5.0, 2.2, 0.0})}};

    limits = limits && readsThrottle(code) && code.contains("(gpio-read");
    if (limits) {
        signal["gpio"] = points({0.0, 1.0, 0.08, 1.0, 0.09, 0.0, 0.24, 0.0, 0.25, 1.0, 0.5, 1.0, 0.51, 0.0, 0.7, 0.0,
                                 0.71, 1.0});
    }

    // The value is 50 as a byte, and 257 in both byte orders for code that reads larger numbers, as those often come
    // in small steps.
    static const QRegularExpression large("bufget-[iu](16|24|32)");
    const QString data = code.contains(large) ? "0101000000000000" : "3264000000000000";
    // Frames with the IDs that are written in hexadecimal, as IDs of CAN usually are
    QJsonArray frames;
    static const QRegularExpression hex("(?<![\\w-])0x([0-9A-Fa-f]{1,8})(?![0-9A-Fa-f])");
    auto it = hex.globalMatch(code);
    while (it.hasNext() && frames.size() < 5) {
        double id = it.next().captured(1).toUInt(nullptr, 16);
        if (id > 0 && id < 0x20000000) {
            frames.append(QJsonObject({{id < 0x800 ? "sid" : "eid", id}, {"from", 0.2}, {"to", 1.5}, {"every", 0.1},
                                       {"data", data}}));
        }
    }

    // The vehicle stops after 2.2 seconds, and holding can start some time after that
    return {{"seconds", taskId == "hillhold" ? 4.0 : 2.5}, {"signals", signal}, {"frames", frames}, {"limits", limits}};
}

// The frequency that a servo is used with
static bool isServo(double freq)
{
    return freq >= 40.0 && freq <= 60.0;
}

static QString servoPulse(double freq)
{
    const double ms = 1000.0 / freq;
    return QObject::tr("At %1 Hz a period is %2 ms, so a pulse of ms is the duty cycle (/ ms %2): 1 ms is %3 and 2 ms "
                       "is %4.")
            .arg(freq, 0, 'f', 0).arg(ms, 0, 'f', 1).arg(1.0 / ms, 0, 'g', 3).arg(2.0 / ms, 0, 'g', 3);
}

// An argument of a call that is only recorded, which can have its type after the number
static double argument(const QJsonArray &event, int ind)
{
    static const QRegularExpression typeRx("[a-z].*$");
    return event.at(4).toString().section(' ', ind, ind).remove(typeRx).toDouble();
}

// Motor commands that are sent only once or too rarely, where the motor stops before the code wants it to
static QStringList timeoutProblems(const LispTrial::Result &r)
{
    struct Command {
        QString name;
        double value = 0.0;
        double time = 0.0;
        double on = -1.0; // When the last command that was not 0 came
        bool alone = false;
    };
    static const QSet<QString> names = {"current", "current-rel", "duty", "rpm", "brake", "brake-rel", "handbrake",
                                        "handbrake-rel"};
    QMap<int, Command> commands; // The last one to each controller, with -1 for the own motor
    QStringList res;

    // Many commands and then none is probably code that is done, or that stops the motor in this way
    auto check = [&](int id, double time) {
        const auto c = commands.value(id);
        if (c.alone && time - c.time > 0.95 && res.isEmpty()) {
            res.append(QObject::tr("`%1` got %2 at %3 s, and no command came for %4 s after that. The motor is released 1 "
                                   "second after the last command, so send the command all the time in a loop with "
                                   "`(sleep 0.02)`. If the motor should run for a time, end that loop when "
                                   "`(secs-since start)` is over that time, and do what comes after that time below the "
                                   "loop. Only what has an interval of its own, such as to print once per second, goes in "
                                   "a thread with a stack of 150.")
                       .arg((id < 0 ? "set-" : "canset-") + c.name).arg(c.value, 0, 'g', 4).arg(c.time, 0, 'f', 1)
                       .arg(time - c.time, 0, 'f', 1));
        }
    };

    for (const auto &e: r.events) {
        const auto ev = e.toArray();
        const double time = ev.at(0).toDouble();
        const QString name = ev.at(1).toString().remove("set-");
        const int id = ev.at(2).toInt();
        if (name == "alive") { // From timeout-reset
            check(-1, time);
            commands[-1].alone = false;
        } else if (names.contains(name)) {
            check(id, time);
            auto &c = commands[id];
            c.name = name;
            c.value = name.startsWith("handbrake") ? argument(ev, 0) : ev.at(3).toDouble();
            c.time = time;
            const bool on = fabs(c.value) > 1e-6;
            c.alone = on && (c.on < 0.0 || time - c.on > 0.5);
            c.on = on ? time : c.on;
        }
    }
    for (auto id: commands.keys()) {
        check(id, r.seconds);
    }
    return res;
}

QStringList LispTrial::problems(const Result &r, const QString &taskId, bool servo)
{
    // The ranges of the commands, by their names in the simulation
    static const QHash<QString, QString> relative = {
        {"current-rel", "set-current-rel"}, {"brake-rel", "set-brake-rel"}, {"set-handbrake-rel", "set-handbrake-rel"},
        {"duty", "set-duty"}};
    QStringList res;
    QSet<QString> seen;
    QHash<int, int> stores;
    double last = 0.0;
    bool drove = false;
    bool held = false;
    bool plotted = false;
    double pwmFreq = 0.0;
    double pwmMax = 0.0;
    QString pwmMaxFrom;
    QSet<int> pwmChannels;
    QString lastMotor; // The last command to the motor, with its value, time and controller
    double lastValue = 0.0;
    double lastTime = 0.0;
    int lastId = 0;
    int drives = 0;
    QHash<QPair<QString, QString>, int> replaced;

    for (const auto &e: r.events) {
        auto ev = e.toArray();
        QString what = ev.at(1).toString();
        double value = ev.at(3).toDouble();
        auto arg = [&ev](int ind) { return argument(ev, ind); };
        if (what.startsWith("set-handbrake")) {
            value = arg(0);
        }
        last = ev.at(0).toDouble();

        if (what == "foc-beep" && arg(2) > 20.0 && !seen.contains(what)) {
            seen.insert(what);
            res.append(QObject::tr("`foc-beep` got %1 V. Its third argument is how strong the beep is, which is a few volts "
                                   "such as 5.0, and not the voltage of the battery.").arg(arg(2), 0, 'f', 1));
        }

        if (what == "pwm-start" || what == "pwm-set-duty") {
            const double duty = arg(what == "pwm-start" ? 1 : 0);
            pwmFreq = what == "pwm-start" ? arg(0) : pwmFreq;
            pwmMaxFrom = duty > pwmMax ? what : pwmMaxFrom;
            pwmMax = qMax(pwmMax, duty);
            // Motor controllers have only one, which is not in the call
            const int channel = int(arg(what == "pwm-start" ? 2 : 1));
            if (what == "pwm-start") {
                pwmChannels.insert(channel);
            } else if (!pwmChannels.isEmpty() && !pwmChannels.contains(channel) && !seen.contains("channel")) {
                seen.insert("channel");
                res.append(QObject::tr("`pwm-set-duty` got the channel %1, which `pwm-start` did not start. The "
                                       "arguments are (pwm-start freq duty channel pin bits) and (pwm-set-duty duty "
                                       "channel).")
                           .arg(channel));
            }
            if ((duty > 1.05 || duty < -0.05) && !seen.contains(what)) {
                seen.insert(what);
                res.append(QObject::tr("`%1` got the duty cycle %2, but it goes from 0.0 to 1.0.").arg(what)
                           .arg(duty, 0, 'f', 2) + (isServo(pwmFreq) ? " " + servoPulse(pwmFreq) : QString()));
            }
        }

        if (what == "set-servo" && (arg(0) > 1.05 || arg(0) < -0.05) && !seen.contains(what)) {
            seen.insert(what);
            res.append(QObject::tr("`set-servo` got %1, but it goes from 0.0 at one end to 1.0 at the other.")
                       .arg(arg(0), 0, 'f', 2));
        }

        // The simulation gives the names of parameters as they are in C
        bool scale = what.startsWith("conf-set ") && what.endsWith("_scale");
        // A little more than 1 is from a ramp or a filter that goes past its end, which does no harm
        if ((relative.contains(what) || scale) && fabs(value) > 1.05 && !seen.contains(what)) {
            seen.insert(what);
            res.append(QObject::tr("`%1` got %2, but it goes from %3 to 1.0. Divide percent by 100.0. If the code does that "
                                   "already, the number has smaller steps than percent, so divide it by more.")
                       .arg(scale ? QString(what).replace('_', '-').replace("conf-set ", "conf-set '") : relative.value(what))
                       .arg(value, 0, 'f', fabs(value) < 10.0 ? 2 : 1).arg(scale ? "0.0" : "-1.0"));
        }
        static const QSet<QString> motor = {"current-rel", "current", "duty", "rpm", "brake", "brake-rel",
                                            "set-handbrake", "set-handbrake-rel"};
        if (motor.contains(what)) {
            const int id = ev.at(2).toInt();
            if (fabs(value) > 1e-6) {
                drives++;
            } else if (what != lastMotor && fabs(lastValue) > 1e-6 && id == lastId && last - lastTime < 0.003) {
                replaced[{lastMotor, what}]++;
            }
            lastMotor = what;
            lastValue = value;
            lastTime = last;
            lastId = id;
        }
        if (motor.contains(what) && fabs(value) > 1e-6) {
            drove = true;
            // The vehicle has stopped after driving
            held |= last > 2.2;
        }
        plotted |= what == "plot-send-points";

        if (what == "eeprom-store") {
            stores[ev.at(2).toInt()]++;
        }
    }

    for (auto it = replaced.constBegin(); it != replaced.constEnd(); ++it) {
        if (it.value() >= 5 && it.value() * 4 > drives) {
            auto name = [](QString motor) { return "set-" + motor.remove("set-"); };
            res.append(QObject::tr("`%1` got 0 right after `%2` had a value, which ends what `%2` does, as only the "
                                   "last command counts. Send one of them in each round of the loop, as in "
                                   "`(if (> brake 0.0) (set-brake-rel brake) (set-current-rel throttle))`.")
                       .arg(name(it.key().second), name(it.key().first)));
            break;
        }
    }

    // Less than any servo takes is too little for anything else too
    if (isServo(pwmFreq) && ((pwmMax > 0.0 && pwmMax < 0.02) || (servo && pwmMax > 0.13 && pwmMax <= 1.05))) {
        res.append(QObject::tr("The longest pulse is %1 ms, from the duty cycle %2 of `%3`, and a servo takes 1 ms to "
                               "2 ms.")
                   .arg(1000.0 * pwmMax / pwmFreq, 0, 'f', 2).arg(pwmMax, 0, 'g', 3).arg(pwmMaxFrom) + " " +
                   servoPulse(pwmFreq));
    }

    // As many as are recorded at most
    if (r.events.size() >= 20000 && last < 2.0) {
        res.append(QObject::tr("The code gave %1 commands in the first %2 seconds, so its loop runs without a pause. "
                               "`(sleep 0)` does not pause, and a division of whole numbers such as `(/ 1 50)` is 0. "
                               "Use for example `(sleep 0.02)`.").arg(r.events.size()).arg(last, 0, 'f', 2));
    }

    for (auto it = stores.constBegin(); it != stores.constEnd(); ++it) {
        if (it.value() > 4) {
            res.append(QObject::tr("The code stored to EEPROM address %1 %2 times in %3 seconds, which wears out the "
                                   "flash memory. Store only once when something happens, such as when the speed "
                                   "becomes zero, and remember that it is done.")
                       .arg(it.key()).arg(it.value()).arg(last, 0, 'f', 1));
        }
    }

    // Without the errors, as those stop the code before it gets there
    if (r.ran && r.errors.isEmpty() && !r.incomplete) {
        res.append(timeoutProblems(r));
        if (taskId == "plot" && !plotted) {
            res.append(QObject::tr("The code never sent a point to the plot. Use (plot-send-points x y) in the loop."));
        } else if (taskId == "throttle" && !drove) {
            res.append(QObject::tr("The throttle went from 0 to full and back, but the code never commanded the motor."));
        } else if (taskId == "hillhold" && !held) {
            res.append(QObject::tr("The vehicle drove and stopped without throttle, but the code never held it. Check "
                                   "that the flags for holding are set when it stops."));
        }
    }
    return res;
}

QStringList LispTrial::commands(const Result &r, int num)
{
    QStringList res;
    for (int i = r.firstEvent; i < r.events.size(); i++) {
        const auto ev = r.events.at(i).toArray();
        const QString what = ev.at(1).toString();
        const int id = ev.at(2).toInt();
        const QString text = ev.at(4).toString();
        if (what == "print" || what == "display" || what == "alive") {
            continue;
        }

        // The setters are recorded with only the last part of their name, and what is sent with its name and text
        QString line;
        if (what == "eeprom-store") {
            line = QString("%1 %2 %3").arg(what).arg(id).arg(ev.at(3).toDouble());
        } else if (what == "send-data" || what == "uart-write" || what.startsWith("can") || !text.isEmpty()) {
            line = what + (id >= 0 ? " " + QString::number(id) : QString()) + " " + text;
        } else {
            const bool own = what.contains(' ') || what.contains("set-") || what == "reboot";
            line = QString("%1%2 %3").arg(own ? QString() : QString(id >= 0 ? "canset-" : "set-"),
                                          what + (id >= 0 ? " " + QString::number(id) : QString())).arg(ev.at(3).toDouble());
        }
        if (!res.contains(line)) {
            if (res.size() == num) {
                res.append("...");
                break;
            }
            res.append(line);
        }
    }
    return res;
}

bool LispTrial::start(const QString &code, const QJsonObject &scenario, const QString &expression, const QString &dir)
{
    if (mThread || sBusy.exchange(true)) {
        return false;
    }

    mReadsThrottle = readsThrottle(code);
    // C blocks run as the LispBM that the upload makes of them, which is on the same lines
    auto expanded = CToLisp::expandBlocks(code);
    mCode = (expanded.error.isEmpty() ? expanded.lisp : code).toUtf8();
    mCode.append('\0');
    if (code.contains("(import ")) {
        // As the upload packs it, without the two bytes of flags at the start
        mCode = CodeLoader().lispPackImports(code, dir).mid(2);
        if (mCode.isEmpty()) {
            sBusy = false;
            return false;
        }
    }
    mScenario = scenario;
    mExpression = expression;
    mIdle = 0;
    mThreads = 0;
    mPrinted = 0;
    // An expression is mostly done at once
    mTimer.setInterval(expression.isEmpty() ? 20 : 5);
    mResult = Result();
    mEeprom.clear();
    mWheelTime = 0.0;
    mWheelTurn = 0.0;
    mWheelPulse = 0.0;
    mWheelPeriod = 0.0;
    mScreen = QImage();
    mScreenColor = Qt::black;
    mScreensSaved = 0;
    mNextFrame.clear();
    for (const auto &f: scenario["frames"].toArray()) {
        mNextFrame.append(f.toObject()["from"].toDouble());
    }
    for (const auto &e: scenario["eeprom"].toArray()) {
        // Address and float
        float v = float(e.toArray().at(1).toDouble());
        quint32 u;
        memcpy(&u, &v, 4);
        mEeprom.insert(e.toArray().at(0).toInt(), u);
    }

#ifdef HAS_LISPBM
    if (initRuntime()) {
        mKeep = true;
        mTime.start();
        step();
        mThread = QThread::create(vl5_api.run);
        connect(mThread, &QThread::destroyed, []() { sBusy = false; });
        mThread->start();
        mResult.ran = vl5_api.load(mCode.constData(), mCode.size());
        mTimer.start();
        return true;
    }
#endif

    sBusy = false;
    return false;
}

bool LispTrial::initRuntime()
{
#ifdef HAS_LISPBM
    static const vl_host_t fns = {hostPrint, hostSend, hostGet, hostSet, hostConf, hostEeprom, hostDisplay, nullptr};
    return vl5_api.init(&fns, this);
#else
    return false;
#endif
}

void LispTrial::stop()
{
    mTimer.stop();
    mKeep = false;
    if (mThread) {
#ifdef HAS_LISPBM
        vl5_api.kill();
#endif
        // Some functions run without an end with a much too large number, such as the angle of img-arc, and do not notice
        // that. The firmware ends LispBM in the same way then.
        if (!mThread->wait(2000)) {
            mThread->terminate();
            mThread->wait();
            mResult.prints.append(tr("Error: A function did not end, so the simulation was stopped. Did it get a much too "
                                     "large number?"));
        }
        delete mThread;
        mThread = nullptr;
    }
}

QStringList LispTrial::errorsOf(const QStringList &prints)
{
    QStringList res;
    // LispBM prints an error in several parts, from the line with Error to the line in its source
    static const QRegularExpression startRx("^\\s*Error: ");
    static const QRegularExpression skipRx("^\\s*(CTX:.*|Current:.*|UNDEFINED|eval_cps\\.c.*|\\*+|)\\s*$");
    for (int i = 0; i < prints.size(); i++) {
        if (!prints.at(i).contains(startRx)) {
            continue;
        }
        QStringList parts = {prints.at(i).simplified().mid(7)};
        for (int k = i + 1; k < prints.size() && k < i + 12; k++) {
            const auto &p = prints.at(k);
            if (p.contains(startRx) || p.startsWith('"')) {
                break;
            }
            if (!p.contains(skipRx) && !parts.contains(p.simplified())) {
                parts.append(p.simplified());
            }
            if (p.contains("eval_cps.c line")) {
                break;
            }
        }
        QString error = parts.join(", ").left(300);
        if (!res.contains(error)) {
            res.append(error);
        }
    }
    return res;
}

void LispTrial::end()
{
    mResult.seconds = mTime.elapsed() / 1000.0;
    stop();
    showPrints();
    saveScreens(1e9);
    mResult.screen = mScreen;

    mResult.errors = errorsOf(mResult.prints);

    static const QRegularExpression commandRx("^((can)?set-(?!servo|aux)|canset-|conf-set|app-(adc|ppm)-over|current|"
                                              "duty|rpm|brake|handbrake)");
    double lastCommand = 0.0;
    double pressed = 0.0; // The largest commands while the throttle is released, as parts of the limit below
    double released = 0.0;
    for (const auto &e: mResult.events) {
        auto ev = e.toArray();
        QString what = ev.at(1).toString();
        double t = ev.at(0).toDouble();
        if (what.contains(commandRx)) {
            mResult.silent = qMax(mResult.silent, t - lastCommand);
            lastCommand = t;
        }
        // A third of what the motor can do, or 3 A and 300 ERPM for the commands in those units
        const double limit = what == "current-rel" || what == "duty" ? 0.3 : (what == "current" ? 3.0 :
                                                                             (what == "rpm" ? 300.0 : -1.0));
        const double part = limit > 0.0 && mReadsThrottle ? fabs(ev.at(3).toDouble()) / limit : 0.0;
        mResult.drivesAtRest = mResult.drivesAtRest || (t > 0.05 && t < 0.28 && part > 1.0);
        const double value = ev.at(3).toDouble();
        if (part > 0.03 && t < 0.28 && value < 0.0 && mResult.backwards.isEmpty()) {
            mResult.backwards = QString("(set-%1 %2)").arg(what).arg(value, 0, 'f', limit > 1.0 ? 1 : 2);
        }
        if (t < 0.08 || (t > 0.26 && t < 0.3)) {
            released = qMax(released, part);
        } else if (t > 0.1 && t < 0.24) {
            pressed = qMax(pressed, part);
        }
    }
    mResult.silent = qMax(mResult.silent, mResult.seconds - lastCommand);
    // A limit never makes the command larger
    mResult.drivesAtRest = mResult.drivesAtRest || (mScenario.value("limits").toBool() && pressed > released + 0.15);

    emit finished(mResult);
}

double LispTrial::signal(const QString &name, double t, double def) const
{
    auto points = mScenario["signals"].toObject()[name].toArray();
    double res = def;
    for (int i = 0; i < points.size(); i++) {
        double t1 = points.at(i).toArray().at(0).toDouble();
        double v1 = points.at(i).toArray().at(1).toDouble();
        if (t < t1) {
            if (i > 0) {
                double t0 = points.at(i - 1).toArray().at(0).toDouble();
                double v0 = points.at(i - 1).toArray().at(1).toDouble();
                return v0 + (v1 - v0) * (t - t0) / (t1 - t0);
            }
            return v1;
        }
        res = v1;
    }
    return res;
}

// The wheel speed sensor of the VESC Minim gives a pulse for each turn of the wheel, which turns with the speed of the
// scenario. As in the firmware a pulse counts when it comes more than 0.05 s after the last one, and the time of the
// first one is that since the start.
double LispTrial::wheel(bool age)
{
    const double circ = qMax(0.1, mScenario["wheel"].toDouble(1.6));
    const double now = mTime.elapsed() / 1000.0;
    for (; mWheelTime + 0.001 <= now; mWheelTime += 0.001) {
        mWheelTurn += fabs(signal("speed", mWheelTime, 0.0)) * 0.001 / circ;
        if (mWheelTurn >= 1.0) {
            mWheelTurn -= 1.0;
            if (mWheelTime - mWheelPulse > 0.05) {
                mWheelPeriod = mWheelTime - mWheelPulse;
                mWheelPulse = mWheelTime;
            }
        }
    }
    return age ? now - mWheelPulse : mWheelPeriod;
}

void LispTrial::step()
{
    double t = mTime.elapsed() / 1000.0;

#ifdef HAS_LISPBM
    vesc_mock_state_t s = {};
    s.speed = signal("speed", t, 0.0);
    s.rpm = s.rpm_fast = s.rpm_faster = signal("rpm", t, 0.0);
    s.current = s.current_dir = s.iq = signal("current", t, 0.0);
    s.current_in = signal("current-in", t, 0.0);
    s.duty = signal("duty", t, 0.0);
    s.duty_abs = fabs(s.duty);
    s.vin = signal("vin", t, 50.4);
    s.batt = signal("batt", t, 0.8);
    s.temp_fet = signal("temp-fet", t, 35.0);
    s.temp_mot = signal("temp-mot", t, 45.0);
    s.ah = signal("ah", t, 1.5);
    s.wh = signal("wh", t, 70.0);
    s.ah_chg = signal("ah-chg", t, 0.1);
    s.wh_chg = signal("wh-chg", t, 5.0);
    s.dist = s.dist_abs = signal("dist", t, 1200.0);
    s.ppm = signal("ppm", t, 0.0);
    for (int i = 0; i < 4; i++) {
        s.adc[i] = signal("adc" + QString::number(i), t, i == 0 ? 0.8 : 0.0);
        s.adc_decoded[i] = signal("adc-decoded" + QString::number(i), t, 0.0);
    }
    s.imu_rpy[0] = signal("roll", t, 0.0);
    s.imu_rpy[1] = signal("pitch", t, 0.0);
    s.imu_rpy[2] = signal("yaw", t, 0.0);
    s.setup_num_vescs = 1;
    strcpy(s.fault_name, "FAULT_CODE_NONE");
    vl5_api.mock(&s);

    auto frames = mScenario.value("frames").toArray();
    for (int i = 0; i < frames.size() && mThread; i++) {
        auto f = frames.at(i).toObject();
        if (t >= mNextFrame.at(i) && t <= f["to"].toDouble()) {
            mNextFrame[i] += f["every"].toDouble();
            QByteArray data = QByteArray::fromHex(f["data"].toString().toLatin1());
            bool eid = f.contains("eid");
            vl5_api.event(eid ? "can-eid" : "can-sid", f[eid ? "eid" : "sid"].toInt(), 0,
                    reinterpret_cast<const uint8_t*>(data.constData()), data.size());
        }
    }
#endif

    showPrints();
    if (mThread && t >= mScenario.value("seconds").toDouble(2.5)) {
        end();
    } else if (mThread && !mExpression.isNull()) {
        stepExpression();
    }
}

// Runs the expression when the code is done, and ends the trial when the expression is
void LispTrial::stepExpression()
{
#ifdef HAS_LISPBM
    bool done = false;
    const int threads = vl5_api.threads(&done);
    const bool started = mExpression.isEmpty(); // It is taken away when it runs
    mIdle = done && (!started || threads <= mThreads) ? mIdle + 1 : 0;
    // A thread that is about to run is not counted for a moment
    if (!started) {
        mThreads = mIdle > 1 ? qMax(mThreads, threads) : threads;
    }
    // The thread of a library can be what sends something for the expression
    if (mIdle < (started && mThreads > 0 ? 60 : 4)) {
        return;
    }
    mIdle = 0;
    if (started) {
        mResult.ended = true;
        end();
        return;
    }
    {
        QMutexLocker locker(&mLock);
        mResult.firstEvent = mResult.events.size();
    }
    if (vl5_api.eval(mExpression.toUtf8().constData(), false)) {
        mExpression = "";
    }
#endif
}

void LispTrial::showPrints()
{
    QStringList prints;
    {
        QMutexLocker locker(&mLock);
        prints = mResult.prints.mid(mPrinted);
        mPrinted = mResult.prints.size();
    }
    for (const auto &p: prints) {
        emit printed(p);
    }
}

void LispTrial::record(const QString &what, int id, double value, const QString &text)
{
    QMutexLocker locker(&mLock);
    if (mKeep && mResult.events.size() < 20000) {
        mResult.events.append(QJsonArray({mTime.elapsed() / 1000.0, what, id, value, text}));
    }
}

void LispTrial::hostPrint(void *host, const char *str)
{
    auto t = static_cast<LispTrial*>(host);
    QString s = QString::fromUtf8(str);
    t->record("print", -1, 0.0, s);
    QMutexLocker locker(&t->mLock);
    if (t->mKeep && t->mResult.prints.size() < 5000) {
        t->mResult.prints.append(s);
    }
}

void LispTrial::hostSend(void *host, const char *what, int id, int arg, const uint8_t *data, int len)
{
    Q_UNUSED(arg)
    QByteArray d(reinterpret_cast<const char*>(data), len);
    QString w(what);
    bool bytes = w == "send-data" || w == "uart-write" || w.startsWith("can");
    static_cast<LispTrial*>(host)->record(w, id, 0.0, bytes ? QString(d.toHex()) : QString::fromUtf8(d));
}

double LispTrial::hostGet(void *host, const char *what, int id)
{
    Q_UNUSED(id)
    auto t = static_cast<LispTrial*>(host);
    const QString w(what);
    if (w == "systime-hz") {
        return 10000;
    } else if (w == "can-local-id") {
        return 10;
    } else if (w == "fw-major" || w == "fw-minor") {
        // The functions are those of the firmware for this version of VESC Tool. Libraries define some of them on 6.5.
        const int ver = qRound(VT_VERSION * 100.0);
        return w == "fw-major" ? ver / 100 : ver % 100;
    } else if (w == "fault") {
        return 0;
    } else if (w == "vin") {
        return t->signal(w, t->mTime.elapsed() / 1000.0, 50.4);
    } else if (w == "gpio") {
        return round(t->signal(w, t->mTime.elapsed() / 1000.0, 1.0));
    } else if (w == "speed-last-time" || w == "speed-age") {
        return t->wheel(w == "speed-age");
    } else if (w.startsWith("hw-reg")) {
        // The 12 V supply with a small load and the 5 V supply, when the scenario has no signal for them
        static const QHash<QString, double> supply = {{"hw-reg-v", 12.0}, {"hw-reg-i", 0.5}, {"hw-reg-t", 30.0},
                                                      {"hw-reg5-v", 5.0}};
        return t->signal(w, t->mTime.elapsed() / 1000.0, supply.value(w));
    } else if (w == "can-msg-age" || w == "bms-msg-age") {
        return 0.01;
    } else if (w.startsWith("stat-")) {
        // Of a short ride, so that code can calculate with them
        static const QHash<QString, double> stats = {
            {"stat-speed-avg", 5.0}, {"stat-speed-max", 8.0}, {"stat-power-avg", 300.0}, {"stat-power-max", 900.0},
            {"stat-current-avg", 10.0}, {"stat-current-max", 30.0}, {"stat-temp-mosfet-avg", 35.0},
            {"stat-temp-mosfet-max", 40.0}, {"stat-temp-motor-avg", 40.0}, {"stat-temp-motor-max", 45.0}};
        return w == "stat-count-time" ? t->mTime.elapsed() / 1000.0 : stats.value(w, NAN);
    }
    // A battery of 12 cells that is half full
    static const QHash<QString, double> bms = {{"bms-cell-num", 12.0}, {"bms-v-cell", 3.9}, {"bms-v-tot", 46.8},
                                               {"bms-temp-adc-num", 4.0}, {"bms-temps-adc", 25.0}, {"bms-temp-ic", 30.0},
                                               {"bms-temp-cell-max", 26.0}, {"bms-i-in", 2.0}, {"bms-i-in-ic", 2.0}};
    // Or what the scenario has for it. Values of other devices are the same as those of this one.
    return t->signal(w, t->mTime.elapsed() / 1000.0, w.startsWith("bms-") ? bms.value(w, 0.5) : 0.0);
}

void LispTrial::hostSet(void *host, const char *what, int id, double value)
{
    auto t = static_cast<LispTrial*>(host);
    if (strcmp(what, "stub") == 0) {
        QMutexLocker locker(&t->mLock);
        t->mResult.incomplete = true;
        return;
    }
    t->record(what, id, value);
}

bool LispTrial::hostConf(void *host, const char *name, double *value, bool set, bool def)
{
    Q_UNUSED(def)
    if (set) {
        static_cast<LispTrial*>(host)->record(QString("conf-set ") + name, -1, *value);
        return false;
    }
    static const QHash<QString, double> values = {
        {"l_current_max", 60.0}, {"l_current_min", -60.0}, {"l_in_current_max", 40.0}, {"l_in_current_min", -20.0},
        {"l_watt_max", 1500.0}, {"l_watt_min", -1000.0}, {"l_battery_cut_start", 40.0}, {"l_battery_cut_end", 36.0},
        {"l_max_vin", 72.0}, {"l_min_vin", 12.0}, {"l_max_erpm", 60000.0}, {"l_min_erpm", -60000.0},
        {"si_wheel_diameter", 0.5}, {"si_gear_ratio", 3.0}, {"si_motor_poles", 14.0}, {"si_battery_cells", 13.0}};
    *value = values.value(name, 1.0);
    return false;
}

bool LispTrial::hostEeprom(void *host, int addr, uint32_t *value, bool store)
{
    auto t = static_cast<LispTrial*>(host);
    if (store) {
        float f;
        memcpy(&f, value, 4);
        t->record("eeprom-store", addr, double(f), QString::number(*value));
    }
    QMutexLocker locker(&t->mLock);
    if (store) {
        t->mEeprom.insert(addr, *value);
        return true;
    }
    if (!t->mEeprom.contains(addr)) {
        return false;
    }
    *value = t->mEeprom.value(addr);
    return true;
}

void LispTrial::saveScreens(double time)
{
    const auto screens = mScenario.value("screens").toArray();
    while (mScreensSaved < screens.size() && screens.at(mScreensSaved).toArray().at(0).toDouble() <= time) {
        mScreen.save(screens.at(mScreensSaved).toArray().at(1).toString());
        mScreensSaved++;
    }
}

// An image at a place, or without an image the color that the display is cleared with
void LispTrial::hostDisplay(void *host, int x, int y, int w, int h, const uint32_t *rgb, uint32_t color)
{
    auto t = static_cast<LispTrial*>(host);
    t->record("display", -1, 0.0, QString("%1 %2 %3 %4").arg(x).arg(y).arg(w).arg(h));

    QMutexLocker locker(&t->mLock);
    if (!t->mKeep) {
        return;
    }
    t->saveScreens(t->mTime.elapsed() / 1000.0);
    if (!rgb) {
        t->mScreenColor = QColor::fromRgb(color);
        t->mScreen.fill(t->mScreenColor);
        return;
    }
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > 2000 || y + h > 2000) {
        return;
    }

    if (x + w > t->mScreen.width() || y + h > t->mScreen.height()) {
        const QImage old = t->mScreen;
        t->mScreen = QImage(qMax(old.width(), x + w), qMax(old.height(), y + h), QImage::Format_RGB32);
        t->mScreen.fill(t->mScreenColor);
        for (int j = 0; j < old.height(); j++) {
            memcpy(t->mScreen.scanLine(j), old.constScanLine(j), 4 * size_t(old.width()));
        }
    }
    for (int j = 0; j < h; j++) {
        auto line = reinterpret_cast<QRgb*>(t->mScreen.scanLine(y + j)) + x;
        for (int i = 0; i < w; i++) {
            line[i] = 0xFF000000 | rgb[j * w + i];
        }
    }
}

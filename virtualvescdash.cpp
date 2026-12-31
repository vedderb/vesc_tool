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

// The display of the Virtual VESC, a CAN device that runs its LispBM on a simulated chip, see dashsim/README.md.

#include "virtualvesc.h"
#ifdef HAS_LISPBM
#include "dashsim/dashsim.h"
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QSettings>
#include <QPointer>
#include <cmath>

namespace {
const DashSim::Type dashTypes[] = {DashSim::Dash35B, DashSim::Dash35S, DashSim::Dash16};

// The main VESC of the display
QPointer<VirtualVesc> dashRoot;

// There is one display at a time, as these functions do not get which one they are for
DashSim *dashNow = nullptr;
const vl_api_t api = {
    [](const vl_host_t *fns, void *host) { return dashNow->init(fns, host); },
    []() { dashNow->run(); },
    []() { dashNow->kill(); },
    [](const char *code, int len) { return dashNow->store(code, len) && dashNow->boot(true); },
    [](const char *str, bool program) { return dashNow->eval(str, program); },
    [](float *heap, float *mem, void *host, void (*global)(void *, const char *, double)) {
        dashNow->stats(heap, mem, host, global);
    },
    [](const vesc_mock_state_t *) {},
    [](const char *what, int id, int arg, const uint8_t *data, int len) { dashNow->event(what, id, arg, data, len); },
    [](bool *done) { return dashNow->threads(done); },
    [](void *h, void (*name)(void *, const char *)) { dashNow->names(h, name); },
};
}

QStringList VirtualVesc::dashNames()
{
    QStringList res;
    for (auto type: dashTypes) {
        res.append(DashSim::info(type).name);
    }
    return res;
}

VirtualVesc *VirtualVesc::withDash()
{
    return dashRoot;
}

// The CAN device that is the display
VirtualVesc *VirtualVesc::dashNode()
{
    for (auto v: devices()) {
        if (v->mDash) {
            return v;
        }
    }
    return nullptr;
}

DashSim *VirtualVesc::dash()
{
    auto v = dashNode();
    return v ? v->mDash : nullptr;
}

QString VirtualVesc::dashId()
{
    return dash() ? DashSim::info(dash()->type()).id : "";
}

const vl_api_t *VirtualVesc::dashApi()
{
    return &api;
}

void VirtualVesc::dashCreate(int type)
{
    auto t = DashSim::Type(qBound(0, type, int(DashSim::Dash16)));
    const auto &info = DashSim::info(t);
    QFile file(t == DashSim::Dash35S ? ":/dashsim/dash_s31.bin" : ":/dashsim/dash_c3.bin");
    const QByteArray program = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();

    delete mDash;
    mDash = dashNow = new DashSim(t, reinterpret_cast<const uint8_t*>(program.constData()), size_t(program.size()));
    dashRoot = mMain;

    // Each display has its own code and settings
    mHwName = info.hwName;
    mUuid = QString("VIRTUALDASH%1").arg(t + 1).toLatin1();
    mCodeDir = dataDir() + "/" + info.name;
    QDir().mkpath(mCodeDir);

    if (t == DashSim::Dash35S && QDir().mkpath(mCodeDir + "/sdcard")) {
        mDash->setFiles(QFileInfo(mCodeDir + "/sdcard").filesystemFilePath());
    }
}

// The configuration, and the flash with the image of the code. The display makes a new image when the code or its
// firmware is not the same.
void VirtualVesc::dashLoad()
{
    if (mDash) {
        QFile file(mCodeDir + "/flash.bin");
        if (file.open(QIODevice::ReadOnly)) {
            file.read(reinterpret_cast<char*>(mDash->flash().data()), qint64(mDash->flash().size()));
        }
        QSettings set(mCodeDir + "/conf.ini", QSettings::IniFormat);
        for (const QString &name: set.allKeys()) {
            mDash->setConfStored(name.toStdString(), set.value(name).toDouble());
        }
    }
}

void VirtualVesc::dashSaveConf()
{
    if (mDash) {
        QSettings set(mCodeDir + "/conf.ini", QSettings::IniFormat);
        for (const auto &c: mDash->confStored()) {
            set.setValue(QString::fromStdString(c.first), c.second);
        }
    }
}

void VirtualVesc::dashSaveFlash()
{
    if (mDash) {
        QSaveFile file(mCodeDir + "/flash.bin");
        if (file.open(QIODevice::WriteOnly)) {
            file.write(reinterpret_cast<const char*>(mDash->flash().data()), qint64(mDash->flash().size()));
            file.commit();
        }
    }
}

void VirtualVesc::dashDelete()
{
    if (mDash) {
        delete mDash;
        mDash = dashNow = nullptr;
    }
}

void VirtualVesc::dashErase()
{
    if (mDash) {
        mDash->erase();
    }
}

// Starts LispBM without the code, which is still in the flash of the display
void VirtualVesc::dashStartEmpty()
{
    mDash->store(mLbmCode.constData(), mLbmCode.size());
    mDash->boot(false);
}

QString VirtualVesc::dashDir()
{
    return dashNode()->mCodeDir;
}

bool VirtualVesc::dashHasFiles() const
{
    return mDash && mDash->hasFiles();
}

QString VirtualVesc::dashFilePath(const QString &path) const
{
    return QString::fromStdU16String(mDash->filePath("/sdcard/" + path.toStdString()).u16string());
}

// The display that was selected last
int VirtualVesc::dashStored() const
{
    QFile file(dataDir() + "/dash");
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed().toInt() : 0;
}

void VirtualVesc::dashSelect(int type, bool factoryNew)
{
    dashSwap(type, factoryNew, false);

    QFile file(dataDir() + "/dash");
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QByteArray::number(dash()->type()));
    }
    print(QString("The display is a %1 now, scan the CAN-bus again").arg(DashSim::info(dash()->type()).name));
}

// Replaces the display, with what it has stored unless it is a new one
void VirtualVesc::dashSwap(int type, bool factoryNew, bool run, bool startCode)
{
    auto v = dashNode();
    v->lispStop();
    if (v->mSaveTimer->isActive()) {
        v->mSaveTimer->stop();
        v->saveCode();
    }
    mDashRun = run;

    v->dashCreate(type);
    v->mLispSlot.clear();
    v->mQmlSlot.clear();
    v->mEeprom.clear();
    v->mLispRunning = false;
    if (factoryNew) {
        v->mDash->factoryReset();
    } else {
        v->loadCode();
    }

    if (startCode && mSimTimer->isActive() && v->mLispRunning) {
        v->lispStart(true);
    }
}

bool VirtualVesc::dashRun(int type, const QByteArray &payload)
{
    auto v = dashNode();
    if (payload.size() + 6 > v->codeSlotMaxSize(v->mLispSlot)) {
        return false;
    }

    const bool starts = dashRunning() != type;
    if (starts) {
        dashSwap(type, false, true, false);
    }
    v->mLispSlot.clear(); // So that start does not run the stored code first
    start();
    storeLisp(DASH_CAN_ID, payload);
    if (starts) {
        emit dashStarted();
    }
    return true;
}

void VirtualVesc::dashOpen(int type)
{
    if (!isRunning() || dash()->type() != type) {
        dashSwap(type, false, true);
        start();
        emit dashStarted();
    }
}

void VirtualVesc::dashRunEnd()
{
    emit dashRunEnded();
    if (!mDashRun) {
        return;
    }
    if (!mConnected) {
        stop();
    }
    dashSwap(dashStored(), false, false);
}

int VirtualVesc::dashRunning()
{
    return mDashRun ? int(dash()->type()) : -1;
}

void VirtualVesc::dashSetRunning(bool running)
{
    dashNode()->lispSetRunning(running);
}

void VirtualVesc::dashEval(const QString &str, bool program)
{
    dashNode()->lispEval(str.toUtf8(), program);
}

// What to know about the code, also when it runs on another device
void VirtualVesc::dashNote(const QString &str)
{
    if (mDash) {
        mDash->note(str.toStdString());
    } else {
        hostPrint(this, qPrintable("Simulator: " + str));
    }
}

// The sim terminal commands of the display. Returns false when it is not one of them.
bool VirtualVesc::dashCmd(const QStringList &args)
{
    const QString sub = args.value(1), val = args.value(2), how = args.value(3);
    bool ok = false;
    const double num = val.toDouble(&ok);
    ok = ok && std::isfinite(num);

    if (sub == "button" && ok && num >= 0 && num <= 3 && args.size() == 4) {
        if (how == "on" || how == "off") {
            dash()->setButton(int(num), how == "on");
        } else if (how == "double") {
            dash()->press(int(num), 0.1, 2);
        } else if (how == "long") {
            dash()->press(int(num), 1.3); // Enough for the packages, which wait for up to 1 second
        } else {
            return false;
        }
    } else if (sub == "lever" && ok) {
        dash()->setLever(qBound(0.0, num, 100.0) / 100.0);
    } else if (sub == "gnss" && args.size() >= 4 && args.size() <= 6) {
        double v[4] = {}; // Latitude, longitude, speed and heading
        for (int i = 2;i < args.size();i++) {
            v[i - 2] = args.at(i).toDouble(&ok);
            if (!ok || !std::isfinite(v[i - 2])) {
                return false;
            }
        }
        if (fabs(v[0]) > 85.0 || fabs(v[1]) > 180.0) {
            return false;
        }
        dash()->setGnss(v[0], v[1], v[2], v[3], mPlant->alt, mPlant->hdop());
        mPlant->gnss = VirtualPlant::GNSS_MANUAL;
    } else if (sub == "report" && val == "reset") {
        dash()->reportReset();
    } else if (sub == "report" && val.isEmpty()) {
        const QByteArray text = dash()->reportText().c_str();
        print(QString::fromLatin1(text));
        if (root()->mDashRun) {
            dashNode()->lispOut(text); // The console is next to the code
        }
    } else if (sub == "dash" && (args.size() == 3 || how == "new")) {
        for (auto type: dashTypes) {
            if (val == DashSim::info(type).id) {
                // Stops LispBM, which can wait for the lock
                QMetaObject::invokeMethod(root(), [root = root(), type, isNew = how == "new"]() {
                    root->dashSelect(type, isNew);
                }, Qt::QueuedConnection);
                return true;
            }
        }
        return false;
    } else {
        return false;
    }
    return true;
}

// The position of the vehicle. The other displays have no receiver, but get the positions of a log.
void VirtualVesc::dashGnss()
{
    const VirtualPlant *p = mPlant;
    if (!dash() || p->gnss == VirtualPlant::GNSS_MANUAL) {
        return;
    }
    if (p->gnss == VirtualPlant::GNSS_OFF) {
        dash()->gnssOff();
    } else if (p->moved || DashSim::info(dash()->type()).gnss) {
        dash()->setGnss(p->lat, p->lon, p->speed, p->course, p->alt, p->hdop());
    }
}

#else

// Without LispBM there is no display
VirtualVesc *VirtualVesc::withDash() { return nullptr; }
QStringList VirtualVesc::dashNames() { return QStringList(); }
QString VirtualVesc::dashId() { return QString(); }
int VirtualVesc::dashStored() const { return 0; }
QString VirtualVesc::dashDir() { return QString(); }
void VirtualVesc::dashLoad() {}
void VirtualVesc::dashSaveFlash() {}
void VirtualVesc::dashSaveConf() {}
bool VirtualVesc::dashHasFiles() const { return false; }
QString VirtualVesc::dashFilePath(const QString &) const { return QString(); }
int VirtualVesc::dashRunning() { return -1; }
bool VirtualVesc::dashRun(int, const QByteArray &) { return false; }
bool VirtualVesc::dashCmd(const QStringList &) { return false; }
void VirtualVesc::dashGnss() {}
void VirtualVesc::dashNote(const QString &) {}
void VirtualVesc::dashOpen(int) {}
void VirtualVesc::dashRunEnd() {}
void VirtualVesc::dashSetRunning(bool) {}
void VirtualVesc::dashEval(const QString &, bool) {}
void VirtualVesc::dashCreate(int) {}
void VirtualVesc::dashDelete() {}
void VirtualVesc::dashErase() {}
void VirtualVesc::dashStartEmpty() {}
#endif

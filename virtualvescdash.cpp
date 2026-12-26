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

    // Each display has its own code and settings. The Dash35B was the first one.
    mHwName = info.hwName;
    mUuid = QString("VIRTUALDASH%1").arg(t + 1).toLatin1();
    mCodeDir = mMain->mCodeDir + "/can" + QString::number(mCanId) + (t == DashSim::Dash35B ? "" : QString("_") + info.id);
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

// The display that was selected last
int VirtualVesc::dashStored() const
{
    QFile file(mCodeDir + "/dash");
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed().toInt() : 0;
}

void VirtualVesc::dashSelect(int type, bool factoryNew)
{
    dashSwap(type, factoryNew, false);

    QDir().mkpath(mCodeDir);
    QFile file(mCodeDir + "/dash");
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QByteArray::number(dash()->type()));
    }
    print(QString("The display is a %1 now, scan the CAN-bus again").arg(DashSim::info(dash()->type()).name));
}

// Replaces the display, with its stored code unless it is a new one or gets code to run
void VirtualVesc::dashSwap(int type, bool factoryNew, bool run)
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
    } else if (!run) {
        v->loadCode();
    }

    if (mSimTimer->isActive() && v->mLispRunning) {
        v->lispStart(true);
    }
}

bool VirtualVesc::dashRun(int type, const QByteArray &payload)
{
    auto v = dashNode();
    if (payload.size() + 6 > v->codeSlotMaxSize(v->mLispSlot)) {
        return false;
    }

    if (dashRunning() != type) {
        dashSwap(type, false, true);
    }
    start();
    return storeLisp(DASH_CAN_ID, payload);
}

void VirtualVesc::dashRunEnd()
{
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
    } else if (sub == "report" && val == "reset") {
        dash()->reportReset();
    } else if (sub == "report" && val.isEmpty()) {
        const QString text = QString::fromLatin1(dash()->reportText().c_str());
        print(text);
        if (root()->mDashRun && !root()->mConnected) {
            emit root()->lispPrint(DASH_CAN_ID, text); // There is no terminal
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

#else

// Without LispBM there is no display
VirtualVesc *VirtualVesc::withDash() { return nullptr; }
QStringList VirtualVesc::dashNames() { return QStringList(); }
QString VirtualVesc::dashId() { return QString(); }
int VirtualVesc::dashStored() const { return 0; }
int VirtualVesc::dashRunning() { return -1; }
bool VirtualVesc::dashRun(int, const QByteArray &) { return false; }
bool VirtualVesc::dashCmd(const QStringList &) { return false; }
void VirtualVesc::dashRunEnd() {}
void VirtualVesc::dashSetRunning(bool) {}
void VirtualVesc::dashEval(const QString &, bool) {}
void VirtualVesc::dashCreate(int) {}
void VirtualVesc::dashDelete() {}
void VirtualVesc::dashErase() {}
void VirtualVesc::dashStartEmpty() {}
#endif

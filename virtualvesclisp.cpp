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

// LispBM on the devices of the Virtual VESC. The extensions in lispBM/vl_node.c
// call the host functions here from the evaluator thread, so they lock the
// plant and the configurations. The Qt thread does not hold the lock while
// it waits for an evaluator, see processPacket.

#include "virtualvesc.h"
#include "commands.h"
#include "utility.h"
#ifdef HAS_LISPBM
#include "dashsim/dashsim.h"
#endif
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QPainter>
#include <QPointer>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickRenderControl>
#include <QQuickView>
#include <QScreen>
#include <QSettings>
#include <cmath>

extern "C" {
uint64_t vl_time_us(void);

uint32_t lbm_timestamp(void)
{
    return uint32_t(vl_time_us());
}

void vl_sleep_us(uint32_t us)
{
    QThread::usleep(us);
}
}

extern "C" uint64_t vl_time_us(void)
{
    static QElapsedTimer timer = [] { QElapsedTimer t; t.start(); return t; }();
    return uint64_t(timer.nsecsElapsed() / 1000);
}

namespace {
#ifdef HAS_LISPBM
// One per device, in the order of devices()
const vl_api_t *const lbmApis[] = {&vl0_api, &vl1_api, &vl2_api, &vl3_api, &vl4_api};

// The LispBM on the simulated chip of the display, there is one at a time
DashSim *dashNow = nullptr;
const vl_api_t dashApi = {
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

QByteArray dashProgram(DashSim::Type type)
{
    QFile file(type == DashSim::Dash35S ? ":/dashsim/dash_s31.bin" : ":/dashsim/dash_c3.bin");
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
#endif

// The main VESC of the display, and the window of the display
QPointer<VirtualVesc> dashRoot;
QPointer<QQuickView> dashWindow;

QMutex displayLock;
QHash<int, QImage> displays; // By CAN-ID
int displayFrame = 0;
}

QList<VirtualVesc*> VirtualVesc::devices()
{
    QList<VirtualVesc*> res = root()->mCanNodes;
    res.prepend(root());
    return res;
}

int VirtualVesc::canId()
{
    return mMain ? mCanId : mAppConf.getParamInt("controller_id");
}

VirtualVesc *VirtualVesc::vescOnBus(int canId)
{
    for (auto v: devices()) {
        if (v != this && root()->mCanOn && v->mHwType == HW_TYPE_VESC && v->canId() == canId) {
            return v;
        }
    }
    return nullptr;
}

DashSim *VirtualVesc::dash()
{
    for (auto v: devices()) {
        if (v->mDash) {
            return v->mDash;
        }
    }
    return nullptr;
}

QStringList VirtualVesc::dashIds()
{
    QStringList res;
#ifdef HAS_LISPBM
    for (auto type: {DashSim::Dash35B, DashSim::Dash35S, DashSim::Dash16}) {
        res.append(DashSim::info(type).id);
    }
#endif
    return res;
}

void VirtualVesc::dashCreate(int type)
{
#ifdef HAS_LISPBM
    auto t = DashSim::Type(qBound(0, type, dashIds().size() - 1));
    const QByteArray program = dashProgram(t);

    QMutexLocker locker(&displayLock);
    delete mDash;
    mDash = dashNow = new DashSim(t, reinterpret_cast<const uint8_t*>(program.constData()), size_t(program.size()));

    dashRoot = mMain;

    // Each display has its own code and settings. The Dash35B was the first one.
    mHwName = DashSim::info(t).hwName;
    mUuid = QString("VIRTUALDASH%1").arg(t + 1).toLatin1();
    mCodeDir = mMain->mCodeDir + "/can" + QString::number(mCanId) + (t == DashSim::Dash35B ? "" : QString("_") + DashSim::info(t).id);
#else
    (void)type;
#endif
}

void VirtualVesc::dashDelete()
{
#ifdef HAS_LISPBM
    QMutexLocker locker(&displayLock);
    if (mDash && dashNow == mDash) {
        dashNow = nullptr;
    }
    delete mDash;
    mDash = nullptr;
#endif
}

VirtualVesc *VirtualVesc::withDash()
{
    return dashRoot;
}

bool VirtualVesc::simOn()
{
    return dashRoot && dashRoot->mSimTimer->isActive();
}

bool VirtualVesc::terminalOn()
{
    return dashRoot && dashRoot->mConnected;
}

bool VirtualVesc::simCmd(const QString &cmd)
{
    if (!simOn()) {
        return false;
    }
    QMutexLocker locker(&dashRoot->mLock);
    dashRoot->terminalCmd("sim " + cmd);
    return true;
}

QStringList VirtualVesc::dashNames()
{
    QStringList res;
#ifdef HAS_LISPBM
    for (auto type: {DashSim::Dash35B, DashSim::Dash35S, DashSim::Dash16}) {
        res.append(DashSim::info(type).name);
    }
#endif
    return res;
}

// The display that was selected last
int VirtualVesc::dashStored() const
{
    QFile file(mCodeDir + "/dash");
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed().toInt() : 0;
}

void VirtualVesc::dashSelect(int type, bool factoryNew)
{
#ifdef HAS_LISPBM
    dashSwap(type, factoryNew, false);
    if (!dash()) {
        return;
    }

    QDir().mkpath(mCodeDir);
    QFile file(mCodeDir + "/dash");
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QByteArray::number(dash()->type()));
    }
    print(QString("The display is a %1 now, scan the CAN-bus again").arg(DashSim::info(dash()->type()).name));
#else
    (void)type; (void)factoryNew;
#endif
}

bool VirtualVesc::dashRun(int type, const QByteArray &payload)
{
#ifdef HAS_LISPBM
    for (auto v: devices()) {
        if (v->mDash && payload.size() + 6 > v->codeSlotMaxSize(v->mLispSlot)) {
            return false;
        }
    }

    if (!mDashRun || !dash() || dash()->type() != type) {
        dashSwap(type, false, true);
    }
    start();
    storeLisp(DASH_CAN_ID, payload);
    return true;
#else
    (void)type; (void)payload;
    return false;
#endif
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
#ifdef HAS_LISPBM
    return mDashRun ? int(dash()->type()) : -1;
#else
    return -1;
#endif
}

void VirtualVesc::dashSetRunning(bool running)
{
    for (auto v: devices()) {
        if (v->mDash) {
            v->lispSetRunning(running);
        }
    }
}

void VirtualVesc::dashEval(const QString &str, bool program)
{
    for (auto v: devices()) {
        if (v->mDash) {
            v->lispEval(str.toUtf8(), program);
        }
    }
}

// Replaces the display, with its stored code unless it is a new one or gets code to run
void VirtualVesc::dashSwap(int type, bool factoryNew, bool run)
{
#ifdef HAS_LISPBM
    for (auto v: mCanNodes) {
        if (!v->mDash) {
            continue;
        }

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
#else
    (void)type; (void)factoryNew; (void)run;
#endif
}

bool VirtualVesc::storeLisp(int canId, const QByteArray &payload)
{
    for (auto v: devices()) {
        if (v->canId() == canId || (canId < 0 && !v->mMain)) {
            if (payload.size() + 6 > v->codeSlotMaxSize(v->mLispSlot)) {
                return false;
            }
            v->lispStop();
            VByteArray slot;
            slot.vbAppendUint32(quint32(payload.size() - 2));
            slot.vbAppendUint16(Packet::crc16(reinterpret_cast<const unsigned char*>(payload.constData()),
                                              uint(payload.size())));
            slot.append(payload);
            v->mLispSlot = slot;
            v->mSaveTimer->start();
            v->mLispRunning = true;
            v->lispStart(true);
        }
    }
    return true;
}

void VirtualVesc::lispStart(bool loadCode)
{
    static const vl_host_t fns = {hostPrint, hostSend, hostGet, hostSet, hostConf, hostEeprom, hostDisplay};

    lispStop();

#ifdef HAS_LISPBM
    mLbm = mDash ? &dashApi : lbmApis[devices().indexOf(this)];
#endif
    if (!mLbm || !mLbm->init(&fns, this)) {
        mLbm = nullptr;
        return;
    }

    mLbmThread = QThread::create(mLbm->run);
    mLbmThread->start();

    mLbmCode = codeSlotPayload(mLispSlot);
    if (loadCode && !mLbmCode.isEmpty()) {
        mLbm->load(mLbmCode.constData(), mLbmCode.size());
#ifdef HAS_LISPBM
    } else if (mDash) {
        mDash->store(mLbmCode.constData(), mLbmCode.size());
        mDash->boot(false);
#endif
    }
}

void VirtualVesc::lispStop()
{
    if (mLbmThread) {
        mLbm->kill();
        mLbmThread->wait();
        delete mLbmThread;
        mLbmThread = nullptr;
    }
    mLbm = nullptr;

    QMutexLocker locker(&displayLock);
    displays.remove(mCanId);
    displayFrame++;
}

void VirtualVesc::lispSetRunning(bool running)
{
    mLispRunning = running;
    updateCustomConfig();
    if (running) {
        lispStart(true);
    } else {
        lispStop();
    }
}

// One expression or a special command as in the REPL, or a program with any number of expressions
void VirtualVesc::lispEval(const QByteArray &str, bool program)
{
    if (!mLbm) {
        lispStart(false);
    }
    if (str.startsWith(':') && !mDash) {
        lispOut("The special commands are not available in the Virtual VESC");
    } else if (qstrlen(str.constData()) == 0) {
        lispOut(">");
    } else if (mLbm) {
        mLbm->eval(str.constData(), program);
    } else {
        lispOut("LispBM is not running");
    }
}

void VirtualVesc::lispOut(const QByteArray &str)
{
    print(QString::fromLatin1(str), COMM_LISP_PRINT); // The bytes stay as they are
    emit root()->lispPrint(mCanId, QString::fromUtf8(str));
}

// The values that the get-extensions return on the motor controllers
void VirtualVesc::lispMock()
{
    VirtualPlant *p = mPlant;
    const int n = mCanOn ? VirtualPlant::motorCount : 1;

    vesc_mock_state_t s = {};
    s.rpm = s.rpm_fast = s.rpm_faster = p->erpm;
    s.current = s.current_dir = s.iq = p->iMotor();
    s.current_in = p->iIn;
    s.duty = p->duty;
    s.duty_abs = fabs(p->duty);
    s.vin = p->vBus;
    s.batt = p->soc;
    s.vd = p->vd;
    s.vq = p->vq;
    s.speed = p->speed;
    s.ah = p->ah;
    s.ah_chg = p->ahCharged;
    s.wh = p->wh;
    s.wh_chg = p->whCharged;
    s.temp_fet = p->tempFet;
    s.temp_mot = p->tempMotor;
    s.dist = p->dist;
    s.dist_abs = p->distAbs;
    s.ppm = p->decodedPpm;
    s.adc[0] = p->adc1;
    s.adc[1] = p->adc2;
    s.adc_decoded[0] = p->decodedAdc;
    s.adc_decoded[1] = p->decodedAdc2;
    s.imu_rpy[1] = p->slope;
    s.imu_rpy[2] = p->heading;
    s.gnss_lat = p->lat;
    s.gnss_lon = p->lon;
    s.gnss_speed = p->speed;
    s.setup_current = p->iMotor() * n;
    s.setup_current_in = p->iIn * n;
    s.setup_ah = p->ah * n;
    s.setup_ah_chg = p->ahCharged * n;
    s.setup_wh = p->wh * n;
    s.setup_wh_chg = p->whCharged * n;
    s.setup_num_vescs = n;
    strncpy(s.fault_name, Commands::faultToStr(mc_fault_code(p->fault)).toLatin1().constData(),
            sizeof(s.fault_name) - 1);

    for (auto v: devices()) {
        if (v->mLbm && v->mHwType == HW_TYPE_VESC) {
            v->mLbm->mock(&s);
        }
    }
}

// Lisp commands that wait for the evaluator, handled without the lock.
// Returns false when processPacket should continue.
bool VirtualVesc::processLisp(COMM_PACKET_ID id, VByteArray &vb)
{
    VByteArray reply;
    reply.vbAppendUint8(id);

    switch (id) {
    case COMM_LISP_ERASE_CODE:
        lispStop();
        return false;

    case COMM_LISP_SET_RUNNING:
        lispSetRunning(vb.vbPopFrontUint8());
        reply.vbAppendUint8(1);
        sendReply(reply);
        return true;

    case COMM_LISP_GET_STATS: {
        if (!mLbm) {
            return true;
        }

        bool all = vb.isEmpty() || vb.vbPopFrontUint8();
        float heap = 0.0, mem = 0.0;
        QVector<QPair<QString, double>> globals;
        mLbm->stats(&heap, &mem, &globals, [](void *h, const char *name, double val) {
            static_cast<QVector<QPair<QString, double>>*>(h)->append({name, val});
        });

        reply.vbAppendDouble16(0.0, 1e2); // CPU
        reply.vbAppendDouble16(heap, 1e2);
        reply.vbAppendDouble16(mem, 1e2);
        reply.vbAppendDouble16(0.0, 1e2); // Stack
        reply.vbAppendString(""); // Result
        for (const auto &g: globals) {
            if (reply.size() > 300) {
                break;
            }
            if (all || g.first.startsWith("vt", Qt::CaseInsensitive)) {
                reply.vbAppendString(g.first);
                reply.vbAppendDouble32Auto(g.second);
            }
        }
        sendReply(reply);
    } return true;

    case COMM_LISP_REPL_CMD:
        lispEval(vb, false);
        return true;

    case COMM_LISP_STREAM_CODE: {
        qint32 offset = vb.vbPopFrontInt32();
        qint32 totLen = vb.vbPopFrontInt32();
        qint8 restart = vb.vbPopFrontInt8();

        if (offset == 0) {
            mLbmStream.clear();
            if (!mLbm || restart > 0) {
                lispStart(restart == 2);
            }
        }

        mLbmStream.append(vb);
        reply.vbAppendInt32(offset);
        reply.vbAppendInt16(mLbm ? 0 : -1);
        sendReply(reply);

        if (mLbm && mLbmStream.size() >= totLen) {
            print("Stream done, starting...", COMM_LISP_PRINT);
            mLbm->eval(mLbmStream.constData(), true);
        }
    } return true;

    case COMM_CUSTOM_APP_DATA:
        if (mLbm) {
            mLbm->event("data-rx", 0, 0, reinterpret_cast<const uint8_t*>(vb.constData()), vb.size());
        }
        return true;

    default:
        return false;
    }
}

// Like a full link, prints and sends are dropped when the Qt thread falls behind
static bool lbmQueue(QAtomicInt &pending)
{
    if (pending.fetchAndAddRelaxed(1) >= 500) {
        pending.fetchAndAddRelaxed(-1);
        return false;
    }
    return true;
}

void VirtualVesc::hostPrint(void *host, const char *str)
{
    auto v = static_cast<VirtualVesc*>(host);
    if (!lbmQueue(v->mLbmPending)) {
        return;
    }
    QMetaObject::invokeMethod(v, [v, s = QByteArray(str)]() {
        v->mLbmPending.fetchAndAddRelaxed(-1);
        v->lispOut(s);
    }, Qt::QueuedConnection);
}

void VirtualVesc::hostSend(void *host, const char *what, int id, int arg, const uint8_t *data, int len)
{
    auto v = static_cast<VirtualVesc*>(host);
    if (!lbmQueue(v->mLbmPending)) {
        return;
    }
    QMetaObject::invokeMethod(v, [v, w = QString(what), id, arg, d = QByteArray((const char*)data, len)]() {
        v->mLbmPending.fetchAndAddRelaxed(-1);
        if (w == "send-data") {
            VByteArray vb;
            vb.vbAppendUint8(COMM_CUSTOM_APP_DATA);
            vb.append(d);
            v->sendReply(vb);
            return;
        }

        QMutexLocker locker(&v->root()->mLock);
        for (auto t: v->devices()) {
            if (t == v || !t->mLbm || !v->root()->mCanOn) {
                continue;
            }

            auto data = reinterpret_cast<const uint8_t*>(d.constData());
            if (w == "canmsg-send" && t->canId() == id) {
                t->mLbm->event("rmsg", id, arg, data, d.size());
            } else if (w.startsWith("can-send-")) {
                t->mLbm->event(w.endsWith("eid") ? "can-eid" : "can-sid", id, 0, data, d.size());
            }
        }
    }, Qt::QueuedConnection);
}

double VirtualVesc::hostGet(void *host, const char *what, int id)
{
    auto v = static_cast<VirtualVesc*>(host);
    VirtualVesc *root = v->root();
    QMutexLocker locker(&root->mLock);
    VirtualPlant *p = v->mPlant;
    const QString w(what);

    // The ADS1115 of the Dash: buttons 0 - 2 divide channel 1, button 3 pulls channel 0 down
    if (w == "ads-volts") {
        if (id == 0) {
            return (root->mButtons & 8) ? 1.0 : 3.3;
        }
        const double volts[] = {1.24, 1.65, 2.25};
        for (int i = 0;i < 3;i++) {
            if (root->mButtons & (1 << i)) {
                return volts[i];
            }
        }
        return 3.3;
    }

    if (w == "systime-hz") {
        return v->mHwType == HW_TYPE_CUSTOM_MODULE ? 1000 : 10000;
    } else if (w == "can-local-id") {
        return v->canId();
    } else if (w == "fault") {
        return p->fault;
    } else if (w == "odometer") {
        return p->odometer;
    } else if (w == "fw-major" || w == "fw-minor") {
        return w == "fw-major" ? v->mFwMajor : v->mFwMinor;
    } else if (w == "bms-msg-age") {
        return root->mCanOn ? 0.1 : 1000.0;
    }

    // Same values as COMM_BMS_GET_VALUES
    if (w.startsWith("bms-")) {
        const int n = VirtualPlant::motorCount;
        const int cells = int(p->packCells);
        if (!root->mCanOn) {
            return NAN;
        } else if (w == "bms-v-cell" || w == "bms-bal-state") {
            return id >= 0 && id < cells ? (w == "bms-v-cell" ? p->cellVoltage(id) : p->cellBalancing(id)) : NAN;
        } else if (w == "bms-temps-adc") {
            return id >= 0 && id < 4 ? p->packTempNow() + 0.4 * id : NAN;
        }
        const QHash<QString, double> bms = {
            {"bms-v-tot", p->vBus}, {"bms-v-charge", 0.0}, {"bms-i-in", p->iIn * n},
            {"bms-i-in-ic", p->iIn * n}, {"bms-ah-cnt", p->ah * n}, {"bms-wh-cnt", p->wh * n},
            {"bms-cell-num", cells}, {"bms-temp-adc-num", 4}, {"bms-temp-ic", p->packTempNow() + 4.0},
            {"bms-temp-hum", 24.0}, {"bms-hum", 41.0}, {"bms-temp-cell-max", p->packTempNow() + 1.2},
            {"bms-soc", p->soc}, {"bms-soh", p->soh}, {"bms-can-id", BMS_CAN_ID}};
        return bms.value(w, NAN);
    }

    // canget-* and the status messages of the motor controllers. The Express
    // reports speed and distance unconverted, as ERPM and tachometer counts.
    if (!v->vescOnBus(id)) {
        return NAN;
    }
    bool raw = v->mHwType == HW_TYPE_CUSTOM_MODULE;
    const QHash<QString, double> status = {
        {"can-msg-age", 0.01}, {"rpm", p->erpm}, {"current", p->iMotor()}, {"current-dir", p->iMotor()},
        {"current-in", p->iIn}, {"duty", p->duty}, {"temp-fet", p->tempFet}, {"temp-motor", p->tempMotor},
        {"vin", p->vBus}, {"speed", raw ? p->erpm : p->speed}, {"dist", raw ? p->tacho : p->dist},
        {"ppm", p->decodedPpm}, {"adc", p->adc1}};
    return status.value(w, NAN);
}

void VirtualVesc::hostSet(void *host, const char *what, int id, double value)
{
    auto v = static_cast<VirtualVesc*>(host);
    const QString w(what);

    if (w == "reboot") {
        QMetaObject::invokeMethod(v, [v]() { v->lispStart(true); }, Qt::QueuedConnection);
        return;
    }

    QMutexLocker locker(&v->root()->mLock);
    VirtualPlant *p = v->mPlant;
    VirtualVesc *t = id >= 0 ? v->vescOnBus(id) : (v->mHwType == HW_TYPE_VESC ? v : nullptr);
    if (!t) {
        return;
    }

    double iMax = t->mMcConf.getParamDouble("l_current_max");
    if (w == "alive") {
        p->alive();
    } else if (w == "current" || w == "current-rel") {
        p->setControl(VirtualPlant::CTRL_CURRENT, w == "current" ? value : value * iMax);
    } else if (w == "brake" || w == "brake-rel") {
        p->setControl(VirtualPlant::CTRL_BRAKE, w == "brake" ? value : value * iMax);
    } else if (w == "duty") {
        p->setControl(VirtualPlant::CTRL_DUTY, value);
    } else if (w == "rpm") {
        p->setControl(VirtualPlant::CTRL_RPM, value);
    }
}

bool VirtualVesc::hostConf(void *host, const char *name, double *value, bool set, bool def)
{
    auto v = static_cast<VirtualVesc*>(host);
    QMutexLocker locker(&v->root()->mLock);
    const QString n(name);

    for (auto c: {&v->mMcConf, &v->mAppConf}) {
        if (!c->hasParam(n)) {
            continue;
        }

        ConfigParams *src = !def ? c : (c == &v->mMcConf ? &v->mMcConfDefault : &v->mAppConfDefault);
        ConfigParam *p = src->getParam(n);
        bool isInt = p->type != CFG_T_DOUBLE;
        if (!set) {
            *value = isInt ? p->valInt : p->valDouble;
        } else if (p->type == CFG_T_DOUBLE) {
            c->updateParamDouble(n, *value);
        } else if (p->type == CFG_T_ENUM) {
            c->updateParamEnum(n, int(*value));
        } else if (p->type == CFG_T_BOOL) {
            c->updateParamBool(n, *value != 0.0);
        } else {
            c->updateParamInt(n, int(*value));
        }
        return isInt;
    }

    if (set) {
        v->mOtherConf[n] = *value;
    } else {
        *value = v->mOtherConf.value(n);
    }
    return false;
}

bool VirtualVesc::hostEeprom(void *host, int addr, uint32_t *value, bool store)
{
    auto v = static_cast<VirtualVesc*>(host);
    if (addr < 0 || addr >= (v->mHwType == HW_TYPE_CUSTOM_MODULE ? 512 : 256)) {
        return false;
    }

    QMutexLocker locker(&v->root()->mLock);
    if (store) {
        v->mEeprom[addr] = *value;
        QMetaObject::invokeMethod(v->mSaveTimer, "start", Qt::QueuedConnection);
    } else if (v->mEeprom.contains(addr)) {
        *value = v->mEeprom.value(addr);
    } else if (v->mHwType == HW_TYPE_CUSTOM_MODULE) {
        *value = 0xFFFFFFFF; // Erased flash on the Express, -1 or NaN
    } else {
        return false;
    }
    return true;
}

// All displays are the 480x320 of the Dash 35B
void VirtualVesc::hostDisplay(void *host, int x, int y, int w, int h, const uint32_t *rgb, uint32_t color)
{
    auto v = static_cast<VirtualVesc*>(host);
    QMutexLocker locker(&displayLock);
    QImage &img = displays[v->mCanId];
    if (img.isNull()) {
        img = QImage(480, 320, QImage::Format_RGB32);
        img.fill(Qt::black);
    }

    if (!rgb) {
        img.fill(QColor(QRgb(color)));
    } else {
        for (int j = qMax(0, -y);j < h && y + j < img.height();j++) {
            QRgb *line = reinterpret_cast<QRgb*>(img.scanLine(y + j));
            for (int i = qMax(0, -x);i < w && x + i < img.width();i++) {
                line[x + i] = 0xFF000000 | rgb[j * w + i];
            }
        }
    }
    displayFrame++;
}

VirtualDisplay::VirtualDisplay(QQuickItem *parent) :
    QQuickPaintedItem(parent), mWindowOpen(windowOpen()), mCanId(-1), mFrame(-1), mDashFrame(0)
{
    auto timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this]() {
        if (mWindowOpen != windowOpen()) {
            mWindowOpen = windowOpen();
            emit windowOpenChanged();
        }

        QMutexLocker locker(&displayLock);
#ifdef HAS_LISPBM
        if (mCanId == VirtualVesc::DASH_CAN_ID && dashNow) {
            const auto &info = DashSim::info(dashNow->type());
            const bool on = VirtualVesc::simOn();
            QVariantMap dash = {{"name", info.name}, {"id", info.id}, {"width", info.width}, {"height", info.height},
                                {"buttons", info.buttons}, {"lever", info.lever}, {"on", on},
                                {"terminal", VirtualVesc::terminalOn()}};
            std::vector<uint32_t> rgb;
            double light = on ? dashNow->backlight() : 0.0; // Without power it is dark
            if (dash != mDash) {
                mDashFrame = 0;
            }
            if (dashNow->picture(rgb, &mDashFrame) || light != mLight) {
                if (!rgb.empty()) {
                    mImage = QImage(reinterpret_cast<const uchar*>(rgb.data()), info.width, info.height,
                                    QImage::Format_RGB32).copy();
                }
                mLight = light;
                update();
            }

            const auto r = dashNow->report();
            QStringList problems;
            for (const auto &w: r.warnings) {
                problems.append(QString::fromLatin1(w.c_str()));
            }
            QStringList notes;
            for (const auto &n: r.notes) {
                notes.append(QString::fromLatin1(n.c_str()));
            }
            const QVariantMap load = {
                {"pressed", dashNow->buttonsPressed()}, {"notes", notes},
                {"running", r.running}, {"load", r.load}, {"loadMax", r.loadMax}, {"gc", r.gcLoad},
                {"busyMax", r.busyMax}, {"busyThread", QString::fromLatin1(r.busyThread.c_str())}, {"cells", r.cells},
                {"cellsUsed", r.cellsUsed}, {"cellsUsedMax", r.cellsUsedMax}, {"memory", r.memory},
                {"memoryUsed", r.memoryUsed}, {"memoryUsedMax", r.memoryUsedMax}, {"images", r.images},
                {"hostLoad", r.hostLoad}, {"errors", r.errors}, {"problems", problems}};
            bool changed = dash != mDash || load != mLoad;
            mDash = dash;
            mLoad = load;
            locker.unlock();
            if (changed) {
                emit dashChanged();
            }
            return;
        }
#endif
        if (displayFrame != mFrame) {
            mFrame = displayFrame;
            mImage = displays.value(mCanId);
            update();
        }
    });
    timer->start(50);
}

bool VirtualDisplay::windowOpen()
{
    return dashWindow && dashWindow->isVisible();
}

void VirtualDisplay::setWindowOpen(bool open)
{
    if (open == windowOpen()) {
        return;
    }
    if (!open) {
        dashWindow->close();
        return;
    }

    // It goes with the window of the page
    QWindow *owner = nullptr;
    if (window()) {
        owner = QQuickRenderControl::renderWindowFor(window());
        for (owner = owner ? owner : window();owner->parent();owner = owner->parent()) {}
    }
    openWindow(owner);
}

void VirtualDisplay::openWindow(QWindow *owner)
{
    if (windowOpen()) {
        return;
    }

    auto w = new QQuickView;
    dashWindow = w;
    w->setTitle(tr("Simulated Display"));
    w->setColor(Utility::getAppQColor("darkBackground"));
    w->engine()->rootContext()->setContextProperty("Utility", new Utility(w));
    w->setResizeMode(QQuickView::SizeRootObjectToView);
    w->setSource(QUrl("qrc:/res/virtual_vesc/DashWindow.qml"));

    // Above its owner, and it closes when VESC Tool does
    if (owner) {
        w->setTransientParent(owner);
    }

    w->setMinimumSize(QSize(440, 460));
    const QRect last = QSettings().value("simDisplayWindow").toRect();
    if (last.isValid() && QGuiApplication::screenAt(last.center())) {
        w->setGeometry(last);
    } else {
        w->resize(520, 680);
    }

    connect(w, &QWindow::visibleChanged, w, [w](bool visible) {
        if (!visible) {
            QSettings().setValue("simDisplayWindow", w->geometry());
            w->deleteLater();
            if (dashRoot) {
                dashRoot->dashRunEnd();
            }
        }
    });
    connect(qApp, &QCoreApplication::aboutToQuit, w, [w]() { delete w; });
    w->show();
}

void VirtualDisplay::paint(QPainter *painter)
{
    if (!mImage.isNull()) {
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->drawImage(boundingRect(), mImage);
#ifdef HAS_LISPBM
        // Dimmed, but not as dark as it would be next to daylight
        if (mCanId == VirtualVesc::DASH_CAN_ID) {
            painter->fillRect(boundingRect(), QColor(0, 0, 0, int(255 * (mLight > 0.0 ? 0.5 * (1.0 - mLight) : 1.0))));
        }
#endif
    }
}

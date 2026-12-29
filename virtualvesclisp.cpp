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
#include <QElapsedTimer>
#include <QStorageInfo>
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

#ifdef HAS_LISPBM
// One per device, in the order of devices()
static const vl_api_t *const lbmApis[] = {&vl0_api, &vl1_api, &vl2_api, &vl3_api, &vl4_api};
#endif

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

QByteArray VirtualVesc::storedLisp(int canId)
{
    for (auto v: devices()) {
        if (v->mCanId == canId) {
            const int size = int(v->codeSlotPayload(v->mLispSlot).size());
            return size > 0 ? v->mLispSlot.mid(6, size + 2) : QByteArray(); // With the flags
        }
    }
    return QByteArray();
}

bool VirtualVesc::storeLisp(int canId, const QByteArray &payload)
{
    for (auto v: devices()) {
        if (v->canId() == canId || (canId < 0 && !v->mMain)) {
            if (payload.size() + 6 > v->codeSlotMaxSize(v->mLispSlot)) {
                return false;
            }
            v->lispStop();
            v->dashErase();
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
    // Nothing shows what the devices draw. The display has a simulated chip of its own, see virtualvescdash.cpp.
    static const vl_host_t fns = {hostPrint, hostSend, hostGet, hostSet, hostConf, hostEeprom, nullptr, nullptr};
    static const vl_host_t fnsExpress = {hostPrint, hostSend, hostGet, hostSet, hostConf, hostEeprom, nullptr, hostFile};

    lispStop();
    mNotSent.clear();

#ifdef HAS_LISPBM
    mLbm = mDash ? dashApi() : lbmApis[devices().indexOf(this)];
#endif
    if (!mLbm || !mLbm->init(mHwType == HW_TYPE_CUSTOM_MODULE ? &fnsExpress : &fns, this)) {
        mLbm = nullptr;
        return;
    }

    mLbmThread = QThread::create(mLbm->run);
    mLbmThread->start();

    mLbmCode = codeSlotPayload(mLispSlot);
    if (loadCode && !mLbmCode.isEmpty()) {
        mLbm->load(mLbmCode.constData(), mLbmCode.size());
    } else if (mDash) {
        dashStartEmpty();
    }
}

void VirtualVesc::lispStop()
{
    if (mLbmThread) {
        mLbm->kill();
        // As the firmware does it when a function runs without an end
        if (!mLbmThread->wait(2000)) {
            mLbmThread->terminate();
            mLbmThread->wait();
            lispOut("Killed LispBM as it didn't stop when asked to");
        }
        delete mLbmThread;
        mLbmThread = nullptr;
        mFiles.clear();
        dashSaveFlash();
    }
    mLbm = nullptr;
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
            if (!mDash) { // Which prints it when it has the code
                print("Stream done, starting...", COMM_LISP_PRINT);
            }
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

namespace {
// What the status messages of a motor controller have, and with which resolution
struct StatusValue { int msg; QString name; double scale; };
const QList<StatusValue> statusValues = {
    {1, "rpm", 1.0}, {1, "speed", 1e3}, {1, "current", 10.0}, {1, "current-dir", 10.0}, {1, "duty", 1e3},
    {4, "temp-fet", 10.0}, {4, "temp-motor", 10.0}, {4, "current-in", 10.0},
    {5, "vin", 10.0}, {5, "tacho", 1.0}, {5, "dist", 1e3},
    {6, "ppm", 1e3}, {6, "adc0", 1e3}, {6, "adc1", 1e3}, {6, "adc2", 1e3}};
}

// Sends the messages that are due now, as the applications of the devices are configured
void VirtualVesc::canSend()
{
    const double dt = mSimTimer->interval() / 1000.0, now = mSimSteps * dt;
    auto due = [&](double rate) { return floor(now * rate) != floor((now - dt) * rate); };
    const VirtualPlant *p = mPlant;
    if (!mCanOn) {
        return;
    }

    for (auto v: devices()) {
        if (v->mHwType != HW_TYPE_VESC || v->mAppConf.getParamEnum("can_mode") != 0) {
            continue;
        }
        int msgs = 0;
        for (const QString &r: {"1", "2"}) {
            msgs |= due(v->mAppConf.getParamInt("can_status_rate_" + r)) ? v->mAppConf.getParamInt("can_status_msgs_r" + r) : 0;
        }
        if (msgs == 0) {
            continue;
        }
        const QHash<QString, double> values = {
            {"rpm", p->erpm}, {"speed", p->speed}, {"current", p->iMotor()}, {"current-dir", p->iMotor()},
            {"duty", p->duty}, {"temp-fet", p->tempFet}, {"temp-motor", p->tempMotor}, {"current-in", p->iIn},
            {"vin", p->vBus}, {"tacho", p->tacho}, {"dist", p->dist},
            {"ppm", p->decodedPpm}, {"adc0", p->adc1}, {"adc1", p->adc2}, {"adc2", 0.0}};
        auto &rx = mCanRx[v->canId()];
        for (int i = 1;i <= 6;i++) {
            if (msgs >> (i - 1) & 1) {
                rx["age" + QString::number(i)] = now;
            }
        }
        for (const auto &s: statusValues) {
            if (msgs >> (s.msg - 1) & 1) {
                rx[s.name] = round(values.value(s.name) * s.scale) / s.scale;
            }
        }
    }

    // Same values as COMM_BMS_GET_VALUES
    if (mBmsOn && due(10.0)) {
        const int n = VirtualPlant::motorCount;
        QHash<QString, double> bms = {
            {"age1", now}, {"bms-v-tot", p->vBus}, {"bms-v-charge", p->charge > 0.0 ? p->vBus + 0.5 : 0.0},
            {"bms-i-in", p->packCurrent()}, {"bms-i-in-ic", p->packCurrent()}, {"bms-ah-cnt", p->ah * n}, {"bms-wh-cnt", p->wh * n},
            {"bms-cell-num", int(p->packCells)}, {"bms-temp-adc-num", 4}, {"bms-temp-ic", p->packTempNow() + 4.0},
            {"bms-temp-hum", 24.0}, {"bms-hum", 41.0}, {"bms-temp-cell-max", p->packTempNow() + 1.2},
            {"bms-soc", p->soc}, {"bms-soh", p->soh}, {"bms-can-id", BMS_CAN_ID}};
        for (int i = 0;i < int(p->packCells);i++) {
            bms[QString("bms-v-cell%1").arg(i)] = p->cellVoltage(i);
            bms[QString("bms-bal-state%1").arg(i)] = p->cellBalancing(i);
        }
        for (int i = 0;i < 4;i++) {
            bms[QString("bms-temps-adc%1").arg(i)] = p->packTempNow() + 0.4 * i;
        }
        mCanRx[BMS_CAN_ID] = bms;
    }
}

// A value that is 0 looks like a mistake in the code when the motor controller is not set up to send it
void VirtualVesc::noteNotSent(const QString &function, const QString &value, int canId)
{
    auto t = vescOnBus(canId);
    for (const auto &s: statusValues) {
        if (t && s.name == value && !mNotSent.contains(function) &&
                !((t->mAppConf.getParamInt("can_status_msgs_r1") | t->mAppConf.getParamInt("can_status_msgs_r2")) >> (s.msg - 1) & 1)) {
            mNotSent.insert(function);
            dashNote(tr("canget-%1 has no value, as the ESC with CAN ID %2 does not send status message %3. The setup "
                        "wizard turns on 1 to 4, and the others are in App Settings, General, Can Messages Rate 1").
                     arg(function).arg(canId).arg(s.msg));
        }
    }
}

double VirtualVesc::hostGet(void *host, const char *what, int id)
{
    auto v = static_cast<VirtualVesc*>(host);
    VirtualVesc *root = v->root();
    QMutexLocker locker(&root->mLock);
    VirtualPlant *p = v->mPlant;
    const QString w(what);

    if (w == "ads-volts") {
        return 3.3; // Nothing is connected
    } else if (w == "systime-hz") {
        return v->mHwType == HW_TYPE_CUSTOM_MODULE ? 1000 : 10000;
    } else if (w == "can-local-id") {
        return v->canId();
    } else if (w == "fault") {
        return p->fault;
    } else if (w == "odometer") {
        return p->odometer;
    } else if (w == "fw-major" || w == "fw-minor") {
        return w == "fw-major" ? v->mFwMajor : v->mFwMinor;
    } else if (w == "can-ping") {
        for (auto t: v->devices()) {
            if (t != v && root->onBus(t) && t->canId() == id) {
                return t->mHwType;
            }
        }
        return NAN;
    }

    const double now = root->mSimSteps * root->mSimTimer->interval() / 1000.0;
    if (w.startsWith("bms-")) {
        const auto bms = root->mCanRx.value(BMS_CAN_ID);
        return w == "bms-msg-age" ? now - bms.value("age1") : bms.value(w, bms.value(w + QString::number(id), NAN));
    }

    // canget-* and the status messages of the motor controllers. The ADC input and the message are in the upper bits.
    const auto rx = root->mCanRx.value(id & 0xff);
    if (w == "can-msg-age") {
        return now - rx.value("age" + QString::number(id >> 8), NAN);
    }
    // The Express reports speed and distance unconverted, as ERPM and tachometer counts
    const bool raw = v->mHwType == HW_TYPE_CUSTOM_MODULE;
    const QString name = w == "adc" ? w + QString::number(id >> 8) :
                         (raw && w == "speed" ? "rpm" : (raw && w == "dist" ? "tacho" : w));
    if (!rx.contains(name)) {
        v->noteNotSent(w, name, id & 0xff);
    }
    return rx.value(name, NAN);
}

void VirtualVesc::hostSet(void *host, const char *what, int id, double value)
{
    auto v = static_cast<VirtualVesc*>(host);
    const QString w(what);

    if (w == "reboot") {
        QMetaObject::invokeMethod(v, [v]() { v->lispStart(true); }, Qt::QueuedConnection);
        return;
    } else if (w == "conf-store") {
        v->dashSaveConf();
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

int VirtualVesc::hostFile(void *host, const char *op, int file, const char *path, void *data, int num)
{
    auto v = static_cast<VirtualVesc*>(host);
    const QString o(op), root = v->sdPath(""), name = path ? v->sdPath(QString::fromUtf8(path)) : "";
    const auto all = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden;
    if (path) {
        if (name.isEmpty() || !QDir().mkpath(root)) {
            return 0;
        } else if (o == "open") {
            // As many as in the firmware
            if (v->mFiles.size() >= 5) {
                return VL_FILE_TOO_MANY;
            }
            const QByteArray m = static_cast<const char*>(data);
            auto f = std::make_shared<QFile>(name);
            if (!f->open((m.contains('+') ? QIODevice::ReadWrite : (m.startsWith('r') ? QIODevice::ReadOnly : QIODevice::WriteOnly)) |
                         (m.startsWith('r') ? QIODevice::ExistingOnly : (m.startsWith('a') ? QIODevice::Append : QIODevice::Truncate)))) {
                return 0;
            }
            const int n = v->mFiles.isEmpty() ? 1 : v->mFiles.lastKey() + 1;
            v->mFiles.insert(n, f);
            return n;
        } else if (o == "mkdir") {
            return QDir().mkdir(name);
        } else if (o == "rm") {
            // The firmware removes everything with an empty path, here that is more likely a mistake
            return name != root && (QFileInfo(name).isDir() ? QDir(name).removeRecursively() : QFile::remove(name));
        } else if (o == "rename") {
            const QString to = v->sdPath(QString::fromUtf8(static_cast<const char*>(data)));
            return name != root && !to.isEmpty() && QDir().rename(name, to);
        } else if (o == "size") {
            const QFileInfo fi(name);
            *static_cast<int32_t*>(data) = fi.isFile() ? int32_t(fi.size()) : -1;
        } else if (o == "dir") {
            v->mDirNow = QDir(name).entryInfoList(all, QDir::Name);
        } else if (o == "space") {
            const QStorageInfo info(root);
            static_cast<int*>(data)[0] = int(info.bytesAvailable() >> 20);
            static_cast<int*>(data)[1] = int(info.bytesTotal() >> 20);
        }
        return 1;
    } else if (o == "entry") {
        if (num < 0 || num >= v->mDirNow.size()) {
            return 0;
        }
        const QFileInfo &fi = v->mDirNow.at(num);
        auto entry = static_cast<vl_dir_entry_t*>(data);
        qstrncpy(entry->name, fi.fileName().toUtf8().constData(), sizeof(entry->name));
        entry->is_dir = fi.isDir();
        entry->size = fi.isDir() ? int(QDir(fi.filePath()).entryList(all).size()) : int(fi.size());
        return 1;
    }

    auto f = v->mFiles.value(file);
    if (!f) {
        return VL_FILE_NOT_OPEN;
    } else if (o == "close") {
        v->mFiles.remove(file);
    } else if (o == "sync") {
        return f->flush();
    } else if (o == "tell") {
        return int(f->pos());
    } else if (o == "seek") {
        return f->pos() + num < 0 ? VL_FILE_NO_SEEK : f->seek(num >= 0 ? num : f->size() + num);
    } else if (o == "read") {
        return int(qMax(f->read(static_cast<char*>(data), num), qint64(0)));
    } else if (o == "readline") {
        const qint64 len = f->readLine(static_cast<char*>(data), num);
        return len > 0 ? int(len) + 1 : 0; // With the end of the string
    } else if (o == "write") {
        return f->write(static_cast<const char*>(data), num) == num;
    } else if (o == "size") {
        *static_cast<int32_t*>(data) = int32_t(f->size());
    }
    return 1;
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

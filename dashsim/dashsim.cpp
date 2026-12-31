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

#include "dashsim.h"
#include "guest/dash_host.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>

using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

namespace {
const DashSim::Info infos[] = {
    {"Dash35B", "35b", "VDisp 900", "ESP32-C3", 480, 320, 4, false, false, 160.0},
    {"Dash35S", "35s", "Dash35S", "ESP32-S31", 480, 320, 4, false, true, 320.0},
    {"Dash16", "16", "Dash16", "ESP32-C3", 172, 320, 2, true, false, 160.0},
};

// The C3 has one cache of 16 kB for code and constants in the flash, and calculates with floats in software. The
// S31 has a cache for each, an FPU, and LispBM in external memory.
const Rv32::Timing cpuTimings[] = {
    {1, 2, 1, 2, 0, 10, 0, 0, 190, 0, 5, 64, 0, 8},
    {1, 1, 1, 2, 1, 10, 1, 12, 500, 90, 6, 64, 256, 4},
};

// Clock cycles for what is not in the program of the simulated chip
struct Cost {
    int tick;           // Tick interrupt and the other tasks, every ms
    int task;           // Switch between tasks
    int mutex;
    int print, printChar;
    double i2c;         // Overhead of a transfer in microseconds
    double pinSetup;    // Dedicated GPIO bundle, microseconds
    double spi;         // Overhead of a transfer in microseconds
    double flashWord;   // Write of one word, microseconds
    double flashSector; // Erase and write of 4 kB, microseconds
};

const Cost costs[] = {
    {1500, 300, 180, 4000, 60, 110.0, 15.0, 14.0, 60.0, 60000.0},
    {1500, 300, 180, 4000, 60, 60.0, 8.0, 10.0, 60.0, 60000.0},
};

const double i2cClock = 0.4, spiClock = 40.0, lcdClock = 10.0; // MHz
const uint32_t sectorSize = 4096;

// Buttons, in seconds. Presses and pauses by hand have the length they had up to these, which is more than a long press
// and a double click need, and at least the shortest.
const double buttonShortest = 0.06, buttonPause = 0.4, buttonPress = 1.5;
const uint32_t stackPattern = 0xA5A5A5A5;
}

const DashSim::Info &DashSim::info(Type type)
{
    return infos[type];
}

DashSim::DashSim(Type type, const uint8_t *program, size_t len) :
    mType(type), mInfo(infos[type]), mCpu(cpuTimings[type == Dash35S], this)
{
    // As set up by the packages on their first start
    mConf = {{"controller_id", 4}, {"can_baud_rate", 2}, {"can_status_rate_hz", 0}, {"wifi_mode", 0},
             {"use_tcp_local", 0}, {"use_tcp_hub", 0}, {"tcp_hub_port", 65101}, {"ble_mode", 1}, {"ble_mode_lbm", 0},
             {"ble_pin", 123456}, {"ble_service_capacity", 3}, {"ble_chr_descr_capacity", 10}};
    mConfStored = mConf;
    mTickCycles = us(1000.0);

    auto region = [](Rv32::Region &r, uint32_t base, uint32_t size) {
        r.base = base;
        r.size = size;
        r.mem.assign(size + 8, 0);
    };
    region(mCpu.ram, DASH_RAM, DASH_RAM_SIZE);
    region(mCpu.rom, DASH_ROM, 0x10000);
    region(mCpu.flash, DASH_FLASH, uint32_t(len));
    region(mCpu.lisp, DASH_LISP, DASH_LISP_SIZE);
    region(mCpu.mbox, DASH_MBOX, DASH_MBOX_SIZE);
    region(mCpu.psram, DASH_PSRAM, type == Dash35S ? DASH_PSRAM_SIZE : 0);
    memcpy(mCpu.flash.mem.data(), program, len);
    mCpu.lisp.mem.assign(DASH_LISP_SIZE + 8, 0xFF);

    auto head = reinterpret_cast<const dash_header_t*>(mCpu.flash.mem.data());
    memcpy(mCpu.rom.mem.data(), mCpu.ptr(head->seg[0].offset, head->seg[0].size), head->seg[0].size);
    mCpu.addCode(DASH_FLASH, uint32_t(len));
    mCpu.addCode(DASH_ROM, head->seg[0].size);
    mPicture.assign(size_t(mInfo.width * mInfo.height), 0xFF000000);
}

DashSim::~DashSim()
{
    kill();
}

// Start of the chip. The state of the display stays when only the code starts again.
bool DashSim::init(const vl_host_t *fns, void *host)
{
    auto head = reinterpret_cast<const dash_header_t*>(mCpu.flash.mem.data());
    if (head->magic != DASH_MAGIC || head->version != DASH_VERSION) {
        return false;
    }

    std::lock_guard<std::mutex> lock(mLock);
    mFns = fns;
    mHost = host;
    mKill = false;
    mCrashed = false;
    mQueue.clear();
    mStubs.clear();
    closeFiles();

    std::fill(mCpu.ram.mem.begin(), mCpu.ram.mem.end(), 0);
    memcpy(mCpu.ptr(head->seg[1].vma, head->seg[1].size), mCpu.ptr(head->seg[1].offset, head->seg[1].size),
           head->seg[1].size);
    mCpu.reset();

    auto mbox = reinterpret_cast<dash_mbox_t*>(mCpu.mbox.mem.data());
    if (mPower) {
        mPower = false;
        mConf = mConfStored;
        mbox->display = 0;
        mPull = false;
        mPins.clear();
        mPwmPin.clear();
        mMounted = hasFiles();
        panelReset();
        mBacklight = 0.0;

        // The memory that LispBM gets is decided when the display starts
        bool wifi = mConf["wifi_mode"] > 0.5;
        bool ble = mConf["ble_mode"] > 0.5 || mConf["ble_mode_lbm"] > 0.5;
        if (mType == Dash35S) {
            mCells = 32768;
            mMemoryKb = 2048;
        } else {
            mCells = wifi && ble ? 2560 : 5120;
            mMemoryKb = wifi && ble ? 32 : (wifi || ble ? 64 : 86);
        }
    }

    for (Task &t: mTasks) {
        t = Task();
        memset(&t.cpu, 0, sizeof(t.cpu));
        t.cpu.x[4] = head->tp;
    }
    mTasks[0].cpu.pc = head->command;
    mTasks[0].cpu.x[2] = head->command_sp;
    mTasks[0].state = Ready;
    mTasks[1].cpu.pc = head->eval;
    mTasks[1].cpu.x[2] = head->eval_sp;
    for (uint32_t a = head->eval_sp - head->eval_stack_size - 8192;a < head->eval_sp;a += 4) {
        mCpu.write32(a, stackPattern);
    }

    {
        std::lock_guard<std::mutex> gnss(mGnssLock);
        gnssMove();
        mGnss.time = 0.0;
    }
    mCpu.cycles = 0;
    mTicks = 0;
    mTickNext = mTickCycles;
    mSpi.clear();
    std::fill(std::begin(mJobFree), std::end(mJobFree), 0);
    mWorker = mTransfer = 0;
    mRawSpeed = 0;
    {
        std::lock_guard<std::mutex> buttons(mButtonLock);
        for (Button &b: mButtons) {
            b.edges.clear();
            b.on = b.hand;
            b.changed = b.read = 0;
            b.reads = 2;
        }
    }
    mBusy = mGc = mWait = mBusyStart = mSecond = 0;
    mBusyThreads.clear();
    mImages = mOverload = 0;
    mHeapUse = mMemUse = 0.0f;

    std::lock_guard<std::mutex> rep(mReportLock);
    mReport = Report();
    mReport.running = true;
    mReport.cells = int(mCells);
    mReport.memory = int(mMemoryKb * 1024);
    mReport.stack = int(head->eval_stack_size);
    mLoads.clear();
    mWarned.clear();
    mForget = false;
    mForgetGc = 0;
    return true;
}

void DashSim::kill()
{
    std::lock_guard<std::mutex> lock(mLock);
    mKill = true;
    mWake.notify_all();
}

void DashSim::powerCycle()
{
    std::lock_guard<std::mutex> lock(mLock);
    mPower = true;
}

void DashSim::factoryReset()
{
    std::lock_guard<std::mutex> lock(mLock);
    mConfStored["wifi_mode"] = 2;
    mConfStored["ble_mode"] = 1;
    mConfStored["ble_mode_lbm"] = 0;
    mConfStored["controller_id"] = 2;
    mPower = true;
}

void DashSim::erase()
{
    std::fill(mCpu.lisp.mem.begin(), mCpu.lisp.mem.end(), 0xFF);
}

bool DashSim::post(Cmd cmd, bool wait)
{
    std::unique_lock<std::mutex> lock(mLock);
    if (mKill || mCrashed || mQueue.size() > 500) {
        return false;
    }
    if (!wait) {
        mQueue.push_back(std::move(cmd));
        mWake.notify_all();
        return true;
    }

    // The call is over when done is called, which run() also does when it stops
    struct Wait { bool done = false, ok = false; } res;
    cmd.done = std::make_shared<std::function<void(bool)>>([this, &res](bool ok) {
        res.done = true;
        res.ok = ok;
        mWake.notify_all();
    });
    mQueue.push_back(std::move(cmd));
    mWake.notify_all();
    mWake.wait(lock, [&res]() { return res.done; });
    return res.ok;
}

// The payload of the Lisp slot: the code, the imports and their data. The same code again keeps its image.
bool DashSim::store(const char *code, int len)
{
    uint8_t *flash = mCpu.lisp.mem.data();
    if (len < 0 || uint32_t(len) + 8 > DASH_LISP_SIZE) {
        print("The code does not fit in the 512 kB for LispBM on the display");
        return false;
    }
    if (len == 0) {
        erase();
    } else if (memcmp(flash + 8, code, size_t(len)) != 0 || mCpu.read32(DASH_LISP) != uint32_t(len)) {
        erase();
        uint32_t size = uint32_t(len);
        memcpy(flash, &size, 4);
        memcpy(flash + 8, code, size_t(len));
    }
    mCodeLen = uint32_t(len);
    return true;
}

bool DashSim::boot(bool loadCode)
{
    Cmd cmd;
    cmd.cmd = CMD_START;
    cmd.arg = loadCode;
    cmd.id = 1;
    return post(cmd, false);
}

bool DashSim::eval(const char *str, bool program)
{
    Cmd cmd;
    cmd.cmd = program ? CMD_STREAM : CMD_REPL;
    cmd.data.assign(str, str + strlen(str) + 1);
    return post(cmd, false);
}

void DashSim::stats(float *heap, float *mem, void *host, void (*global)(void *, const char *, double))
{
    {
        std::lock_guard<std::mutex> lock(mLock);
        mStatsHost = host;
        mStatsGlobal = global;
    }
    Cmd cmd;
    cmd.cmd = CMD_STATS;
    cmd.arg = global != nullptr;
    post(cmd, true);
    std::lock_guard<std::mutex> lock(mLock);
    mStatsGlobal = nullptr;
    *heap = mHeapUse;
    *mem = mMemUse;
}

void DashSim::event(const char *what, int id, int arg, const uint8_t *data, int len)
{
    Cmd cmd;
    std::string w(what);
    cmd.cmd = CMD_EVENT;
    cmd.what = w == "rmsg" ? EVENT_RMSG : (w == "data-rx" ? EVENT_DATA_RX : (w == "can-sid" ? EVENT_CAN_SID : EVENT_CAN_EID));
    cmd.id = id;
    cmd.arg = arg;
    cmd.data.assign(data, data + len);
    post(cmd, false);
}

int DashSim::threads(bool *done)
{
    Cmd cmd;
    cmd.cmd = CMD_THREADS;
    bool ok = post(cmd, true);
    std::lock_guard<std::mutex> lock(mLock);
    *done = !ok || mThreadsDone;
    return ok ? mThreads : 0;
}

void DashSim::names(void *h, void (*name)(void *, const char *))
{
    {
        std::lock_guard<std::mutex> lock(mLock);
        mStatsHost = h;
        mStatsName = name;
    }
    Cmd cmd;
    cmd.cmd = CMD_NAMES;
    post(cmd, true);
    std::lock_guard<std::mutex> lock(mLock);
    mStatsName = nullptr;
}

void DashSim::setButton(int button, bool on)
{
    std::lock_guard<std::mutex> lock(mButtonLock);
    Button &b = mButtons[button & 3];
    if (b.hand == on) {
        return;
    }
    auto now = Clock::now();
    double passed = std::chrono::duration<double>(now - b.moved).count();
    if (!on && passed > 0.9) {
        passed += 0.15; // The window can notice the press late, and what is held for a second is meant as a long press
    }
    b.edges.push_back({on, std::max(std::min(passed, on ? buttonPause : buttonPress), buttonShortest)});
    b.hand = on;
    b.moved = now;
}

void DashSim::press(int button, double seconds, int times)
{
    std::lock_guard<std::mutex> lock(mButtonLock);
    Button &b = mButtons[button & 3];
    for (int i = 0;i < times;i++) {
        b.edges.push_back({true, i > 0 ? 0.1 : buttonShortest});
        b.edges.push_back({false, seconds});
    }
    b.hand = false;
    b.moved = Clock::now();
}

int DashSim::buttonsPressed()
{
    std::lock_guard<std::mutex> lock(mButtonLock);
    int res = 0;
    for (int i = 0;i < 4;i++) {
        res |= int(mButtons[i].on) << i;
    }
    return res;
}

void DashSim::setLever(double pos)
{
    mLever = 0.45 + pos * (2.1 - 0.45);
}

double DashSim::backlight()
{
    return mBacklight;
}

bool DashSim::picture(std::vector<uint32_t> &rgb, uint32_t *frame)
{
    if (*frame == mFrame) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mPanelLock);
    *frame = mFrame;
    if (mDisplayOn) {
        rgb = mPicture;
    } else {
        rgb.assign(mPicture.size(), 0xFF000000);
    }
    return true;
}

// The thread of the chip

void DashSim::run()
{
    auto head = reinterpret_cast<const dash_header_t*>(mCpu.flash.mem.data());
    auto wallBase = Clock::now();
    uint64_t base = mCpu.cycles;
    auto wall = [&](uint64_t cycles) {
        return wallBase + std::chrono::nanoseconds(int64_t(double(cycles - base) * 1000.0 / mInfo.mhz));
    };
    auto hostLast = wallBase;
    double hostBusy = 0.0;
    uint64_t hostCycles = 0;

    for (;;) {
        Task &command = mTasks[0];
        {
            std::lock_guard<std::mutex> lock(mLock);
            if (mKill || mCrashed) {
                break;
            }
            if (command.state == Command && !mQueue.empty()) {
                start();
            }
        }

        for (int i = 0;i < 4;i++) {
            Task &t = mTasks[i];
            if (t.state == Sleep && mCpu.cycles >= t.wake) {
                t.state = Ready;
                if (i == 1 && t.idle) {
                    mBusyStart = mCpu.cycles;
                } else if (i >= 2) {
                    t.cycles = std::max(t.cycles, t.wake);
                }
            } else if (t.state == Lock && mCpu.read32(t.lock) == 0) {
                mCpu.write32(t.lock, uint32_t(i + 1));
                t.state = Ready;
                if (i >= 2) {
                    t.cycles = mCpu.cycles;
                }
            }
        }

        mTask = command.state == Ready ? &command : (mTasks[1].state == Ready ? &mTasks[1] : nullptr);
        if (mTask) {
            uint64_t from = mCpu.cycles;
            uint64_t limit = std::min(mTickNext, from + mTickCycles / 4);
            if (mTask != &command && command.state == Sleep) {
                limit = std::min(limit, std::max(command.wake, from + 1));
            }

            uint32_t ctx = mCpu.read32(head->ctx_running);
            bool gc = ctx && (mCpu.read32(ctx + head->ctx_state) & head->gc_bit);
            Rv32::Stop stop = mCpu.run(mTask->cpu, limit);
            if (mTask != &command) {
                account(from, gc);
            }
            if (stop == Rv32::StopFault) {
                crash();
                break;
            }
        } else {
            uint64_t next = mCpu.cycles + mTickCycles;
            for (Task &t: mTasks) {
                if (t.state == Sleep) {
                    next = std::min(next, t.wake);
                }
            }

            auto now = Clock::now();
            hostBusy += std::chrono::duration<double>(now - hostLast).count();
            {
                std::unique_lock<std::mutex> lock(mLock);
                mWake.wait_until(lock, wall(next), [&]() {
                    return mKill || (command.state == Command && !mQueue.empty());
                });
            }
            hostLast = Clock::now();
            if (hostLast < wall(next)) {
                // Woken up by a command
                double passed = std::chrono::duration<double, std::micro>(hostLast - wallBase).count();
                next = std::min(next, std::max(mCpu.cycles, base + us(std::max(passed, 0.0))));
            }
            mCpu.cycles = std::max(mCpu.cycles, next);
        }

        while (mCpu.cycles >= mTickNext) {
            tick();
        }
        if (!runOther()) {
            crash();
            break;
        }

        // The same speed as the display. When this computer is slower the time on the display is behind.
        auto now = Clock::now();
        auto due = wall(mCpu.cycles);
        if (due - now > std::chrono::milliseconds(2)) {
            hostBusy += std::chrono::duration<double>(now - hostLast).count();
            std::unique_lock<std::mutex> lock(mLock);
            mWake.wait_until(lock, due, [this]() { return mKill; });
            hostLast = Clock::now();
        } else if (now - due > std::chrono::milliseconds(100)) {
            wallBase = now;
            base = mCpu.cycles;
        }

        if (mCpu.cycles - hostCycles > us(1e6)) {
            now = Clock::now();
            hostBusy += std::chrono::duration<double>(now - hostLast).count();
            hostLast = now;
            std::lock_guard<std::mutex> lock(mReportLock);
            mReport.hostLoad = hostBusy / (double(mCpu.cycles - hostCycles) / (mInfo.mhz * 1e6));
            hostBusy = 0.0;
            hostCycles = mCpu.cycles;
        }
    }

    // Nothing waits for the chip any more
    std::lock_guard<std::mutex> lock(mLock);
    if (mCmd.done) {
        (*mCmd.done)(false);
    }
    mCmd = Cmd();
    for (Cmd &c: mQueue) {
        if (c.done) {
            (*c.done)(false);
        }
    }
    mQueue.clear();
    std::lock_guard<std::mutex> rep(mReportLock);
    mReport.running = false;
}

// The tasks on the other core, up to the time of the first one. They do not wait for each other, as logs need little time.
bool DashSim::runOther()
{
    const uint64_t now = mCpu.cycles;
    for (Task *t: {&mTasks[2], &mTasks[3]}) {
        if (t->state != Ready || t->cycles >= now) {
            continue;
        }
        mTask = t;
        mCpu.cycles = t->cycles;
        Rv32::Stop stop = mCpu.run(t->cpu, now);
        t->cycles = mCpu.cycles;
        mCpu.cycles = now;
        if (stop == Rv32::StopFault) {
            return false;
        }
    }
    return true;
}

// Gives the next command to the task that waits for it
void DashSim::start()
{
    mCmd = std::move(mQueue.front());
    mQueue.pop_front();

    auto mbox = reinterpret_cast<dash_mbox_t*>(mCpu.mbox.mem.data());
    size_t size = std::min(mCmd.data.size(), size_t(DASH_MBOX_SIZE - sizeof(dash_mbox_t) - 1));
    mbox->hw = uint32_t(mType == Dash35B ? DASH_35B : (mType == Dash35S ? DASH_35S : DASH_16));
    mbox->heap_cells = mCells;
    mbox->memory_kb = mMemoryKb;
    mbox->code_len = mCodeLen;
    mbox->what = mCmd.what;
    mbox->id = mCmd.id;
    mbox->arg = mCmd.arg;
    mbox->len = int32_t(size);
    memcpy(mbox->data, mCmd.data.data(), size);
    reinterpret_cast<uint8_t*>(mbox->data)[size] = 0;

    mTasks[0].cpu.x[10] = uint32_t(mCmd.cmd);
    mTasks[0].state = Ready;
}

void DashSim::tick()
{
    auto head = reinterpret_cast<const dash_header_t*>(mCpu.flash.mem.data());
    mTicks++;
    mTickNext += mTickCycles;
    mCpu.write32(head->tick, mTicks);
    if (mTask) {
        mCpu.cycles += uint64_t(costs[mType == Dash35S].tick);
    }
    if (mTicks % 1000 == 0) {
        second();
    }
}

// Time of the evaluator, for the Lisp thread that it runs
void DashSim::account(uint64_t from, bool gc)
{
    auto head = reinterpret_cast<const dash_header_t*>(mCpu.flash.mem.data());
    uint64_t cycles = mCpu.cycles - from;
    mBusy += cycles;
    uint32_t ctx = mCpu.read32(head->ctx_running);
    if (gc || (ctx && (mCpu.read32(ctx + head->ctx_state) & head->gc_bit))) {
        mGc += cycles;
    }
    if (!ctx) {
        return;
    }

    int id = int(mCpu.read32(ctx + head->ctx_id));
    std::lock_guard<std::mutex> lock(mReportLock);
    Load &l = mLoads[id];
    if (l.name.empty()) {
        uint32_t name = mCpu.read32(ctx + head->ctx_name);
        l.name = name ? std::string(mCpu.str(name)).substr(0, 40) : "Thread " + std::to_string(id);
    }
    l.cycles += cycles;
    mBusyThreads[id] += cycles;
}

// How long the evaluator ran without a pause, and which thread it ran most
void DashSim::busyEnd()
{
    double busy = double(mCpu.cycles - mBusyStart) / (mInfo.mhz * 1e6);
    if (busy > mReport.busyMax) {
        mReport.busyMax = busy;
        uint64_t most = 0;
        for (const auto &t: mBusyThreads) {
            if (t.second > most) {
                most = t.second;
                mReport.busyThread = mLoads[t.first].name;
            }
        }
    }
}

void DashSim::second()
{
    measure();

    // Limits after which it does not work or hardly works on the display
    Report r = report();
    int late = 0;
    for (int i = 0;i < 10;i++) {
        late += mOverload >> i & 1;
    }
    if (late >= 8) {
        const Thread *most = nullptr;
        for (const Thread &t: r.threads) {
            most = !most || t.load > most->load ? &t : most;
        }
        warn("the code is too slow for the display. LispBM had no time left for 8 of the last 10 seconds, most of it "
             "went to the thread " + (most ? most->name : std::string()) + ".");
    }
    const bool collected = r.gcNum > mForgetGc;
    // LispBM keeps 10 % for itself
    if (collected && r.memoryUsedMax > 0.85 * r.memory) {
        warn("less than 5 % of the LispBM memory was free after a garbage collection");
    }
    if (collected && r.cellsUsedMax > 0.9 * r.cells) {
        warn("less than 10 % of the heap cells were free after a garbage collection");
    }
    if (r.stackMax > r.stack) {
        warn("the evaluator needs more stack than it has in the firmware");
    }
}

void DashSim::measure()
{
    auto head = reinterpret_cast<const dash_header_t*>(mCpu.flash.mem.data());
    double total = double(mCpu.cycles - mSecond);
    std::lock_guard<std::mutex> lock(mReportLock);
    Report &r = mReport;
    r.time = double(mCpu.cycles) / (mInfo.mhz * 1e6);
    r.load = double(mBusy) / total;
    r.loadMax = std::max(r.load, r.loadMax);
    r.gcLoad = double(mGc) / total;
    r.waitLoad = double(mWait) / total;
    r.images = mImages / (total / (mInfo.mhz * 1e6));
    r.gcNum = int(mCpu.read32(head->gc_num));
    // LispBM runs no other thread while a function waits for the display
    mOverload = mOverload << 1 | (r.load + r.waitLoad > 0.95);
    mBusy = mGc = mWait = 0;
    mImages = 0;
    mSecond = mCpu.cycles;

    if (mTasks[1].state != Sleep || !mTasks[1].idle) {
        busyEnd();
    }

    r.threads.clear();
    for (auto it = mLoads.begin();it != mLoads.end();) {
        Load &l = it->second;
        l.load = double(l.cycles) / total;
        l.loadMax = std::max(l.load, l.loadMax);
        r.threads.push_back({it->first, l.name, l.load, l.loadMax});
        // Code can start any number of short threads
        bool gone = l.cycles == 0 && l.loadMax < 0.0005;
        l.cycles = 0;
        it = gone ? mLoads.erase(it) : std::next(it);
    }

    uint32_t words = mCpu.read32(head->mem_words);
    if (words > 0) {
        const uint32_t memFree = mCpu.read32(head->mem_num_free), cellsFree = mCpu.read32(head->heap_num_free);
        if (mForget) {
            // The next garbage collection finds the lowest again
            mCpu.write32(head->mem_min_free, words);
            mCpu.write32(head->heap_least_free, mCells);
            mForgetGc = r.gcNum;
            mForget = false;
        }
        r.memoryUsed = int(4 * (words - std::min(memFree, words)));
        r.cellsUsed = int(mCells - cellsFree);
        // Known after a garbage collection
        const bool known = r.gcNum > mForgetGc;
        r.memoryUsedMax = known ? int(4 * (words - std::min(words, mCpu.read32(head->mem_min_free)))) : r.memoryUsed;
        r.cellsUsedMax = known ? int(mCells - std::min(mCells, mCpu.read32(head->heap_least_free))) : r.cellsUsed;
    }

    uint32_t low = head->eval_sp - head->eval_stack_size - 8192;
    while (low < head->eval_sp && mCpu.read32(low) == stackPattern) {
        low += 4;
    }
    r.stackMax = int(head->eval_sp - low);
}

void DashSim::warn(const std::string &str)
{
    {
        std::lock_guard<std::mutex> lock(mReportLock);
        if (!mWarned.insert(str).second) {
            return;
        }
        mReport.warnings.push_back(str);
    }
    print("Simulator: " + str);
}

void DashSim::print(const std::string &str)
{
    if (mFns) {
        mFns->print(mHost, str.c_str());
    }
}

void DashSim::note(const std::string &str)
{
    print("Simulator: " + str);
    std::lock_guard<std::mutex> lock(mReportLock);
    mReport.notes.push_back(str);
}

void DashSim::crash()
{
    char buf[200];
    snprintf(buf, sizeof(buf), "the program on the display crashed at 0x%08X (address 0x%08X), on the display it "
             "would restart", mCpu.faultPc, mCpu.faultAddr);
    warn(buf);
    std::lock_guard<std::mutex> lock(mLock);
    mCrashed = true;
    std::lock_guard<std::mutex> rep(mReportLock);
    mReport.crashed = true;
}

double DashSim::time()
{
    return mTicks * 1e-3;
}

DashSim::Report DashSim::report()
{
    std::lock_guard<std::mutex> lock(mReportLock);
    return mReport;
}

std::string DashSim::reportText()
{
    Report r = report();
    std::string res;
    char buf[300];
    auto add = [&](const char *format, auto... args) {
        snprintf(buf, sizeof(buf), format, args...);
        res += std::string(buf) + "\n";
    };
    add("%s (%s, %.0f MHz), %s for %.0f s", mInfo.name, mInfo.chip, mInfo.mhz,
        r.crashed ? "crashed after running" : (r.running ? "running" : "ran"), r.time);
    add("Processor: %.0f %% now, %.0f %% at most in one second, garbage collection %.0f %%", r.load * 100.0,
        r.loadMax * 100.0, r.gcLoad * 100.0);
    add("Waiting for the display and other parts: %.0f %%", r.waitLoad * 100.0);
    add("Longest time without a pause: %.0f ms%s%s", r.busyMax * 1000.0, r.busyThread.empty() ? "" : ", mostly in ",
        r.busyThread.c_str());
    add("Memory: %d of %d bytes used now, %d at most after a garbage collection (%.0f %%, code can use 90 %%)", r.memoryUsed, r.memory,
        r.memoryUsedMax, r.memory ? 100.0 * r.memoryUsedMax / r.memory : 0.0);
    add("Heap: %d of %d cells used at most after a garbage collection (%.0f %%), %d garbage collections",
        r.cellsUsedMax, r.cells, r.cells ? 100.0 * r.cellsUsedMax / r.cells : 0.0, r.gcNum);
    add("Evaluator stack: %d of %d bytes used at most", r.stackMax, r.stack);
    add("Images: %.0f per second, backlight %.0f %%", r.images, 100.0 * backlight());
    for (const Thread &t: r.threads) {
        if (t.loadMax >= 0.0005) {
            add("Thread %d %s: %.1f %% now, %.1f %% at most", t.id, t.name.c_str(), t.load * 100.0, t.loadMax * 100.0);
        }
    }
    add("The simulation needs %.0f %% of one core of this computer%s", r.hostLoad * 100.0,
        r.hostLoad > 1.0 ? ", so it runs slower than the display" : "");
    for (const std::string &name: r.stubs) {
        add("Note: (%s) is not simulated and returned nil", name.c_str());
    }
    for (const std::string &n: r.notes) {
        res += "Note: " + n + "\n";
    }
    if (r.errors > 0) {
        add("Problem: %d errors were printed", r.errors);
    }
    for (const std::string &w: r.warnings) {
        res += "Problem: " + w + "\n";
    }
    return res;
}

void DashSim::reportReset()
{
    std::lock_guard<std::mutex> lock(mReportLock);
    mForget = true;
    mOverload = 0;
    mReport.loadMax = mReport.busyMax = 0.0;
    mReport.cellsUsedMax = mReport.cellsUsed;
    mReport.memoryUsedMax = mReport.memoryUsed;
    mReport.errors = 0;
    mReport.warnings.clear();
    mWarned.clear();
    for (auto &l: mLoads) {
        l.second.loadMax = 0.0;
    }
}

bool DashSim::sleepUntil(uint64_t time, bool idle)
{
    mTask->state = Sleep;
    mTask->wake = std::max(time, mCpu.cycles);
    mTask->idle = idle;
    if (mTask == &mTasks[1] && !idle) {
        mWait += mTask->wake - mCpu.cycles;
    }
    return false;
}

// Calls of the program

bool DashSim::call(Rv32::Cpu &cpu)
{
    uint32_t *a = cpu.x + 10;
    const Cost &cost = costs[mType == Dash35S];
    bool eval = mTask == &mTasks[1];

    switch (cpu.x[17]) {
    case H_LOCK: {
        mCpu.cycles += uint64_t(cost.mutex);
        const uint32_t self = uint32_t(mTask - mTasks + 1), owner = mCpu.read32(a[0]);
        if (owner == self && a[1] == LOCK_RECURSIVE) {
            return true;
        } else if (owner != 0 && a[1] == LOCK_TRY) {
            a[0] = 0;
            return true;
        } else if (owner != 0) {
            mTask->state = Lock;
            mTask->lock = a[0];
            return false;
        }
        mCpu.write32(a[0], self);
        return true;
    }

    case H_UNLOCK: {
        mCpu.cycles += uint64_t(cost.mutex);
        mCpu.write32(a[0], 0);
        return mTasks[0].state != Lock || mTasks[0].lock != a[0];
    }

    case H_WAIT:
        mTask->state = Command;
        return false;

    case H_DONE: {
        auto mbox = reinterpret_cast<dash_mbox_t*>(mCpu.mbox.mem.data());
        std::lock_guard<std::mutex> lock(mLock);
        if (mCmd.cmd == CMD_STATS) {
            mHeapUse = mbox->heap_use;
            mMemUse = mbox->mem_use;
        } else if (mCmd.cmd == CMD_THREADS) {
            mThreads = mbox->threads;
            mThreadsDone = mbox->done;
        } else if ((mCmd.cmd == CMD_REPL || mCmd.cmd == CMD_STREAM) && a[0] == 0) {
            evalDone++;
        }
        if (mCmd.done) {
            (*mCmd.done)(a[0] != 0);
        }
        mCmd = Cmd();
        return true;
    }

    case H_RUN:
        mTasks[1].state = Ready;
        mBusyStart = mCpu.cycles;
        return true;

    case H_SLEEP: {
        mCpu.cycles += uint64_t(cost.task);
        if (eval && a[1]) {
            std::lock_guard<std::mutex> lock(mReportLock);
            busyEnd();
            mBusyThreads.clear();
        }
        return sleepUntil((uint64_t(mTicks) + a[0]) * mTickCycles, a[1]);
    }

    case H_PRINT: {
        const char *str = mCpu.str(a[0]);
        mCpu.cycles += uint64_t(cost.print) + uint64_t(cost.printChar) * strlen(str);
        if (strncmp(str + strspn(str, "* \t"), "Error:", 6) == 0) {
            std::lock_guard<std::mutex> lock(mReportLock);
            mReport.errors++;
        }
        mFns->print(mHost, str);
    } return true;

    case H_SEND:
        mCpu.cycles += us(20.0);
        mFns->send(mHost, mCpu.str(a[0]), int(a[1]), int(a[2]), mCpu.ptr(a[3], a[4]), int(a[4]));
        return true;

    case H_GET: {
        double v = get(mCpu.str(a[0]), int(a[1]));
        memcpy(mCpu.ptr(a[2], 8), &v, 8);
    } return true;

    case H_SET: {
        double v;
        memcpy(&v, mCpu.ptr(a[2], 8), 8);
        set(mCpu.str(a[0]), int(a[1]), v);
    } return true;

    case H_CONF: {
        double v;
        memcpy(&v, mCpu.ptr(a[1], 8), 8);
        std::string name = mCpu.str(a[0]);
        std::lock_guard<std::mutex> lock(mLock);
        if (mConf.count(name) == 0) {
            v = 0.0;
        } else if (a[2]) {
            mConf[name] = v;
        } else {
            v = mConf[name];
        }
        memcpy(mCpu.ptr(a[1], 8), &v, 8);
        a[0] = 1;
    } return true;

    case H_EEPROM:
        mCpu.cycles += us(a[2] ? 400.0 : 15.0);
        a[0] = mFns->eeprom(mHost, int(a[0]), reinterpret_cast<uint32_t*>(mCpu.ptr(a[1], 4)), a[2]);
        return true;

    case H_FLASH:
        a[0] = flashWrite(a[0], a[1], int(a[2]));
        return true;

    case H_GLOBAL: {
        double v;
        memcpy(&v, mCpu.ptr(a[1], 8), 8);
        std::lock_guard<std::mutex> lock(mLock);
        if (mStatsGlobal) {
            mStatsGlobal(mStatsHost, mCpu.str(a[0]), v);
        }
    } return true;

    case H_NAME: {
        std::lock_guard<std::mutex> lock(mLock);
        if (mStatsName) {
            mStatsName(mStatsHost, mCpu.str(a[0]));
        }
    } return true;

    case H_STUB: {
        std::string name = mCpu.str(a[0]);
        if (mStubs.insert(name).second) {
            print("Simulator: (" + name + ") is not simulated and returned nil");
            std::lock_guard<std::mutex> lock(mReportLock);
            mReport.stubs.push_back(name);
        }
    } return true;

    case H_I2C: {
        uint32_t bytes = a[2] + a[4] + 1 + (a[2] && a[4] ? 1 : 0);
        uint32_t txLen = a[2], rxLen = a[4];
        const uint8_t *tx = txLen ? mCpu.ptr(a[1], txLen) : nullptr;
        uint8_t *rx = rxLen ? mCpu.ptr(a[3], rxLen) : nullptr;
        a[0] = uint32_t(i2c(a[0], tx, tx ? txLen : 0, rx, rx ? rxLen : 0));
        return sleepUntil(mCpu.cycles + us(cost.i2c + (bytes * 9 + 2) / i2cClock), false);
    }

    case H_BUS:
        return sleepUntil(mCpu.cycles + us(cost.i2c + (a[0] * 9 + 2) / i2cClock), false);

    case H_PIN_SETUP:
        mCpu.cycles += us(cost.pinSetup);
        return true;

    case H_PANEL:
        mImages += a[0] == 0x2C;
        panelCommand(int(a[0]), a[2] ? mCpu.ptr(a[1], a[2]) : nullptr, int(a[2]));
        if (mType == Dash35S) {
            mCpu.cycles += us(cost.spi);
        } else if (mType == Dash16) {
            mCpu.cycles += us((a[2] ? 2 : 1) * cost.spi + (a[2] + 1) * 8 / spiClock);
        }
        return true;

    case H_PANEL_DATA: {
        // One transfer runs and one is in the queue
        if (a[1] > 0) {
            panelData(mCpu.ptr(a[0], a[1]), int(a[1]));
        }
        while (!mSpi.empty() && mSpi.front() <= mCpu.cycles) {
            mSpi.pop_front();
        }
        mCpu.cycles += us(cost.spi);
        double time = a[1] * 8 / spiClock + 4.0;
        uint64_t start = std::max(mCpu.cycles, mSpi.empty() ? 0 : mSpi.back());
        if (a[2]) {
            mSpi.clear();
            return sleepUntil(start + us(time), false);
        }
        uint64_t free = mSpi.size() >= 2 ? mSpi.front() : mCpu.cycles;
        mSpi.push_back(start + us(time));
        if (free > mCpu.cycles) {
            return sleepUntil(free, false);
        }
    } return true;

    case H_JOB_GET: {
        int first = int(std::min_element(std::begin(mJobFree), std::end(mJobFree)) - std::begin(mJobFree));
        a[0] = uint32_t(first);
        if (mJobFree[first] > mCpu.cycles) {
            return sleepUntil(mJobFree[first], false);
        }
    } return true;

    case H_JOB: {
        uint32_t slot = a[0], clear = a[3];
        int x = int(a[1] >> 16), y = int(a[1] & 0xFFFF), w = int(a[2] >> 16), h = int(a[2] & 0xFFFF);
        const uint8_t *pixels = clear ? nullptr : mCpu.ptr(a[4], uint32_t(w * h * 2));
        panelWindow(x, y, w, h);
        if (pixels) {
            panelData(pixels, w * h * 2);
        } else {
            uint8_t color[2] = {uint8_t(a[4]), uint8_t(a[4] >> 8)};
            for (int i = 0;i < w * h;i++) {
                panelData(color, 2);
            }
        }

        // The other core copies to the frame buffer, then a part that is aligned to 64 pixels to the display
        auto mbox = reinterpret_cast<dash_mbox_t*>(mCpu.mbox.mem.data());
        int width = int(mbox->display >> 16);
        bool direct = !clear && w * h == int(mbox->display >> 16) * int(mbox->display & 0xFFFF);
        int left = x / 64 * 64, right = (x + w + 63) / 64 * 64;
        int region = (right > width ? width : right - left) * h;
        const double copy = 0.008; // Microseconds per pixel in external memory
        mWorker = std::max(mWorker, mCpu.cycles) + us(w * h * copy);
        mWorker = std::max(mWorker, mTransfer) + us((direct ? 0.0 : region * copy) + 3.0 * cost.spi);
        mTransfer = mWorker + us(region / lcdClock);
        mJobFree[slot] = direct ? mTransfer : mWorker;
        mImages++;
    } return true;

    case H_JOB_SYNC:
        return sleepUntil(std::max(mWorker, mTransfer), false);

    case H_EVAL_DONE:
        evalDone++;
        return true;

    case H_TASK: {
        auto head = reinterpret_cast<const dash_header_t*>(mCpu.flash.mem.data());
        Task &t = mTasks[mTasks[2].state == Off ? 2 : 3];
        t.cpu.pc = a[0];
        t.cpu.x[2] = a[1];
        t.cpu.x[4] = head->tp;
        t.state = Ready;
        t.cycles = mCpu.cycles;
    } return true;

    case H_FILE: {
        double time = 0.0;
        a[0] = uint32_t(file(a, &time));
        return time == 0.0 || sleepUntil(mCpu.cycles + us(time), false);
    }

    default:
        return true;
    }
}

// The code reads the buttons in mask, and the result has a bit for each that is pressed. Changes wait until the code
// reads, twice for those that debounce, so that a short click is not lost between two reads.
int DashSim::readButtons(int mask)
{
    std::lock_guard<std::mutex> lock(mButtonLock);
    int res = 0;
    for (int i = 0;i < 4;i++) {
        if (!(mask >> i & 1)) {
            continue;
        }
        Button &b = mButtons[i];
        if (mCpu.cycles - b.read > us(1e6)) {
            // The code did not look for a while, e.g. when it started, and has missed what was before
            b.edges.clear();
            b.on = b.hand;
            b.changed = mCpu.cycles;
            b.reads = 2;
        } else if (!b.edges.empty() && b.reads >= 2 && mCpu.cycles - b.changed >= us(b.edges.front().wait * 1e6)) {
            b.on = b.edges.front().on;
            b.edges.pop_front();
            b.changed = mCpu.cycles;
            b.reads = 0;
        }
        b.read = mCpu.cycles;
        b.reads++;
        res |= int(b.on) << i;
    }
    return res;
}

double DashSim::get(const std::string &what, int id)
{
    if (what == "gpio") {
        if (mType == Dash16 && (id == 8 || id == 10)) {
            return readButtons(id == 8 ? 1 : 2) ? 0.0 : 1.0;
        }
        return mPins.count(id) ? mPins[id] : 0.0;
    } else if (what == "button") {
        return readButtons(1 << id) ? 1.0 : 0.0;
    } else if (what == "adc-volts") {
        // The buttons of the Dash35S divide the voltage of two inputs
        if (mType == Dash35S && id < 2) {
            if (!mPull) {
                return 0.0;
            }
            int buttons = readButtons(id == 0 ? 8 : 7);
            return id == 0 ? (buttons & 8 ? 0.1 : 3.1) :
                             (buttons & 1 ? 0.4 : (buttons & 2 ? 0.8 : (buttons & 4 ? 1.3 : 3.1)));
        }
        return mType == Dash16 && id == 0 ? double(mLever) : (mType == Dash35S ? -1.0 : 0.0);
    } else if (what == "connected-usb") {
        return 0.0;
    } else if (what == "files") {
        return hasFiles();
    } else if (what.compare(0, 5, "gnss-") == 0) {
        return gnss(what, id);
    } else if (what.compare(0, 4, "imu-") == 0) {
        return NAN;
    } else if ((what == "speed" || what == "dist") && ++mRawSpeed == 20) {
        // Not at the first use, as code can start with them before it knows that the ESC sends its speed
        note("the code uses canget-speed or canget-dist. In the firmware of the display they give the ERPM and the "
             "tachometer value of the ESC, not m/s and meters, so the speed and the distance are wrong when the code "
             "does not convert them");
    }
    return mFns->get(mHost, what.c_str(), id);
}

void DashSim::set(const std::string &what, int id, double value)
{
    if (what == "backlight") {
        mBacklight = value;
    } else if (what == "btn-pull") {
        mPull = value > 0.5;
    } else if (what == "gpio") {
        mPins[id] = value > 0.5;
    } else if (what == "pwm-pin") {
        mPwmPin[id] = int(value);
    } else if (what == "pwm-duty") {
        if (mType == Dash16 && mPwmPin.count(id) && mPwmPin[id] == 2) {
            mBacklight = value;
        }
    } else if (what == "gpio-mode") {
        // Nothing to do
    } else if (what == "conf-store") {
        {
            std::lock_guard<std::mutex> lock(mLock);
            mConfStored = mConf;
        }
        mFns->set(mHost, "conf-store", id, value);
    } else {
        if (what == "reboot") {
            powerCycle();
        }
        mFns->set(mHost, what.c_str(), id, value);
    }
}

// Same as flash_helper_write_code: bits can only be cleared, otherwise the sector is erased and what is in it after
// the word is only written back as far as keep says
bool DashSim::flashWrite(uint32_t offset, uint32_t value, int keep)
{
    uint8_t *flash = mCpu.lisp.mem.data();
    if (offset + 4 > DASH_LISP_SIZE) {
        return false;
    }

    // Everything stops while the flash is written
    const Cost &cost = costs[mType == Dash35S];
    bool erased = true;
    for (uint32_t i = 0;i < 4;i++) {
        uint8_t v = uint8_t(value >> (8 * i));
        erased = erased && (flash[offset + i] == 0xFF || flash[offset + i] == v);
    }
    if (!erased) {
        uint32_t start = offset / sectorSize * sectorSize;
        uint32_t len = std::min(uint32_t(std::max(int64_t(offset - start) + 4 + keep, int64_t(0))), sectorSize);
        std::vector<uint8_t> buf(flash + start, flash + start + len);
        std::fill(flash + start, flash + start + sectorSize, 0xFF);
        memcpy(flash + start, buf.data(), len);
        mCpu.cycles += us(cost.flashSector);
    }
    memcpy(flash + offset, &value, 4);
    mCpu.cycles += us(cost.flashWord);
    return true;
}

// FAT does not allow some characters, and the firmware no . and .. as names. Links can lead out of the folder.
fs::path DashSim::filePath(const std::string &path) const
{
    const std::string base = "/sdcard";
    if (!mMounted || (path + "/").compare(0, base.size() + 1, base + "/") != 0 ||
            path.find_first_of("\\:*?\"<>|") != std::string::npos) {
        return fs::path();
    }

    std::error_code err;
    const fs::path root = fs::canonical(mFiles, err);
    fs::path res = root;
    const size_t start = std::min(path.find_first_not_of('/', base.size()), path.size());
    for (const fs::path &part: fs::u8path(path.substr(start))) {
        if (part == "." || part == "..") {
            return fs::path();
        } else if (!part.empty()) {
            res /= part;
        }
    }
    res = err ? fs::path() : fs::weakly_canonical(res, err);
    const bool inside = std::mismatch(root.begin(), root.end(), res.begin(), res.end()).first == root.end();
    return err || !inside || fs::is_symlink(fs::symlink_status(res, err)) ? fs::path() : res;
}

void DashSim::closeFiles()
{
    for (auto &f: mOpen) {
        f.reset();
    }
    mDirs.clear();
}

// Files on the memory card, with an estimate of the time in microseconds
int DashSim::file(const uint32_t *a, double *time)
{
    const double access = 300.0, bytesPerUs = 8.0;
    const int sector = 512;
    const uint32_t num = a[1];
    auto path = [&](int arg) { return filePath(mCpu.str(a[arg])); };
    auto transfer = [&](int64_t from, int64_t to) {
        const bool cached = (from + sector - 1) / sector == (to + sector - 1) / sector;
        *time = cached ? 5.0 : access + double(to - from) / bytesPerUs;
    };
    File *f = num < std::size(mOpen) ? mOpen[num].get() : nullptr;
    std::error_code err;

    switch (a[0]) {
    case FILE_MOUNT:
        closeFiles();
        mMounted = num && hasFiles();
        *time = access;
        return 0;

    case FILE_OPEN: {
        *time = access;
        const fs::path name = path(1);
        const bool exists = fs::exists(name, err);
        auto slot = std::find(std::begin(mOpen), std::end(mOpen), nullptr);
        if (name.empty() || slot == std::end(mOpen) || fs::is_directory(name, err) ||
                (!exists && !(a[2] & FILE_CREATE))) {
            return -1;
        }
        auto mode = std::ios::in | std::ios::binary;
        if (a[2] & 3) {
            mode |= std::ios::out;
        }
        if (!exists || a[2] & FILE_TRUNC) {
            mode |= std::ios::trunc;
        }
        auto opened = std::make_unique<File>();
        opened->stream.open(name, mode);
        opened->append = a[2] & FILE_APPEND;
        if (!opened->stream.is_open()) {
            return -1;
        }
        *slot = std::move(opened);
        return int(slot - std::begin(mOpen));
    }

    case FILE_CLOSE:
        if (!f) {
            return -1;
        }
        mOpen[num].reset();
        return 0;

    case FILE_READ: {
        auto data = reinterpret_cast<char*>(mCpu.ptr(a[2], a[3]));
        if (!f || !data) {
            return -1;
        }
        f->stream.clear();
        f->stream.seekg(f->pos);
        f->stream.read(data, a[3]);
        const int64_t from = f->pos;
        f->pos += f->stream.gcount();
        transfer(from, f->pos);
        return int(f->pos - from);
    }

    case FILE_WRITE: {
        auto data = reinterpret_cast<const char*>(mCpu.ptr(a[2], a[3]));
        if (!f || !data) {
            return -1;
        }
        f->stream.clear();
        f->stream.seekp(f->append ? 0 : f->pos, f->append ? std::ios::end : std::ios::beg);
        f->stream.write(data, a[3]);
        f->stream.flush();
        if (!f->stream) {
            return -1;
        }
        f->pos = f->stream.tellp();
        transfer(f->pos - a[3], f->pos);
        return int(a[3]);
    }

    case FILE_SEEK: {
        if (!f) {
            return -1;
        }
        f->stream.clear();
        f->stream.seekg(0, std::ios::end);
        const int64_t base = a[3] == 0 ? 0 : (a[3] == 1 ? f->pos : int64_t(f->stream.tellg()));
        if (base + int32_t(a[2]) < 0) {
            return -1;
        }
        f->pos = base + int32_t(a[2]);
        return int(f->pos);
    }

    case FILE_DIR: {
        *time = access;
        const fs::path name = path(1);
        if (!fs::is_directory(name, err)) {
            return -1;
        }
        const int id = mDirs.empty() ? 0 : mDirs.rbegin()->first + 1;
        Dir &dir = mDirs[id];
        for (auto it = fs::directory_iterator(name, err);it != fs::directory_iterator();it.increment(err)) {
            dir.entries.push_back(*it);
        }
        std::sort(dir.entries.begin(), dir.entries.end());
        return id;
    }

    case FILE_DIR_NEXT: {
        Dir &dir = mDirs[int(num)];
        if (dir.next >= dir.entries.size()) {
            return -1;
        }
        const auto &entry = dir.entries[dir.next++];
        snprintf(reinterpret_cast<char*>(mCpu.ptr(a[2], a[3])), a[3], "%s", entry.path().filename().u8string().c_str());
        return entry.is_directory(err) ? 2 : 1;
    }

    case FILE_DIR_CLOSE:
        mDirs.erase(int(num));
        return 0;

    case FILE_MKDIR: {
        *time = access;
        const fs::path name = path(1);
        return !name.empty() && fs::create_directory(name, err) ? 0 : -1;
    }

    case FILE_RENAME: {
        *time = access;
        const fs::path from = path(1), to = path(2);
        if (from.empty() || to.empty() || from == filePath("/sdcard") || fs::exists(to, err)) {
            return -1;
        }
        fs::rename(from, to, err);
        return err ? -1 : 0;
    }

    case FILE_REMOVE: {
        *time = access;
        // On the display the path "" erases the whole card, which is too dangerous for a folder of the user
        const fs::path name = path(1);
        return !name.empty() && name != filePath("/sdcard") && fs::remove_all(name, err) > 0 && !err ? 0 : -1;
    }

    case FILE_SPACE: {
        const fs::space_info space = fs::space(filePath("/sdcard"), err);
        const uint64_t bytes[2] = {space.capacity, space.available};
        if (err) {
            return -1;
        }
        memcpy(mCpu.ptr(num, sizeof(bytes)), bytes, sizeof(bytes));
        return 0;
    }

    default:
        return -1;
    }
}

void DashSim::setGnss(double lat, double lon, double speed, double heading, double height, double hdop)
{
    std::lock_guard<std::mutex> lock(mGnssLock);
    mGnss = {true, lat, lon, speed, heading, height, hdop, time()};
}

void DashSim::gnssOff()
{
    std::lock_guard<std::mutex> lock(mGnssLock);
    mGnss.fix = false;
}

void DashSim::gnssMove()
{
    const double rad = M_PI / 180.0, metersPerDeg = 6378137.0 * rad;
    const double dist = mGnss.speed * (time() - mGnss.time);
    mGnss.lat += dist * cos(mGnss.heading * rad) / metersPerDeg;
    mGnss.lon += dist * sin(mGnss.heading * rad) / (metersPerDeg * cos(mGnss.lat * rad));
    mGnss.time = time();
}

double DashSim::gnss(const std::string &what, int id)
{
    std::lock_guard<std::mutex> lock(mGnssLock);
    if (!mGnss.fix) {
        return NAN;
    }
    gnssMove();
    if (what == "gnss-lat-lon") {
        return id == 0 ? mGnss.lat : mGnss.lon;
    } else if (what == "gnss-speed") {
        return fabs(mGnss.speed);
    } else if (what == "gnss-height") {
        return mGnss.height;
    } else if (what == "gnss-hdop") {
        return mGnss.hdop;
    } else if (what == "gnss-age") {
        return 0.1;
    } else if (what == "gnss-date-time") {
        const std::time_t now = std::time(nullptr);
        const std::tm utc = *std::gmtime(&now);
        const int values[] = {utc.tm_year - 100, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec, 0};
        return values[id];
    }
    return NAN;
}

// The converter that the Dash35B reads its buttons with: three of them divide the voltage of channel 1, the last one
// pulls channel 0 down
int DashSim::i2c(uint32_t addr, const uint8_t *tx, uint32_t txLen, uint8_t *rx, uint32_t rxLen)
{
    const int notFound = 0x103;
    if (mType != Dash35B || addr != 0x48) {
        if (rx) {
            memset(rx, 0, rxLen);
        }
        return addr == 0x20 && mType == Dash35B ? 0 : notFound;
    }

    if (txLen == 3 && tx[0] == 1) {
        mAdsChannel = (tx[1] >> 4) & 3;
    }
    if (rxLen >= 2) {
        double volts = 0.0;
        if (mPull) {
            int buttons = readButtons(mAdsChannel == 0 ? 8 : 7);
            volts = mAdsChannel == 0 ? (buttons & 8 ? 1.0 : 3.3) :
                    (buttons & 1 ? 1.24 : (buttons & 2 ? 1.65 : (buttons & 4 ? 2.25 : 3.3)));
        }
        int raw = int(volts / 4.096 * 32767.0);
        rx[0] = uint8_t(raw >> 8);
        rx[1] = uint8_t(raw);
    }
    return 0;
}

// Display controller

void DashSim::panelReset()
{
    std::lock_guard<std::mutex> lock(mPanelLock);
    std::fill(mPicture.begin(), mPicture.end(), 0xFF000000);
    mDisplayOn = false;
    mPanelCmd = 0;
    mMode = 0;
    mFormat = 0x05;
    mPixelLen = 0;
    mFrame++;
}

void DashSim::panelCommand(int cmd, const uint8_t *args, int len)
{
    std::unique_lock<std::mutex> lock(mPanelLock);
    // The arguments can come after the command
    if (cmd != 0x100) {
        mPanelCmd = cmd;
    }

    switch (mPanelCmd) {
    case 0x01:
        lock.unlock();
        panelReset();
        break;
    case 0x28:
    case 0x29:
        mDisplayOn = mPanelCmd == 0x29;
        mFrame++;
        break;
    case 0x2A:
    case 0x2B:
        if (len >= 4) {
            int *r = mPanelCmd == 0x2A ? mCol : mRow;
            r[0] = args[0] << 8 | args[1];
            r[1] = args[2] << 8 | args[3];
        }
        break;
    case 0x2C:
        if (cmd == 0x2C) {
            mX = mCol[0];
            mY = mRow[0];
            mPixelLen = 0;
        }
        break;
    case 0x36:
        if (len >= 1) {
            mMode = args[0];
        }
        break;
    case 0x3A:
        if (len >= 1) {
            mFormat = args[0] & 7;
        }
        break;
    default:
        break;
    }
}

void DashSim::panelWindow(int x, int y, int w, int h)
{
    std::lock_guard<std::mutex> lock(mPanelLock);
    mCol[0] = mX = x;
    mCol[1] = x + w - 1;
    mRow[0] = mY = y;
    mRow[1] = y + h - 1;
    mPixelLen = 0;
}

void DashSim::panelPixel(uint32_t rgb)
{
    // From the coordinates of the orientation to the memory of the controller
    const int cols = mType == Dash16 ? 240 : 320;
    const int rows = mType == Dash16 ? 320 : 480;
    int col = mMode & 0x20 ? mY : mX;
    int row = mMode & 0x20 ? mX : mY;
    col = mMode & 0x40 ? cols - 1 - col : col;
    row = mMode & 0x80 ? rows - 1 - row : row;

    // The Dash35B and Dash35S are used sideways, and the Dash16 shows the middle of the columns
    int x = mType == Dash16 ? col - 34 : row;
    int y = mType == Dash16 ? row : col;
    if (x >= 0 && x < mInfo.width && y >= 0 && y < mInfo.height) {
        mPicture[size_t(y * mInfo.width + x)] = 0xFF000000 | rgb;
    }

    if (++mX > mCol[1]) {
        mX = mCol[0];
        if (++mY > mRow[1]) {
            mY = mRow[0];
        }
    }
}

void DashSim::panelData(const uint8_t *data, int len)
{
    std::lock_guard<std::mutex> lock(mPanelLock);
    int size = mFormat == 6 ? 3 : 2;
    for (int i = 0;i < len;i++) {
        mPixel[mPixelLen++] = data[i];
        if (mPixelLen < size) {
            continue;
        }
        mPixelLen = 0;
        const uint8_t *p = mPixel;
        if (size == 3) {
            panelPixel(uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2]);
        } else {
            uint32_t v = uint32_t(p[0]) << 8 | p[1];
            panelPixel((v & 0xF800) << 8 | (v & 0x07E0) << 5 | (v & 0x001F) << 3);
        }
    }
    mFrame++;
}

void DashSim::bus(const uint8_t *data, int len)
{
    panelData(data, len);
}

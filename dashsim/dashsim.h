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

#ifndef DASHSIM_H
#define DASHSIM_H

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include "rv32.h"
#include "../lispBM/vl_api.h"

/*
 * A display of VESC Labs: its chip with the LispBM of the firmware, memory of the same size, the display controller
 * and the buttons. The program in guest/ runs on the chip, see dash_host.h for how it talks to this class.
 *
 * run() is a thread of its own, the other functions can be called from any thread.
 */
class DashSim : private Rv32::Host
{
public:
    enum Type { Dash35B, Dash35S, Dash16 };

    struct Info {
        const char *name;       // For the user and the command line
        const char *id;
        const char *hwName;     // In the firmware
        const char *chip;
        int width, height;      // The part of the picture that is visible
        int buttons;
        bool lever;             // Throttle lever
        bool gnss;              // Has a receiver
        double mhz;
    };

    struct Thread {
        int id;
        std::string name;
        double load;            // Share of the processor time, 0 to 1
        double loadMax;
    };

    struct Report {
        bool running;
        bool crashed;
        int errors;             // Printed by LispBM
        double time;            // Seconds since the start
        double load, loadMax;   // Of the evaluator, 0 to 1 over one second
        double gcLoad;
        double busyMax;         // Longest time without a pause in seconds
        std::string busyThread; // That ran most in it
        double waitLoad;        // Share of the time that the evaluator waited for the display and other parts
        int cells, cellsUsed, cellsUsedMax;         // After garbage collection
        int memory, memoryUsed, memoryUsedMax;      // Bytes
        int stack, stackMax;                        // Of the evaluator in the firmware, bytes
        int gcNum;
        double images;          // Per second
        double hostLoad;        // How much of this computer the simulation takes, above 1 it is too slow
        std::vector<Thread> threads;
        std::vector<std::string> warnings;
        std::vector<std::string> stubs; // Functions that were used and are not simulated
        std::vector<std::string> notes; // What to know about the code, but not a problem of the display
    };

    // The compiled programs of the C3 and the S31 have to stay valid
    DashSim(Type type, const uint8_t *program, size_t len);
    ~DashSim();

    static const Info &info(Type type);
    Type type() const { return mType; }

    // Same as in vl_api_t. The code and the image are kept until the next erase, like the flash of the display. Code
    // is stored before it is loaded, and boot starts LispBM with or without it.
    bool init(const vl_host_t *fns, void *host);
    void run();
    void kill();
    void erase();
    std::vector<uint8_t> &flash() { return mCpu.lisp.mem; } // Only while it does not run
    bool store(const char *code, int len);
    bool boot(bool loadCode);
    bool eval(const char *str, bool program);
    void stats(float *heap, float *mem, void *host, void (*global)(void *, const char *, double));
    void event(const char *what, int id, int arg, const uint8_t *data, int len);
    int threads(bool *done);
    void names(void *h, void (*name)(void *, const char *));

    void powerCycle(); // The next init is a start of the display and not only of the code
    // What conf-store has stored, used from the next power cycle
    std::map<std::string, double> confStored() const { return mConfStored; }
    void setConfStored(const std::string &name, double value) { mConfStored[name] = value; }
    void factoryReset(); // Settings of a new display, with WiFi and BLE on and less memory. Used from the next power cycle.
    // The buttons, by hand: a press lasts as long on the display as the hand made it, also when this computer is slower
    // than the display, and at least until the code has seen it. Presses with a time in seconds of the display come
    // after those that are not over yet.
    void setButton(int button, bool on);
    void press(int button, double seconds, int times = 1);
    int buttonsPressed(); // One bit per button, as the display sees them
    void setLever(double pos); // 0 to 1

    // The folder that is the memory card of the Dash35S, before init. Mounted also without code, as in the firmware.
    void setFiles(const std::filesystem::path &dir) { mFiles = dir; mMounted = hasFiles(); }
    bool hasFiles() const { return !mFiles.empty(); }
    // Where /sdcard/... is on this computer. Empty when the card is not mounted and for paths that leave the folder.
    std::filesystem::path filePath(const std::string &path) const;
    // Position with the speed in m/s and the heading in degrees that it moves with, or no fix
    void setGnss(double lat, double lon, double speed, double heading, double height, double hdop);
    void gnssOff();

    // The picture in RGB888 of the size in Info. Returns false when it is the same as at frame.
    bool picture(std::vector<uint32_t> &rgb, uint32_t *frame);
    double backlight();
    double time(); // Seconds that the chip ran since the start
    Report report();
    std::string reportText();
    void note(const std::string &str); // Printed at once and in the report
    void reportReset(); // Forget the highest values and the warnings

    // One start of the evaluator is over, e.g. an expression in the REPL
    std::atomic<int> evalDone{0};

private:
    enum State { Off, Ready, Sleep, Lock, Command };

    struct Task {
        Rv32::Cpu cpu;
        State state = Off;
        uint64_t wake = 0;
        uint32_t lock = 0;
        bool idle = false;
        uint64_t cycles = 0; // Clock cycle of a task on the other core
    };

    struct Cmd {
        int cmd = 0;
        int what = 0, id = 0, arg = 0;
        std::vector<uint8_t> data;
        std::shared_ptr<std::function<void(bool)>> done;
    };

    struct Load {
        std::string name;
        uint64_t cycles = 0;
        double load = 0.0, loadMax = 0.0;
    };

    struct Button {
        struct Edge { bool on; double wait; }; // Seconds after the one before
        std::deque<Edge> edges;
        bool on = false;            // As the display sees it
        bool hand = false;          // After all edges
        std::chrono::steady_clock::time_point moved;
        uint64_t changed = 0, read = 0;
        int reads = 0;              // Since it changed
    };

    bool call(Rv32::Cpu &cpu) override;
    void bus(const uint8_t *data, int len) override;

    void start();
    bool runOther();
    void tick();
    void second();
    void measure();
    void busyEnd();
    void account(uint64_t from, bool gc);
    void warn(const std::string &str);
    void print(const std::string &str);
    void crash();
    bool post(Cmd cmd, bool wait);
    bool sleepUntil(uint64_t time, bool idle);
    uint64_t us(double v) const { return uint64_t(v * mInfo.mhz); }

    int readButtons(int mask);
    double get(const std::string &what, int id);
    void set(const std::string &what, int id, double value);
    bool flashWrite(uint32_t offset, uint32_t value, int keep);
    int i2c(uint32_t addr, const uint8_t *tx, uint32_t txLen, uint8_t *rx, uint32_t rxLen);
    int file(const uint32_t *a, double *time);
    void closeFiles();
    void gnssMove();
    double gnss(const std::string &what, int id);

    void panelReset();
    void panelCommand(int cmd, const uint8_t *args, int len);
    void panelData(const uint8_t *data, int len);
    void panelPixel(uint32_t rgb);
    void panelWindow(int x, int y, int w, int h);

    Type mType;
    const Info &mInfo;
    Rv32 mCpu;
    const vl_host_t *mFns = nullptr;
    void *mHost = nullptr;

    // Shared with the other threads
    std::mutex mLock;
    std::condition_variable mWake;
    std::deque<Cmd> mQueue;
    bool mKill = true;
    bool mPower = true;
    bool mCrashed = false;
    std::map<std::string, double> mConf, mConfStored;

    Task mTasks[4]; // The commands, the evaluator, and on the other core what draws maps and writes logs
    Task *mTask = nullptr;
    Cmd mCmd;
    uint64_t mTickCycles;
    uint64_t mTickNext = 0;
    std::atomic<uint32_t> mTicks{0};
    void *mStatsHost = nullptr;
    void (*mStatsGlobal)(void *, const char *, double) = nullptr;
    void (*mStatsName)(void *, const char *) = nullptr;
    float mHeapUse = 0.0f, mMemUse = 0.0f;
    int mThreads = 0;
    bool mThreadsDone = true;
    std::set<std::string> mStubs;
    int mRawSpeed = 0; // Uses of the speed and distance of an ESC
    uint32_t mCells = 0, mMemoryKb = 0;
    uint32_t mCodeLen = 0;

    // Parts next to the chip
    std::mutex mButtonLock;
    Button mButtons[4];
    std::atomic<double> mLever{0.45};
    std::atomic<bool> mPull{false};
    int mAdsChannel = 0;
    std::map<int, int> mPins;
    std::map<int, int> mPwmPin;
    std::deque<uint64_t> mSpi;      // When the queued transfers are done
    uint64_t mJobFree[3] = {};
    uint64_t mWorker = 0, mTransfer = 0;

    struct File {
        std::fstream stream;
        int64_t pos = 0;
        bool append = false;
    };
    struct Dir {
        std::vector<std::filesystem::directory_entry> entries;
        size_t next = 0;
    };
    std::filesystem::path mFiles;
    std::atomic<bool> mMounted{false};
    std::unique_ptr<File> mOpen[5]; // The firmware can open as many
    std::map<int, Dir> mDirs;

    struct Gnss { bool fix = false; double lat = 0.0, lon = 0.0, speed = 0.0, heading = 0.0, height = 0.0, hdop = 0.0, time = 0.0; };
    std::mutex mGnssLock;
    Gnss mGnss;

    // Display controller
    std::mutex mPanelLock;
    std::vector<uint32_t> mPicture;
    std::atomic<uint32_t> mFrame{1};
    std::atomic<double> mBacklight{0.0};
    bool mDisplayOn = false;
    int mPanelCmd = 0;
    uint8_t mMode = 0;
    int mFormat = 0x05;
    int mCol[2] = {}, mRow[2] = {}, mX = 0, mY = 0;
    uint8_t mPixel[3];
    int mPixelLen = 0;

    // Report
    std::mutex mReportLock;
    Report mReport = {};
    std::map<int, Load> mLoads;
    std::set<std::string> mWarned;
    uint64_t mBusy = 0, mGc = 0, mWait = 0, mBusyStart = 0, mSecond = 0;
    std::map<int, uint64_t> mBusyThreads;
    int mImages = 0;
    uint32_t mOverload = 0; // One bit per second
    bool mForget = false;   // The highest use of memory and heap, for reportReset
    int mForgetGc = 0;      // Garbage collections until then
};

#endif // DASHSIM_H

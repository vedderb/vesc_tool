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

#ifndef RV32_H
#define RV32_H

#include <cstdint>
#include <memory>
#include <vector>

/*
 * Runs a program for the RISC-V chips of the displays and counts the clock cycles that it takes.
 *
 * The instructions are decoded once to blocks that end at a jump or at the end of a cache line. The cycles of the
 * instructions are added per block. Caches, jumps and calls to the simulator add their cycles when they happen.
 */
class Rv32
{
public:
    // Clock cycles in addition to one for every instruction
    struct Timing {
        int loadUse;        // The instruction after a load uses its value
        int branch;         // Taken branch
        int jump;           // jal
        int jumpReg;        // jalr
        int mul;
        int div;
        int fpu;            // Next instruction uses the result
        int fdiv;
        int missFlash;      // Cache miss, by where the data is
        int missPsram;
        int lineBits;       // Cache line size, 5 for 32 bytes
        int icacheSets;
        int dcacheSets;     // 0 when both use one cache
        int ways;
    };

    struct Cpu {
        uint32_t x[33];     // The last one takes writes to x0
        union Fp { float f; uint32_t u; } f[32];
        uint32_t pc;
        uint32_t fcsr;
    };

    struct Region {
        uint32_t base = 0, size = 0;
        std::vector<uint8_t> mem;
    };

    // Calls of the program (ecall) and writes to the display bus. The call returns false when the program has to stop.
    class Host {
    public:
        virtual ~Host() {}
        virtual bool call(Cpu &cpu) = 0;
        virtual void bus(const uint8_t *data, int len) = 0;
    };

    enum Stop { StopLimit, StopHost, StopFault };

    Rv32(const Timing &timing, Host *host);

    // Run until the cycle counter is at the limit or the host stops
    Stop run(Cpu &cpu, uint64_t limit);
    void reset(); // The caches

    // Memory of the program, null when it is not all in one region
    uint8_t *ptr(uint32_t addr, uint32_t len = 1);
    uint32_t read32(uint32_t addr);
    void write32(uint32_t addr, uint32_t value);
    const char *str(uint32_t addr);

    void addCode(uint32_t base, uint32_t size);
    void cacheClear();

    Region ram, rom, flash, lisp, mbox, psram;
    uint64_t cycles = 0;
    uint64_t instructions = 0;
    uint64_t misses = 0;
    uint32_t faultPc = 0, faultAddr = 0;

private:
    struct Op {
        uint8_t code, rd, rs1, rs2;
        int32_t imm;
        uint32_t aux;       // Index of the block that is jumped to, or the address to return to
        uint32_t pc;
    };

    struct Code {
        uint32_t base = 0, size = 0;
        std::vector<int32_t> block;
    };

    struct Cache {
        std::vector<uint32_t> tags; // Sets with the most recently used line first
        int sets = 0, ways = 0;
        bool access(uint32_t line);
    };

    uint32_t block(uint32_t pc);
    void decode(uint32_t pc);
    bool decodeOp(uint32_t pc, Op &op, int &len);
    uint8_t *slow(uint32_t addr);

    Timing mTiming;
    Host *mHost;
    std::unique_ptr<Op[]> mOps;
    uint32_t mOpNum = 0;
    Code mCode[2];
    Cache mIcache, mDcache;
    uint32_t mLastLine = 0xFFFFFFFF;
    uint32_t mBusLast = 1;
    int mBusLen = 0;
    uint8_t mBus[3072];
};

#endif // RV32_H

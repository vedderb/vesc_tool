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

#include "rv32.h"
#include <cmath>
#include <cstring>

#define MAX_OPS (1 << 20)
#define NO_BLOCK 0xFFFFFFFFu
#define GPIO_CSR 0x805

#define OPS(X) \
    X(Block) X(Goto) X(Fault) X(Lui) X(Jal) X(Jalr) X(Beq) X(Bne) X(Blt) X(Bge) X(Bltu) X(Bgeu) \
    X(Lb) X(Lh) X(Lw) X(Lbu) X(Lhu) X(Sb) X(Sh) X(Sw) \
    X(Addi) X(Slti) X(Sltiu) X(Xori) X(Ori) X(Andi) X(Slli) X(Srli) X(Srai) \
    X(Add) X(Sub) X(Sll) X(Slt) X(Sltu) X(Xor) X(Srl) X(Sra) X(Or) X(And) \
    X(Mul) X(Mulh) X(Mulhsu) X(Mulhu) X(Div) X(Divu) X(Rem) X(Remu) \
    X(Ecall) X(Nop) X(Bus) X(Csrw) X(Csrs) X(Csrc) X(Amo) \
    X(Flw) X(Fsw) X(Fadd) X(Fsub) X(Fmul) X(Fdiv) X(Fsqrt) X(Fsgnj) X(Fsgnjn) X(Fsgnjx) X(Fmin) X(Fmax) \
    X(Feq) X(Flt) X(Fle) X(Fcvtws) X(Fcvtwus) X(Fcvtsw) X(Fcvtswu) X(Fmvxw) X(Fmvwx) X(Fclass) X(Fma)

namespace {
enum Codes {
#define X(n) Op##n,
    OPS(X)
#undef X
};

inline int32_t sx(uint32_t v, int bits)
{
    return int32_t(v << (32 - bits)) >> (32 - bits);
}

float roundMode(float v, int rm)
{
    switch (rm) {
    case 1: return std::trunc(v);
    case 2: return std::floor(v);
    case 3: return std::ceil(v);
    case 4: return std::round(v);
    default: return std::nearbyint(v);
    }
}
}

Rv32::Rv32(const Timing &timing, Host *host) : mTiming(timing), mHost(host), mOps(new Op[MAX_OPS])
{
    mIcache.sets = timing.icacheSets;
    mDcache.sets = timing.dcacheSets;
    mIcache.ways = mDcache.ways = timing.ways;
    cacheClear();
}

void Rv32::addCode(uint32_t base, uint32_t size)
{
    Code &c = mCode[mCode[0].size > 0 ? 1 : 0];
    c.base = base;
    c.size = size;
    c.block.assign(size / 2, -1);
}

void Rv32::reset()
{
    cacheClear();
    mBusLast = 1;   // Between two bytes, so that the first write is not one byte too many
    mBusLen = 0;
}

void Rv32::cacheClear()
{
    mIcache.tags.assign(size_t(mIcache.sets * mIcache.ways), NO_BLOCK);
    mDcache.tags.assign(size_t(mDcache.sets * mDcache.ways), NO_BLOCK);
    mLastLine = 0xFFFFFFFF;
}

bool Rv32::Cache::access(uint32_t line)
{
    uint32_t *t = &tags[size_t(line & uint32_t(sets - 1)) * size_t(ways)];
    if (t[0] == line) {
        return true;
    }

    uint32_t last = t[0];
    for (int i = 1;i < ways;i++) {
        uint32_t now = t[i];
        t[i] = last;
        if (now == line) {
            t[0] = line;
            return true;
        }
        last = now;
    }
    t[0] = line;
    return false;
}

uint8_t *Rv32::ptr(uint32_t addr, uint32_t len)
{
    for (Region *r: {&ram, &psram, &flash, &rom, &lisp, &mbox}) {
        if (addr - r->base < r->size && len <= r->size - (addr - r->base)) {
            return r->mem.data() + (addr - r->base);
        }
    }
    return nullptr;
}

uint32_t Rv32::read32(uint32_t addr)
{
    uint32_t v = 0;
    if (uint8_t *p = ptr(addr, 4)) {
        memcpy(&v, p, 4);
    }
    return v;
}

void Rv32::write32(uint32_t addr, uint32_t value)
{
    if (uint8_t *p = ptr(addr, 4)) {
        memcpy(p, &value, 4);
    }
}

const char *Rv32::str(uint32_t addr)
{
    return ptr(addr) ? reinterpret_cast<const char*>(ptr(addr)) : "";
}

// Data that is not in the RAM of the chip
uint8_t *Rv32::slow(uint32_t addr)
{
    Cache &cache = mDcache.sets > 0 ? mDcache : mIcache;
    if (addr - psram.base < psram.size) {
        if (!cache.access(addr >> mTiming.lineBits)) {
            cycles += uint64_t(mTiming.missPsram);
            misses++;
        }
        return psram.mem.data() + (addr - psram.base);
    }

    for (Region *r: {&lisp, &flash}) {
        if (addr - r->base < r->size) {
            if (!cache.access(addr >> mTiming.lineBits)) {
                cycles += uint64_t(mTiming.missFlash);
                misses++;
            }
            return r->mem.data() + (addr - r->base);
        }
    }
    return ptr(addr, 4);
}

// The index of the decoded block that starts at pc
uint32_t Rv32::block(uint32_t pc)
{
    for (Code &c: mCode) {
        if (pc - c.base < c.size) {
            int32_t &b = c.block[(pc - c.base) / 2];
            if (b < 0) {
                decode(pc);
            }
            return uint32_t(b);
        }
    }
    return NO_BLOCK;
}

void Rv32::decode(uint32_t pc)
{
    Code &c = pc - mCode[0].base < mCode[0].size ? mCode[0] : mCode[1];
    bool cached = c.base == flash.base;
    int lineSize = 1 << mTiming.lineBits;

    if (mOpNum + 4096 > MAX_OPS) {
        // Does not happen with programs of this size
        mOpNum = 0;
        for (Code &code: mCode) {
            code.block.assign(code.block.size(), -1);
        }
    }

    for (;;) {
        if (pc - c.base >= c.size) {
            Op &op = mOps[mOpNum++];
            op.code = OpFault;
            op.pc = pc;
            return;
        }

        int32_t &index = c.block[(pc - c.base) / 2];
        if (index >= 0) {
            Op &op = mOps[mOpNum++];
            op.code = OpGoto;
            op.aux = uint32_t(index);
            op.pc = pc;
            return;
        }

        index = int32_t(mOpNum);
        Op &head = mOps[mOpNum++];
        head.code = OpBlock;
        head.pc = pc;
        head.aux = cached ? pc >> mTiming.lineBits : NO_BLOCK;
        int num = 0, cost = 0;
        int lastRd = -1;  // Register that a load wrote just before
        int lastRdCost = 0;

        for (;;) {
            Op &op = mOps[mOpNum++];
            int len = 0;
            memset(&op, 0, sizeof(op));
            op.pc = pc;
            if (!decodeOp(pc, op, len)) {
                op.code = OpFault;
                head.rd = uint8_t(num);
                head.imm = cost;
                return;
            }
            num++;
            cost++;

            bool store = op.code >= OpSb && op.code <= OpSw;
            bool fp = op.code >= OpFlw;
            if (lastRd >= 0 && (op.rs1 == (lastRd & 31) || op.rs2 == (lastRd & 31)) &&
                    (lastRd >= 32) == (fp && op.code != OpFlw) && !(store && op.rs1 != lastRd)) {
                cost += lastRdCost;
            }
            lastRd = -1;
            if (op.code >= OpLb && op.code <= OpLhu) {
                lastRd = op.rd < 32 ? op.rd : -1;
                lastRdCost = mTiming.loadUse;
            } else if (op.code >= OpMul && op.code <= OpMulhu) {
                cost += mTiming.mul;
            } else if (op.code >= OpDiv && op.code <= OpRemu) {
                cost += mTiming.div;
            } else if (op.code == OpFdiv || op.code == OpFsqrt) {
                cost += mTiming.fdiv;
            } else if (op.code == OpFlw) {
                lastRd = 32 + op.rd;
                lastRdCost = mTiming.loadUse;
            } else if (fp && op.code != OpFsw) {
                lastRd = 32 + op.rd;
                lastRdCost = mTiming.fpu;
            } else if (op.code == OpJal) {
                cost += mTiming.jump;
            } else if (op.code == OpJalr) {
                cost += mTiming.jumpReg;
            }

            uint32_t next = pc + uint32_t(len);
            bool jump = op.code == OpJal || op.code == OpJalr;
            bool end = jump || (op.code >= OpBeq && op.code <= OpBgeu) || op.code == OpEcall;
            bool line = (next ^ pc) & uint32_t(~(lineSize - 1));
            pc = next;
            if (jump) {
                head.rd = uint8_t(num);
                head.imm = cost;
                return;
            }
            if (end || line) {
                break;
            }
        }
        head.rd = uint8_t(num);
        head.imm = cost;
    }
}

bool Rv32::decodeOp(uint32_t pc, Op &op, int &len)
{
    const uint8_t *p = ptr(pc, 4);
    if (!p) {
        return false;
    }
    uint32_t i;
    memcpy(&i, p, 4);

    auto set = [&op](int code, uint32_t rd, uint32_t rs1, uint32_t rs2, int32_t imm) {
        op.code = uint8_t(code);
        op.rd = uint8_t(rd == 0 ? 32 : rd);
        op.rs1 = uint8_t(rs1);
        op.rs2 = uint8_t(rs2);
        op.imm = imm;
    };
    auto jump = [&](uint32_t rd, uint32_t target) {
        set(OpJal, rd, 0, 0, int32_t(target));
        op.aux = NO_BLOCK;
        op.pc = pc + uint32_t(len); // To return to
    };

    if ((i & 3) != 3) {
        len = 2;
        i &= 0xFFFF;
        uint32_t f3 = i >> 13;
        uint32_t rd = (i >> 7) & 31, rs2 = (i >> 2) & 31;
        uint32_t rdc = 8 + ((i >> 2) & 7), rsc = 8 + ((i >> 7) & 7);
        int32_t imm6 = sx(((i >> 7) & 0x20) | ((i >> 2) & 31), 6);
        int32_t lwImm = int32_t(((i >> 7) & 0x38) | ((i >> 4) & 4) | ((i << 1) & 0x40));

        switch ((i & 3) << 3 | f3) {
        case 000: {
            int32_t imm = int32_t(((i >> 7) & 0x30) | ((i >> 1) & 0x3C0) | ((i >> 4) & 4) | ((i >> 2) & 8));
            if (imm == 0) {
                return false;
            }
            set(OpAddi, rdc, 2, 0, imm);
        } break;
        case 002: set(OpLw, rdc, rsc, 0, lwImm); break;
        case 003: set(OpFlw, rdc, rsc, 0, lwImm); break;
        case 006: set(OpSw, 0, rsc, rdc, lwImm); break;
        case 007: set(OpFsw, 0, rsc, rdc, lwImm); break;
        case 010: set(rd == 0 ? OpNop : OpAddi, rd, rd, 0, imm6); break;
        case 011:
        case 015: {
            int32_t imm = sx(((i >> 1) & 0x800) | ((i >> 7) & 0x10) | ((i >> 1) & 0x300) | ((i << 2) & 0x400) |
                             ((i >> 1) & 0x40) | ((i << 1) & 0x80) | ((i >> 2) & 0xE) | ((i << 3) & 0x20), 12);
            jump(f3 == 1 ? 1 : 0, pc + uint32_t(imm));
        } break;
        case 012: set(OpLui, rd, 0, 0, imm6); break;
        case 013:
            if (rd == 2) {
                set(OpAddi, 2, 2, 0, sx(((i >> 3) & 0x200) | ((i >> 2) & 0x10) | ((i << 1) & 0x40) |
                                        ((i << 4) & 0x180) | ((i << 3) & 0x20), 10));
            } else {
                set(OpLui, rd, 0, 0, imm6 * 4096);
            }
            break;
        case 014: {
            uint32_t sh = uint32_t(imm6) & 31;
            switch ((i >> 10) & 3) {
            case 0: set(OpSrli, rsc, rsc, 0, int32_t(sh)); break;
            case 1: set(OpSrai, rsc, rsc, 0, int32_t(sh)); break;
            case 2: set(OpAndi, rsc, rsc, 0, imm6); break;
            default: {
                if (i & 0x1000) {
                    return false;
                }
                static const int codes[] = {OpSub, OpXor, OpOr, OpAnd};
                set(codes[(i >> 5) & 3], rsc, rsc, rdc, 0);
            } break;
            }
        } break;
        case 016:
        case 017: {
            int32_t imm = sx(((i >> 4) & 0x100) | ((i >> 7) & 0x18) | ((i << 1) & 0xC0) | ((i >> 2) & 6) |
                             ((i << 3) & 0x20), 9);
            set(f3 == 6 ? OpBeq : OpBne, 0, rsc, 0, int32_t(pc + uint32_t(imm)));
            op.aux = NO_BLOCK;
        } break;
        case 020: set(OpSlli, rd, rd, 0, imm6 & 31); break;
        case 022: set(OpLw, rd, 2, 0, int32_t(((i >> 7) & 0x20) | ((i >> 2) & 0x1C) | ((i << 4) & 0xC0))); break;
        case 023: set(OpFlw, rd, 2, 0, int32_t(((i >> 7) & 0x20) | ((i >> 2) & 0x1C) | ((i << 4) & 0xC0)));
            op.rd = uint8_t(rd);
            break;
        case 024:
            if (rs2 != 0) {
                set(OpAdd, rd, i & 0x1000 ? rd : 0, rs2, 0);
            } else if (rd != 0) {
                set(OpJalr, i & 0x1000 ? 1 : 0, rd, 0, 0);
                op.aux = pc + 2;
            } else {
                return false; // ebreak
            }
            break;
        case 026: set(OpSw, 0, 2, rs2, int32_t(((i >> 7) & 0x3C) | ((i >> 1) & 0xC0))); break;
        case 027: set(OpFsw, 0, 2, rs2, int32_t(((i >> 7) & 0x3C) | ((i >> 1) & 0xC0))); break;
        default: return false;
        }
        return true;
    }

    len = 4;
    uint32_t rd = (i >> 7) & 31, rs1 = (i >> 15) & 31, rs2 = (i >> 20) & 31, f3 = (i >> 12) & 7, f7 = i >> 25;
    int32_t immI = int32_t(i) >> 20;
    int32_t immS = ((int32_t(i) >> 25) << 5) | int32_t(rd);

    switch (i & 0x7F) {
    case 0x37: set(OpLui, rd, 0, 0, int32_t(i & 0xFFFFF000)); break;
    case 0x17: set(OpLui, rd, 0, 0, int32_t(pc + (i & 0xFFFFF000))); break;
    case 0x6F: {
        int32_t imm = sx(((i >> 11) & 0x100000) | (i & 0xFF000) | ((i >> 9) & 0x800) | ((i >> 20) & 0x7FE), 21);
        jump(rd, pc + uint32_t(imm));
    } break;
    case 0x67:
        set(OpJalr, rd, rs1, 0, immI);
        op.aux = pc + 4;
        break;
    case 0x63: {
        static const int codes[] = {OpBeq, OpBne, -1, -1, OpBlt, OpBge, OpBltu, OpBgeu};
        int32_t imm = sx(((i >> 19) & 0x1000) | ((i << 4) & 0x800) | ((i >> 20) & 0x7E0) | ((i >> 7) & 0x1E), 13);
        if (codes[f3] < 0) {
            return false;
        }
        set(codes[f3], 0, rs1, rs2, int32_t(pc + uint32_t(imm)));
        op.aux = NO_BLOCK;
    } break;
    case 0x03: {
        static const int codes[] = {OpLb, OpLh, OpLw, -1, OpLbu, OpLhu, -1, -1};
        if (codes[f3] < 0) {
            return false;
        }
        set(codes[f3], rd, rs1, 0, immI);
    } break;
    case 0x23:
        if (f3 > 2) {
            return false;
        }
        set(OpSb + int(f3), 0, rs1, rs2, immS);
        break;
    case 0x13: {
        static const int codes[] = {OpAddi, OpSlli, OpSlti, OpSltiu, OpXori, OpSrli, OpOri, OpAndi};
        bool shift = f3 == 1 || f3 == 5;
        set(f3 == 5 && f7 == 0x20 ? int(OpSrai) : codes[f3], rd, rs1, 0, shift ? int32_t(rs2) : immI);
        if (shift && f7 != 0 && !(f3 == 5 && f7 == 0x20)) {
            return false;
        }
    } break;
    case 0x33: {
        static const int codes[] = {OpAdd, OpSll, OpSlt, OpSltu, OpXor, OpSrl, OpOr, OpAnd};
        static const int codesM[] = {OpMul, OpMulh, OpMulhsu, OpMulhu, OpDiv, OpDivu, OpRem, OpRemu};
        int code;
        if (f7 == 0) {
            code = codes[f3];
        } else if (f7 == 1) {
            code = codesM[f3];
        } else if (f7 == 0x20 && (f3 == 0 || f3 == 5)) {
            code = f3 == 0 ? OpSub : OpSra;
        } else {
            return false;
        }
        set(code, rd, rs1, rs2, 0);
    } break;
    case 0x0F: set(OpNop, 0, 0, 0, 0); break;
    case 0x73: {
        uint32_t csr = i >> 20;
        if (f3 == 0) {
            if (csr != 0) {
                return false;
            }
            set(OpEcall, 0, 0, 0, 0);
            op.aux = pc + 4;
        } else if (csr == GPIO_CSR && f3 == 1) {
            set(OpBus, 0, rs1, 0, 0);
        } else {
            // csrrw, csrrs and csrrc, and the ones with a constant
            set((f3 & 3) == 1 ? OpCsrw : ((f3 & 3) == 2 ? OpCsrs : OpCsrc), rd, rs1, f3 >> 2, int32_t(csr));
            if (csr < 1 || csr > 3) {
                op.code = OpNop; // Interrupts
            }
        }
    } break;
    case 0x2F:
        if (f3 != 2) {
            return false;
        }
        set(OpAmo, rd, rs1, rs2, int32_t(f7 >> 2));
        break;
    case 0x07:
        set(OpFlw, rd, rs1, 0, immI);
        op.rd = uint8_t(rd);
        break;
    case 0x27: set(OpFsw, 0, rs1, rs2, immS); break;
    case 0x43: case 0x47: case 0x4B: case 0x4F:
        // rs3 and the signs of the product and the sum
        set(OpFma, rd, rs1, rs2, int32_t((i >> 27) | ((i & 0x7F) == 0x4B || (i & 0x7F) == 0x4F ? 32 : 0) |
                                         ((i & 0x7F) == 0x47 || (i & 0x7F) == 0x4F ? 64 : 0)));
        op.rd = uint8_t(rd);
        break;
    case 0x53: {
        bool toInt = false;
        int code = -1;
        switch (f7) {
        case 0x00: code = OpFadd; break;
        case 0x04: code = OpFsub; break;
        case 0x08: code = OpFmul; break;
        case 0x0C: code = OpFdiv; break;
        case 0x2C: code = OpFsqrt; break;
        case 0x10: code = f3 < 3 ? OpFsgnj + int(f3) : -1; break;
        case 0x14: code = f3 < 2 ? OpFmin + int(f3) : -1; break;
        case 0x50: code = f3 == 2 ? OpFeq : (f3 == 1 ? OpFlt : OpFle); toInt = true; break;
        case 0x60: code = rs2 == 0 ? OpFcvtws : OpFcvtwus; toInt = true; break;
        case 0x68: code = rs2 == 0 ? OpFcvtsw : OpFcvtswu; break;
        case 0x70: code = f3 == 0 ? OpFmvxw : OpFclass; toInt = true; break;
        case 0x78: code = OpFmvwx; break;
        default: break;
        }
        if (code < 0) {
            return false;
        }
        set(code, rd, rs1, rs2, int32_t(f3));
        if (!toInt) {
            op.rd = uint8_t(rd);
        }
    } break;
    default: return false;
    }

    if (op.code == OpFlw || op.code == OpFsw || op.code >= OpFadd) {
        return psram.size > 0; // Only the S31 has an FPU
    }
    return true;
}

#if defined(__GNUC__)
#define DISPATCH() goto *labels[op->code]
#define CASE(n) L##n:
#else
#define DISPATCH() goto dispatch
#define CASE(n) case Op##n:
#endif
#define NEXT() { op++; DISPATCH(); }

#define RD x[op->rd]
#define RS1 x[op->rs1]
#define RS2 x[op->rs2]
#define FD f[op->rd].f
#define FS1 f[op->rs1].f
#define FS2 f[op->rs2].f

Rv32::Stop Rv32::run(Cpu &cpu, uint64_t limit)
{
    uint32_t *x = cpu.x;
    Cpu::Fp *f = cpu.f;
    uint8_t *ramMem = ram.mem.data();
    const uint32_t ramBase = ram.base, ramSize = ram.size;
    const Op *ops = mOps.get();
    uint32_t target = cpu.pc;
    const Op *op = nullptr;
    x[0] = 0;

#if defined(__GNUC__)
    static const void *labels[] = {
#define X(n) &&L##n,
        OPS(X)
#undef X
    };
#endif

    // The address of a load or store
#define MEM(offs) \
    uint32_t addr = RS1 + uint32_t(offs); \
    uint8_t *p = ramMem + (addr - ramBase); \
    if (addr - ramBase >= ramSize) { \
        p = slow(addr); \
        if (!p) { \
            faultAddr = addr; \
            goto fault; \
        } \
    }
#define LOAD(type, conv) { MEM(op->imm); type v; memcpy(&v, p, sizeof(v)); RD = uint32_t(conv(v)); NEXT(); }
#define STORE(type) { MEM(op->imm); type v = type(RS2); memcpy(p, &v, sizeof(v)); NEXT(); }
#define BRANCH(cond) \
    if (cond) { \
        cycles += uint64_t(mTiming.branch); \
        if (op->aux != NO_BLOCK) { \
            op = ops + op->aux; \
            DISPATCH(); \
        } \
        target = uint32_t(op->imm); \
        goto link; \
    } \
    NEXT()

    {
        uint32_t b = block(target);
        if (b == NO_BLOCK) {
            faultPc = target;
            return StopFault;
        }
        op = ops + b;
        DISPATCH();
    }

    // First jump to a block, the next ones go directly to it
link:
    {
        uint32_t b = block(target);
        if (b == NO_BLOCK) {
            faultPc = op->pc;
            faultAddr = target;
            return StopFault;
        }
        const_cast<Op*>(op)->aux = b;
        op = ops + b;
        DISPATCH();
    }

#if !defined(__GNUC__)
dispatch:
    switch (op->code) {
#endif

    CASE(Block) {
        if (cycles >= limit) {
            cpu.pc = op->pc;
            return StopLimit;
        }
        cycles += uint64_t(op->imm);
        instructions += op->rd;
        if (op->aux != mLastLine && op->aux != NO_BLOCK) {
            mLastLine = op->aux;
            if (!mIcache.access(op->aux)) {
                cycles += uint64_t(mTiming.missFlash);
                misses++;
            }
        }
        NEXT();
    }
    CASE(Goto) {
        op = ops + op->aux;
        DISPATCH();
    }
    CASE(Fault) {
        goto fault;
    }

    CASE(Lui) { RD = uint32_t(op->imm); NEXT(); }
    CASE(Jal) {
        RD = op->pc;
        if (op->aux != NO_BLOCK) {
            op = ops + op->aux;
            DISPATCH();
        }
        target = uint32_t(op->imm);
        goto link;
    }
    CASE(Jalr) {
        target = (RS1 + uint32_t(op->imm)) & ~1u;
        RD = op->aux;
        uint32_t b = block(target);
        if (b == NO_BLOCK) {
            faultPc = op->pc;
            faultAddr = target;
            return StopFault;
        }
        op = ops + b;
        DISPATCH();
    }
    CASE(Beq) { BRANCH(RS1 == RS2); }
    CASE(Bne) { BRANCH(RS1 != RS2); }
    CASE(Blt) { BRANCH(int32_t(RS1) < int32_t(RS2)); }
    CASE(Bge) { BRANCH(int32_t(RS1) >= int32_t(RS2)); }
    CASE(Bltu) { BRANCH(RS1 < RS2); }
    CASE(Bgeu) { BRANCH(RS1 >= RS2); }

    CASE(Lb) LOAD(int8_t, int32_t)
    CASE(Lh) LOAD(int16_t, int32_t)
    CASE(Lw) LOAD(uint32_t, uint32_t)
    CASE(Lbu) LOAD(uint8_t, uint32_t)
    CASE(Lhu) LOAD(uint16_t, uint32_t)
    CASE(Sb) STORE(uint8_t)
    CASE(Sh) STORE(uint16_t)
    CASE(Sw) STORE(uint32_t)

    CASE(Addi) { RD = RS1 + uint32_t(op->imm); NEXT(); }
    CASE(Slti) { RD = int32_t(RS1) < op->imm; NEXT(); }
    CASE(Sltiu) { RD = RS1 < uint32_t(op->imm); NEXT(); }
    CASE(Xori) { RD = RS1 ^ uint32_t(op->imm); NEXT(); }
    CASE(Ori) { RD = RS1 | uint32_t(op->imm); NEXT(); }
    CASE(Andi) { RD = RS1 & uint32_t(op->imm); NEXT(); }
    CASE(Slli) { RD = RS1 << op->imm; NEXT(); }
    CASE(Srli) { RD = RS1 >> op->imm; NEXT(); }
    CASE(Srai) { RD = uint32_t(int32_t(RS1) >> op->imm); NEXT(); }
    CASE(Add) { RD = RS1 + RS2; NEXT(); }
    CASE(Sub) { RD = RS1 - RS2; NEXT(); }
    CASE(Sll) { RD = RS1 << (RS2 & 31); NEXT(); }
    CASE(Slt) { RD = int32_t(RS1) < int32_t(RS2); NEXT(); }
    CASE(Sltu) { RD = RS1 < RS2; NEXT(); }
    CASE(Xor) { RD = RS1 ^ RS2; NEXT(); }
    CASE(Srl) { RD = RS1 >> (RS2 & 31); NEXT(); }
    CASE(Sra) { RD = uint32_t(int32_t(RS1) >> (RS2 & 31)); NEXT(); }
    CASE(Or) { RD = RS1 | RS2; NEXT(); }
    CASE(And) { RD = RS1 & RS2; NEXT(); }

    CASE(Mul) { RD = RS1 * RS2; NEXT(); }
    CASE(Mulh) { RD = uint32_t((int64_t(int32_t(RS1)) * int64_t(int32_t(RS2))) >> 32); NEXT(); }
    CASE(Mulhsu) { RD = uint32_t((int64_t(int32_t(RS1)) * int64_t(uint64_t(RS2))) >> 32); NEXT(); }
    CASE(Mulhu) { RD = uint32_t((uint64_t(RS1) * uint64_t(RS2)) >> 32); NEXT(); }
    CASE(Div) {
        uint32_t a = RS1, b = RS2;
        RD = b == 0 ? 0xFFFFFFFF : (a == 0x80000000 && b == 0xFFFFFFFF ? a : uint32_t(int32_t(a) / int32_t(b)));
        NEXT();
    }
    CASE(Divu) { RD = RS2 == 0 ? 0xFFFFFFFF : RS1 / RS2; NEXT(); }
    CASE(Rem) {
        uint32_t a = RS1, b = RS2;
        RD = b == 0 ? a : (a == 0x80000000 && b == 0xFFFFFFFF ? 0 : uint32_t(int32_t(a) % int32_t(b)));
        NEXT();
    }
    CASE(Remu) { RD = RS2 == 0 ? RS1 : RS1 % RS2; NEXT(); }

    CASE(Ecall) {
        if (mBusLen > 0) {
            mHost->bus(mBus, mBusLen);
            mBusLen = 0;
        }
        cpu.pc = op->aux;
        if (!mHost->call(cpu)) {
            return StopHost;
        }
        NEXT();
    }
    CASE(Nop) { NEXT(); }
    CASE(Bus) {
        // The display takes the byte when the write line in bit 0 goes high
        uint32_t v = RS1;
        if (v & ~mBusLast & 1) {
            mBus[mBusLen++] = uint8_t(v & 0xFC);
            if (mBusLen == int(sizeof(mBus))) {
                mHost->bus(mBus, mBusLen);
                mBusLen = 0;
            }
        }
        mBusLast = v;
        NEXT();
    }

#define CSR(expr) { \
        uint32_t shift = op->imm == 2 ? 5 : 0, mask = op->imm == 1 ? 0x1F : (op->imm == 2 ? 7 : 0xFF); \
        uint32_t old = (cpu.fcsr >> shift) & mask, v = op->rs2 ? op->rs1 : RS1; \
        cpu.fcsr = (cpu.fcsr & ~(mask << shift)) | (((expr) & mask) << shift); \
        RD = old; \
        NEXT(); \
    }
    CASE(Csrw) CSR(v)
    CASE(Csrs) CSR(old | v)
    CASE(Csrc) CSR(old & ~v)

    CASE(Amo) {
        MEM(0);
        uint32_t old, v = RS2;
        memcpy(&old, p, 4);
        switch (op->imm) {
        case 0: v = old + v; break;
        case 1: break;
        case 2: v = old; break; // lr
        case 3: old = 0; break; // sc, which always works on one core
        case 4: v = old ^ v; break;
        case 8: v = old | v; break;
        case 12: v = old & v; break;
        default: goto fault;
        }
        memcpy(p, &v, 4);
        RD = old;
        NEXT();
    }

    CASE(Flw) { MEM(op->imm); memcpy(&f[op->rd].u, p, 4); NEXT(); }
    CASE(Fsw) { MEM(op->imm); memcpy(p, &f[op->rs2].u, 4); NEXT(); }
    CASE(Fadd) { FD = FS1 + FS2; NEXT(); }
    CASE(Fsub) { FD = FS1 - FS2; NEXT(); }
    CASE(Fmul) { FD = FS1 * FS2; NEXT(); }
    CASE(Fdiv) { FD = FS1 / FS2; NEXT(); }
    CASE(Fsqrt) { FD = std::sqrt(FS1); NEXT(); }
    CASE(Fsgnj) { f[op->rd].u = (f[op->rs1].u & 0x7FFFFFFF) | (f[op->rs2].u & 0x80000000); NEXT(); }
    CASE(Fsgnjn) { f[op->rd].u = (f[op->rs1].u & 0x7FFFFFFF) | (~f[op->rs2].u & 0x80000000); NEXT(); }
    CASE(Fsgnjx) { f[op->rd].u = f[op->rs1].u ^ (f[op->rs2].u & 0x80000000); NEXT(); }
    CASE(Fmin) { FD = std::fmin(FS1, FS2); NEXT(); }
    CASE(Fmax) { FD = std::fmax(FS1, FS2); NEXT(); }
    CASE(Feq) { RD = FS1 == FS2; NEXT(); }
    CASE(Flt) { RD = FS1 < FS2; NEXT(); }
    CASE(Fle) { RD = FS1 <= FS2; NEXT(); }
    CASE(Fcvtws) {
        float v = roundMode(FS1, op->imm);
        RD = std::isnan(v) || v >= 2147483648.0f ? 0x7FFFFFFF : (v < -2147483648.0f ? 0x80000000 : uint32_t(int32_t(v)));
        NEXT();
    }
    CASE(Fcvtwus) {
        float v = roundMode(FS1, op->imm);
        RD = std::isnan(v) || v >= 4294967296.0f ? 0xFFFFFFFF : (v <= 0.0f ? 0 : uint32_t(v));
        NEXT();
    }
    CASE(Fcvtsw) { FD = float(int32_t(RS1)); NEXT(); }
    CASE(Fcvtswu) { FD = float(RS1); NEXT(); }
    CASE(Fmvxw) { RD = f[op->rs1].u; NEXT(); }
    CASE(Fmvwx) { f[op->rd].u = RS1; NEXT(); }
    CASE(Fclass) {
        float v = FS1;
        uint32_t neg = f[op->rs1].u >> 31;
        int bit;
        if (std::isnan(v)) {
            bit = f[op->rs1].u & 0x400000 ? 9 : 8;
        } else if (std::isinf(v)) {
            bit = neg ? 0 : 7;
        } else if (v == 0.0f) {
            bit = neg ? 3 : 4;
        } else if (std::fpclassify(v) == FP_SUBNORMAL) {
            bit = neg ? 2 : 5;
        } else {
            bit = neg ? 1 : 6;
        }
        RD = 1u << bit;
        NEXT();
    }
    CASE(Fma) {
        float a = op->imm & 32 ? -FS1 : FS1;
        float c = f[op->imm & 31].f;
        FD = std::fma(a, FS2, op->imm & 64 ? -c : c);
        NEXT();
    }

#if !defined(__GNUC__)
    default: goto fault;
    }
#endif

fault:
    faultPc = op->pc;
    return StopFault;
}

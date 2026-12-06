#pragma once

#include <cstdint>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>
#include <pthread.h>

namespace comfort {

// Clean AArch64 inline hooker with PC-relative prologue instruction relocation.
// Uses a 16-byte absolute branch patch:
//   LDR X16, #8   (0x58000050)
//   BR  X16       (0xD61F0200)
//   .quad target
class Arm64Hook {
public:
    static bool Install(void* target, void* detour, void** orig_out) {
        if (!target || !detour || !orig_out) return false;
        pthread_mutex_lock(&mutex());

        uint8_t* slot = alloc_trampoline_slot(256);
        if (!slot) {
            pthread_mutex_unlock(&mutex());
            return false;
        }

        const uint32_t* src = reinterpret_cast<const uint32_t*>(target);
        uint32_t* dst = reinterpret_cast<uint32_t*>(slot);
        uintptr_t src_pc = reinterpret_cast<uintptr_t>(target);

        // Relocate first 4 instructions (16 bytes) safely into trampoline
        for (int i = 0; i < 4; ++i) {
            uint32_t insn = src[i];
            uintptr_t pc = src_pc + static_cast<uintptr_t>(i * 4);
            if (!relocate_insn(insn, pc, dst)) {
                pthread_mutex_unlock(&mutex());
                return false;
            }
        }

        // Jump back to target + 16
        emit_abs_jump(dst, src_pc + 16);
        __builtin___clear_cache(reinterpret_cast<char*>(slot),
                                reinterpret_cast<char*>(dst));

        // Patch target with 16-byte absolute branch to detour
        const size_t page_sz = static_cast<size_t>(sysconf(_SC_PAGESIZE));
        uintptr_t page_start = src_pc & ~(page_sz - 1);
        size_t patch_len = ((src_pc + 16 - page_start) + page_sz - 1) & ~(page_sz - 1);

        if (mprotect(reinterpret_cast<void*>(page_start), patch_len,
                     PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
            pthread_mutex_unlock(&mutex());
            return false;
        }

        uint32_t* patch = reinterpret_cast<uint32_t*>(target);
        emit_abs_jump(patch, reinterpret_cast<uintptr_t>(detour));
        __builtin___clear_cache(reinterpret_cast<char*>(target),
                                reinterpret_cast<char*>(target) + 16);

        mprotect(reinterpret_cast<void*>(page_start), patch_len,
                 PROT_READ | PROT_EXEC);

        *orig_out = slot;
        pthread_mutex_unlock(&mutex());
        return true;
    }

private:
    static pthread_mutex_t& mutex() {
        static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
        return m;
    }

    static uint8_t* alloc_trampoline_slot(size_t bytes) {
        static uint8_t* pool = nullptr;
        static size_t used = 0;
        static size_t cap = 0;
        if (!pool || used + bytes > cap) {
            size_t sz = static_cast<size_t>(sysconf(_SC_PAGESIZE)) * 4;
            void* mem = mmap(nullptr, sz, PROT_READ | PROT_WRITE | PROT_EXEC,
                             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (mem == MAP_FAILED) return nullptr;
            pool = reinterpret_cast<uint8_t*>(mem);
            used = 0;
            cap = sz;
        }
        uint8_t* out = pool + used;
        used += (bytes + 15) & ~size_t(15);
        return out;
    }

    static int64_t sign_extend(uint64_t val, int bits) {
        uint64_t shift = 64 - bits;
        return static_cast<int64_t>(val << shift) >> shift;
    }

    static void emit_abs_jump(uint32_t*& dst, uintptr_t addr) {
        *dst++ = 0x58000050u; // LDR X16, #8
        *dst++ = 0xD61F0200u; // BR  X16
        *dst++ = static_cast<uint32_t>(addr & 0xFFFFFFFFull);
        *dst++ = static_cast<uint32_t>((addr >> 32) & 0xFFFFFFFFull);
    }

    static void emit_load_imm64(uint32_t*& dst, uint32_t rd, uint64_t val) {
        // LDR Xd, #8; B #12; .quad val
        *dst++ = 0x58000040u | (rd & 31u); // LDR Xd, +8
        *dst++ = 0x14000003u;              // B +12 (skip 8-byte literal)
        *dst++ = static_cast<uint32_t>(val & 0xFFFFFFFFull);
        *dst++ = static_cast<uint32_t>((val >> 32) & 0xFFFFFFFFull);
    }

    static bool relocate_insn(uint32_t insn, uintptr_t pc, uint32_t*& dst) {
        // 1. ADRP / ADR: op0 = (insn & 0x1F000000) == 0x10000000
        if ((insn & 0x1F000000u) == 0x10000000u) {
            bool is_adrp = (insn & 0x80000000u) != 0;
            uint32_t rd = insn & 31u;
            uint64_t immlo = (insn >> 29) & 0x3u;
            uint64_t immhi = (insn >> 5) & 0x7FFFFu;
            int64_t imm = sign_extend((immhi << 2) | immlo, 21);
            uintptr_t target = is_adrp ? ((pc & ~uintptr_t(0xFFFull)) + (imm << 12))
                                       : (pc + imm);
            emit_load_imm64(dst, rd, target);
            return true;
        }
        // 2. B / BL: (insn & 0x7C000000) == 0x14000000
        if ((insn & 0x7C000000u) == 0x14000000u) {
            bool is_bl = (insn & 0x80000000u) != 0;
            int64_t imm26 = sign_extend(insn & 0x03FFFFFFu, 26) << 2;
            uintptr_t target = pc + imm26;
            if (is_bl) {
                // LDR X16, #12; BLR X16; B #12; .quad target
                *dst++ = 0x58000070u; // LDR X16, +12
                *dst++ = 0xD63F0200u; // BLR X16
                *dst++ = 0x14000003u; // B +12
                *dst++ = static_cast<uint32_t>(target & 0xFFFFFFFFull);
                *dst++ = static_cast<uint32_t>((target >> 32) & 0xFFFFFFFFull);
            } else {
                emit_abs_jump(dst, target);
            }
            return true;
        }
        // 3. CBZ / CBNZ: (insn & 0x7E000000) == 0x34000000
        if ((insn & 0x7E000000u) == 0x34000000u) {
            int64_t imm19 = sign_extend((insn >> 5) & 0x7FFFFu, 19) << 2;
            uintptr_t target = pc + imm19;
            // Invert condition and skip abs jump if NOT taken
            uint32_t inv = insn ^ 0x01000000u;
            inv = (inv & ~0x00FFFFE0u) | (5u << 5); // branch +20 bytes (past 16-byte abs jump)
            *dst++ = inv;
            emit_abs_jump(dst, target);
            return true;
        }
        // 4. TBZ / TBNZ: (insn & 0x7E000000) == 0x36000000
        if ((insn & 0x7E000000u) == 0x36000000u) {
            int64_t imm14 = sign_extend((insn >> 5) & 0x3FFFu, 14) << 2;
            uintptr_t target = pc + imm14;
            uint32_t inv = insn ^ 0x01000000u;
            inv = (inv & ~0x0007FFE0u) | (5u << 5);
            *dst++ = inv;
            emit_abs_jump(dst, target);
            return true;
        }
        // 5. B.cond: (insn & 0xFF000010) == 0x54000000
        if ((insn & 0xFF000010u) == 0x54000000u) {
            int64_t imm19 = sign_extend((insn >> 5) & 0x7FFFFu, 19) << 2;
            uintptr_t target = pc + imm19;
            uint32_t inv = insn ^ 0x1u; // invert condition bit 0
            inv = (inv & ~0x00FFFFE0u) | (5u << 5);
            *dst++ = inv;
            emit_abs_jump(dst, target);
            return true;
        }
        // 6. LDR literal (32/64-bit GP): (insn & 0x3B000000) == 0x18000000
        if ((insn & 0x3B000000u) == 0x18000000u) {
            bool is_simd = (insn & 0x04000000u) != 0;
            if (is_simd) return false; // rare SIMD literal in prologue
            uint32_t opc = (insn >> 30) & 3u;
            uint32_t rt = insn & 31u;
            int64_t imm19 = sign_extend((insn >> 5) & 0x7FFFFu, 19) << 2;
            uintptr_t target = pc + imm19;
            emit_load_imm64(dst, 16u, target); // X16 = target address
            if (opc == 0u)      *dst++ = 0xB9400200u | rt; // LDR Wt, [X16]
            else if (opc == 1u) *dst++ = 0xF9400200u | rt; // LDR Xt, [X16]
            else if (opc == 2u) *dst++ = 0xB9800200u | rt; // LDRSW Xt, [X16]
            else return false;
            return true;
        }
        // Non-PC-relative instruction: copy verbatim!
        *dst++ = insn;
        return true;
    }
};

} // namespace comfort

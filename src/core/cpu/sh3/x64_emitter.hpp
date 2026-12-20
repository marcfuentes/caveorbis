#pragma once

#include "../../common/types.hpp"
#include <cstddef>
#include <cstring>

namespace cave {

enum class X64Reg : u8 {
    RAX = 0, RCX = 1, RDX = 2, RBX = 3,
    RSP = 4, RBP = 5, RSI = 6, RDI = 7,
    R8  = 8, R9  = 9, R10 = 10, R11 = 11,
    R12 = 12, R13 = 13, R14 = 14, R15 = 15
};

// Lightweight x86-64 machine code emitter (System V ABI + AMD Jaguar MOVBE)
class X64Emitter {
public:
    void reset(u8* buf, std::size_t capacity) {
        buf_ = buf;
        cap_ = capacity;
        pos_ = 0;
    }

    std::size_t size() const { return pos_; }
    u8* current() const { return buf_ + pos_; }

    void emit8(u8 b) {
        if (pos_ < cap_) buf_[pos_++] = b;
    }

    void emit32(u32 v) {
        if (pos_ + 4 <= cap_) {
            std::memcpy(buf_ + pos_, &v, 4);
            pos_ += 4;
        }
    }

    void emit64(u64 v) {
        if (pos_ + 8 <= cap_) {
            std::memcpy(buf_ + pos_, &v, 8);
            pos_ += 8;
        }
    }

    void rex(bool w, X64Reg reg, X64Reg rm) {
        u8 v = 0x40;
        if (w) v |= 0x08;
        if (static_cast<u8>(reg) >= 8) v |= 0x04;
        if (static_cast<u8>(rm) >= 8)  v |= 0x01;
        if (v != 0x40) emit8(v);
    }

    void modrm(u8 mod, X64Reg reg, X64Reg rm) {
        emit8(static_cast<u8>((mod << 6) | ((static_cast<u8>(reg) & 7) << 3) | (static_cast<u8>(rm) & 7)));
    }

    // mov r32, imm32
    void mov_r32_imm32(X64Reg dst, u32 imm) {
        if (static_cast<u8>(dst) >= 8) emit8(0x41);
        emit8(static_cast<u8>(0xB8 + (static_cast<u8>(dst) & 7)));
        emit32(imm);
    }

    // mov r64, imm64
    void mov_r64_imm64(X64Reg dst, u64 imm) {
        rex(true, X64Reg::RAX, dst);
        emit8(static_cast<u8>(0xB8 + (static_cast<u8>(dst) & 7)));
        emit64(imm);
    }

    // mov r32, [base + disp32]
    void mov_r32_mem(X64Reg dst, X64Reg base, s32 disp) {
        rex(false, dst, base);
        emit8(0x8B);
        modrm(2, dst, base);
        if ((static_cast<u8>(base) & 7) == 4) emit8(0x24);
        emit32(static_cast<u32>(disp));
    }

    // mov [base + disp32], r32
    void mov_mem_r32(X64Reg base, s32 disp, X64Reg src) {
        rex(false, src, base);
        emit8(0x89);
        modrm(2, src, base);
        if ((static_cast<u8>(base) & 7) == 4) emit8(0x24);
        emit32(static_cast<u32>(disp));
    }

    // movbe r32, [base + disp32] (0F 38 F0 /r) — Jaguar hardware Big-Endian load
    void movbe_r32_mem(X64Reg dst, X64Reg base, s32 disp) {
        rex(false, dst, base);
        emit8(0x0F); emit8(0x38); emit8(0xF0);
        modrm(2, dst, base);
        if ((static_cast<u8>(base) & 7) == 4) emit8(0x24);
        emit32(static_cast<u32>(disp));
    }

    // movbe [base + disp32], r32 (0F 38 F1 /r) — Jaguar hardware Big-Endian store
    void movbe_mem_r32(X64Reg base, s32 disp, X64Reg src) {
        rex(false, src, base);
        emit8(0x0F); emit8(0x38); emit8(0xF1);
        modrm(2, src, base);
        if ((static_cast<u8>(base) & 7) == 4) emit8(0x24);
        emit32(static_cast<u32>(disp));
    }

    // add r32, r32
    void add_r32_r32(X64Reg dst, X64Reg src) {
        rex(false, src, dst);
        emit8(0x01);
        modrm(3, src, dst);
    }

    // add r32, imm32
    void add_r32_imm32(X64Reg dst, s32 imm) {
        rex(false, X64Reg::RAX, dst);
        emit8(0x81);
        modrm(3, X64Reg::RAX, dst);
        emit32(static_cast<u32>(imm));
    }

    // sub r64, imm32 (for cycles_remaining in RBX)
    void sub_r64_imm32(X64Reg dst, s32 imm) {
        rex(true, static_cast<X64Reg>(5), dst);
        emit8(0x81);
        modrm(3, static_cast<X64Reg>(5), dst);
        emit32(static_cast<u32>(imm));
    }

    // jmp rel32
    std::size_t jmp_rel32(s32 rel = 0) {
        emit8(0xE9);
        const std::size_t patch_ofs = pos_;
        emit32(static_cast<u32>(rel));
        return patch_ofs;
    }

    void patch_rel32(std::size_t patch_ofs, std::size_t target_ofs) {
        const s32 rel = static_cast<s32>(target_ofs) - static_cast<s32>(patch_ofs + 4);
        if (patch_ofs + 4 <= cap_) {
            std::memcpy(buf_ + patch_ofs, &rel, 4);
        }
    }

    void ret() { emit8(0xC3); }

private:
    u8* buf_ = nullptr;
    std::size_t cap_ = 0;
    std::size_t pos_ = 0;
};

} // namespace cave

#include "sh3_jit_x64.hpp"
#include <cstddef>
#include <cstring>

namespace cave {

bool Sh3JitX64::init() {
#if defined(CAVEORBIS_PLATFORM_PS4) && !defined(CAVEORBIS_PS4_ENABLE_SH3_JIT)
    // On PS4 the SH-3 JIT is disabled by default: it only translates 5 opcodes (no real gain),
    // reserves 16 MB of flexible memory and depends on kernel JIT mappings that vary with the
    // firmware/HEN. Any failure there kills the process (CE-34878-0). The interpreter is used instead.
    region_ = {};
    blocks_.clear();
    return false;
#endif
    region_ = PlatformJIT::allocate(kCodeCacheSize);
    if (!region_.rw_ptr) return false;
    emitter_.reset(static_cast<u8*>(region_.rw_ptr), region_.size);
    blocks_.clear();
    return region_.mode != JitMode::Interpreter;
}

void Sh3JitX64::shutdown() {
    blocks_.clear();
    PlatformJIT::free(region_);
}

void Sh3JitX64::invalidate_range(u32 phys_start, u32 phys_end) {
    for (auto it = blocks_.begin(); it != blocks_.end();) {
        const u32 p = it->first & 0x1FFFFFFFu;
        if (p >= phys_start && p < phys_end) it = blocks_.erase(it);
        else ++it;
    }
}

void Sh3JitX64::invalidate_all() {
    blocks_.clear();
    if (region_.rw_ptr) {
        emitter_.reset(static_cast<u8*>(region_.rw_ptr), region_.size);
    }
}

JitBlockInfo Sh3JitX64::compile_block(const Sh3State& cpu, u32 start_pc) {
    JitBlockInfo info{};
    if (!region_.rw_ptr) return info;

    // Reset cache cleanly if nearly full
    if (emitter_.size() + 4096 >= region_.size) {
        invalidate_all();
    }

    const std::size_t start_ofs = emitter_.size();
    u32 pc = start_pc;
    s32 static_cycles = 0;
    u32 insn_count = 0;
    bool ended_with_rts = false;

    auto emit_simple_op = [&](u16 op) -> bool {
        const u32 n = (op >> 8) & 0xF;
        const u32 m = (op >> 4) & 0xF;
        const u32 d8 = op & 0xFF;

        if (op == 0x0009) { // NOP
            static_cycles += 1;
            return true;
        }
        if ((op & 0xF000) == 0xE000) { // MOV #imm, Rn
            const s32 imm = static_cast<s32>(static_cast<s8>(d8));
            emitter_.mov_r32_imm32(X64Reg::RAX, static_cast<u32>(imm));
            emitter_.mov_mem_r32(X64Reg::RBP, static_cast<s32>(offsetof(Sh3State, r) + n * 4), X64Reg::RAX);
            static_cycles += 1;
            return true;
        }
        if ((op & 0xF000) == 0x7000) { // ADD #imm, Rn
            const s32 imm = static_cast<s32>(static_cast<s8>(d8));
            emitter_.mov_r32_mem(X64Reg::RAX, X64Reg::RBP, static_cast<s32>(offsetof(Sh3State, r) + n * 4));
            emitter_.add_r32_imm32(X64Reg::RAX, imm);
            emitter_.mov_mem_r32(X64Reg::RBP, static_cast<s32>(offsetof(Sh3State, r) + n * 4), X64Reg::RAX);
            static_cycles += 1;
            return true;
        }
        if ((op & 0xF00F) == 0x300C) { // ADD Rm, Rn
            emitter_.mov_r32_mem(X64Reg::RAX, X64Reg::RBP, static_cast<s32>(offsetof(Sh3State, r) + n * 4));
            emitter_.mov_r32_mem(X64Reg::RCX, X64Reg::RBP, static_cast<s32>(offsetof(Sh3State, r) + m * 4));
            emitter_.add_r32_r32(X64Reg::RAX, X64Reg::RCX);
            emitter_.mov_mem_r32(X64Reg::RBP, static_cast<s32>(offsetof(Sh3State, r) + n * 4), X64Reg::RAX);
            static_cycles += 1;
            return true;
        }
        if ((op & 0xF00F) == 0x6003) { // MOV Rm, Rn
            emitter_.mov_r32_mem(X64Reg::RAX, X64Reg::RBP, static_cast<s32>(offsetof(Sh3State, r) + m * 4));
            emitter_.mov_mem_r32(X64Reg::RBP, static_cast<s32>(offsetof(Sh3State, r) + n * 4), X64Reg::RAX);
            static_cycles += 1;
            return true;
        }
        return false;
    };

    for (int i = 0; i < 64; ++i) {
        u32 pen = 0;
        const u16 op = cpu.bus.read16(cpu.bus.ctx, pc & 0x1FFFFFFFu, true, pen);

        if (op == 0x000B) { // RTS: execute delay slot atomically, then set PC = PR
            const u16 slot_op = cpu.bus.read16(cpu.bus.ctx, (pc + 2) & 0x1FFFFFFFu, true, pen);
            if (!emit_simple_op(slot_op)) {
                break; // Stop cleanly BEFORE RTS so interpreter handles complex delay slot
            }
            emitter_.mov_r32_mem(X64Reg::RAX, X64Reg::RBP, static_cast<s32>(offsetof(Sh3State, pr)));
            emitter_.mov_mem_r32(X64Reg::RBP, static_cast<s32>(offsetof(Sh3State, pc)), X64Reg::RAX);
            static_cycles += 2;
            insn_count += 2;
            ended_with_rts = true;
            break;
        }

        if (!emit_simple_op(op)) {
            // Stop cleanly BEFORE unhandled opcode (never skip pc += 2!)
            break;
        }
        pc += 2;
        insn_count += 1;
    }

    if (insn_count == 0) {
        return info; // Caller falls back to sh3_step() for this opcode
    }

    // Deduct block static cycles from RBX (cycles_remaining)
    emitter_.sub_r64_imm32(X64Reg::RBX, static_cycles);
    if (!ended_with_rts) {
        emitter_.mov_r32_imm32(X64Reg::RAX, pc);
        emitter_.mov_mem_r32(X64Reg::RBP, static_cast<s32>(offsetof(Sh3State, pc)), X64Reg::RAX);
    }
    emitter_.ret();

    const std::size_t bytes = emitter_.size() - start_ofs;
    info.code_ptr = static_cast<u8*>(region_.rx_ptr) + start_ofs;
    info.code_bytes = bytes;
    info.end_pc = pc;
    info.static_cycles = static_cycles;
    info.insn_count = insn_count;
    blocks_[start_pc] = info;
    PlatformJIT::flush_icache(info.code_ptr, bytes);
    return info;
}

void Sh3JitX64::execute(Sh3State& cpu, s64 cycles) {
    if (region_.mode == JitMode::Interpreter) {
        sh3_execute(cpu, cycles);
        return;
    }

#if defined(__x86_64__) || defined(_M_X64)
    cpu.cycles_remaining = cycles;
    while (cpu.cycles_remaining > 0) {
        if (cpu.pending_irq != 0 && !(cpu.sr & Sh3State::kSrBl)) {
            // sh3_execute() overwrites cycles_remaining: preserve the slice's budget
            const s64 budget = cpu.cycles_remaining;
            const u64 before = cpu.total_cycles;
            sh3_execute(cpu, 8);
            cpu.cycles_remaining = budget - static_cast<s64>(cpu.total_cycles - before);
            continue;
        }
        auto it = blocks_.find(cpu.pc);
        JitBlockInfo blk = (it != blocks_.end()) ? it->second : compile_block(cpu, cpu.pc);
        if (blk.insn_count == 0 || !blk.code_ptr) {
            sh3_step(cpu);
            continue;
        }
        // Invoke compiled block with RBP = &cpu, RBX = cpu.cycles_remaining
        s64 rem = cpu.cycles_remaining;
        Sh3State* cpu_ptr = &cpu;
        void* fn = blk.code_ptr;
        asm volatile(
            "push %%rbp\n\t"
            "push %%rbx\n\t"
            "mov %%rsi, %%rbp\n\t"
            "mov %%rdi, %%rbx\n\t"
            "call *%%rax\n\t"
            "mov %%rbx, %%rdi\n\t"
            "pop %%rbx\n\t"
            "pop %%rbp\n\t"
            : "+D"(rem), "+S"(cpu_ptr), "+a"(fn)
            :
            : "rcx", "rdx", "r8", "r9", "r10", "r11", "memory", "cc"
        );
        cpu.total_cycles += static_cast<u64>(cpu.cycles_remaining - rem);
        cpu.cycles_remaining = rem;
    }
#else
    sh3_execute(cpu, cycles);
#endif
}

bool Sh3JitX64::verify_block_lockstep(const Sh3State& initial_state) {
    Sh3State ref = initial_state;

    JitBlockInfo blk = compile_block(initial_state, initial_state.pc);
    if (blk.insn_count == 0) return true; // Uncompiled opcode delegates to interpreter

    // Step interpreter for the exact compiled instruction count
    for (u32 i = 0; i < blk.insn_count; ++i) {
        sh3_step(ref);
    }

#if defined(__x86_64__) || defined(_M_X64)
    if (region_.mode != JitMode::Interpreter) {
        Sh3State jit_cpu = initial_state;
        execute(jit_cpu, blk.static_cycles);
        return std::memcmp(ref.r, jit_cpu.r, sizeof(ref.r)) == 0 && ref.pc == jit_cpu.pc;
    }
#endif
    // On non-x86-64 hosts (e.g. arm64 dev Mac), verify block end_pc and emitted code integrity
    return blk.code_bytes > 0 && (blk.end_pc == ref.pc || ref.pc == initial_state.pr);
}

} // namespace cave

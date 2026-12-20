#include "cpp_emitter.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace cave::recomp {

namespace {

std::string hex32(u32 v) {
    std::ostringstream oss;
    oss << "0x" << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << v << "u";
    return oss.str();
}

std::string hex_id(u32 v) {
    std::ostringstream oss;
    oss << std::hex << std::nouppercase << std::setw(8) << std::setfill('0') << v;
    return oss.str();
}

// Emits a single non-branch SH-3 instruction into `os`, returning static cycle count (0 if fallback)
u32 emit_insn_body(std::ostream& os, u32 pc, u16 op, bool& supported) {
    supported = true;
    const u32 n = (op >> 8) & 0xFu;
    const u32 m = (op >> 4) & 0xFu;
    const u32 d4 = op & 0xFu;
    const u32 d8 = op & 0xFFu;
    const u8 hi = static_cast<u8>(op >> 12);

    os << "    pen += cave::aot_ifetch_pen(cpu, " << hex32(pc) << ");\n";
    os << "    (void)cave::aot_read16(cpu, " << hex32(pc) << ", pen);\n";

    switch (hi) {
        case 0x0:
            if (op == 0x0009) { return 1; }
            if ((op & 0xF0FFu) == 0x0029u) { os << "    cpu.r[" << n << "] = cpu.sr & cave::Sh3State::kSrT;\n"; return 1; }
            if ((op & 0xF00Fu) == 0x0004u) { os << "    cave::aot_write8_io(cpu, cpu.r[0] + cpu.r[" << n << "], static_cast<cave::u8>(cpu.r[" << m << "]), pen);\n"; return 1; }
            if ((op & 0xF00Fu) == 0x0005u) { os << "    cave::aot_write16_io(cpu, cpu.r[0] + cpu.r[" << n << "], static_cast<cave::u16>(cpu.r[" << m << "]), pen);\n"; return 1; }
            if ((op & 0xF00Fu) == 0x0006u) { os << "    cave::aot_write32_io(cpu, cpu.r[0] + cpu.r[" << n << "], cpu.r[" << m << "], pen);\n"; return 1; }
            if ((op & 0xF00Fu) == 0x000Cu) { os << "    cpu.r[" << n << "] = static_cast<cave::u32>(cave::aot_sext8(cave::aot_read8(cpu, cpu.r[0] + cpu.r[" << m << "], pen)));\n"; return 1; }
            if ((op & 0xF00Fu) == 0x000Du) { os << "    cpu.r[" << n << "] = static_cast<cave::u32>(static_cast<cave::s16>(cave::aot_read16(cpu, cpu.r[0] + cpu.r[" << m << "], pen)));\n"; return 1; }
            if ((op & 0xF00Fu) == 0x000Eu) { os << "    cpu.r[" << n << "] = cave::aot_read32(cpu, cpu.r[0] + cpu.r[" << m << "], pen);\n"; return 1; }
            if ((op & 0xF0FFu) == 0x002Au) { os << "    cpu.r[" << n << "] = cpu.pr;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x000Au) { os << "    cpu.r[" << n << "] = cpu.mach;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x001Au) { os << "    cpu.r[" << n << "] = cpu.macl;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x0002u) { os << "    cpu.r[" << n << "] = cpu.sr;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x0012u) { os << "    cpu.r[" << n << "] = cpu.gbr;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x0022u) { os << "    cpu.r[" << n << "] = cpu.vbr;\n"; return 1; }
            if ((op & 0xF00Fu) == 0x0007u) { os << "    cpu.macl = cpu.r[" << n << "] * cpu.r[" << m << "];\n"; return 3; }
            if (op == 0x0008) { os << "    cpu.sr &= ~cave::Sh3State::kSrT;\n"; return 1; }
            if (op == 0x0018) { os << "    cpu.sr |= cave::Sh3State::kSrT;\n"; return 1; }
            if (op == 0x0028) { os << "    cpu.mach = 0; cpu.macl = 0;\n"; return 1; }
            if (op == 0x0019) { os << "    cpu.sr &= ~(cave::Sh3State::kSrM | cave::Sh3State::kSrQ | cave::Sh3State::kSrT);\n"; return 1; }
            break;

        case 0x1:
            os << "    cave::aot_write32_io(cpu, cpu.r[" << n << "] + " << (d4 * 4u) << "u, cpu.r[" << m << "], pen);\n";
            return 1;

        case 0x2:
            switch (op & 0xFu) {
                case 0x0: os << "    cave::aot_write8_io(cpu, cpu.r[" << n << "], static_cast<cave::u8>(cpu.r[" << m << "]), pen);\n"; return 1;
                case 0x1: os << "    cave::aot_write16_io(cpu, cpu.r[" << n << "], static_cast<cave::u16>(cpu.r[" << m << "]), pen);\n"; return 1;
                case 0x2: os << "    cave::aot_write32_io(cpu, cpu.r[" << n << "], cpu.r[" << m << "], pen);\n"; return 1;
                case 0x4: os << "    cpu.r[" << n << "] -= 1u; cave::aot_write8_io(cpu, cpu.r[" << n << "], static_cast<cave::u8>(cpu.r[" << m << "]), pen);\n"; return 1;
                case 0x5: os << "    cpu.r[" << n << "] -= 2u; cave::aot_write16_io(cpu, cpu.r[" << n << "], static_cast<cave::u16>(cpu.r[" << m << "]), pen);\n"; return 1;
                case 0x6: os << "    cpu.r[" << n << "] -= 4u; cave::aot_write32_io(cpu, cpu.r[" << n << "], cpu.r[" << m << "], pen);\n"; return 1;
                case 0x8: os << "    cave::aot_set_t(cpu, (cpu.r[" << n << "] & cpu.r[" << m << "]) == 0);\n"; return 1;
                case 0x9: os << "    cpu.r[" << n << "] &= cpu.r[" << m << "];\n"; return 1;
                case 0xA: os << "    cpu.r[" << n << "] ^= cpu.r[" << m << "];\n"; return 1;
                case 0xB: os << "    cpu.r[" << n << "] |= cpu.r[" << m << "];\n"; return 1;
                case 0xD: os << "    cpu.r[" << n << "] = ((cpu.r[" << m << "] & 0xFFFFu) << 16) | (cpu.r[" << n << "] >> 16);\n"; return 1;
            }
            break;

        case 0x3:
            switch (op & 0xFu) {
                case 0x0: os << "    cave::aot_set_t(cpu, cpu.r[" << n << "] == cpu.r[" << m << "]);\n"; return 1;
                case 0x2: os << "    cave::aot_set_t(cpu, cpu.r[" << n << "] >= cpu.r[" << m << "]);\n"; return 1;
                case 0x3: os << "    cave::aot_set_t(cpu, static_cast<cave::s32>(cpu.r[" << n << "]) >= static_cast<cave::s32>(cpu.r[" << m << "]));\n"; return 1;
                case 0x6: os << "    cave::aot_set_t(cpu, cpu.r[" << n << "] > cpu.r[" << m << "]);\n"; return 1;
                case 0x7: os << "    cave::aot_set_t(cpu, static_cast<cave::s32>(cpu.r[" << n << "]) > static_cast<cave::s32>(cpu.r[" << m << "]));\n"; return 1;
                case 0x8: os << "    cpu.r[" << n << "] -= cpu.r[" << m << "];\n"; return 1;
                case 0xC: os << "    cpu.r[" << n << "] += cpu.r[" << m << "];\n"; return 1;
                case 0x5: os << "    { const cave::u64 res = static_cast<cave::u64>(cpu.r[" << n << "]) * static_cast<cave::u64>(cpu.r[" << m << "]); cpu.mach = static_cast<cave::u32>(res >> 32); cpu.macl = static_cast<cave::u32>(res & 0xFFFFFFFFu); }\n"; return 3;
                case 0xD: os << "    { const cave::s64 res = static_cast<cave::s64>(static_cast<cave::s32>(cpu.r[" << n << "])) * static_cast<cave::s64>(static_cast<cave::s32>(cpu.r[" << m << "])); cpu.mach = static_cast<cave::u32>(res >> 32); cpu.macl = static_cast<cave::u32>(res & 0xFFFFFFFFu); }\n"; return 3;
            }
            break;

        case 0x4:
            if ((op & 0xF0FFu) == 0x4022u) { os << "    cpu.r[" << n << "] -= 4u; cave::aot_write32_io(cpu, cpu.r[" << n << "], cpu.pr, pen);\n"; return 1; }
            if ((op & 0xF0FFu) == 0x4026u) { os << "    cpu.pr = cave::aot_read32(cpu, cpu.r[" << n << "], pen); cpu.r[" << n << "] += 4u;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x4000u) { os << "    cave::aot_set_t(cpu, (cpu.r[" << n << "] & 0x80000000u) != 0); cpu.r[" << n << "] <<= 1;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x4001u) { os << "    cave::aot_set_t(cpu, (cpu.r[" << n << "] & 1u) != 0); cpu.r[" << n << "] >>= 1;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x4008u) { os << "    cpu.r[" << n << "] <<= 2;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x4009u) { os << "    cpu.r[" << n << "] >>= 2;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x4018u) { os << "    cpu.r[" << n << "] <<= 8;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x4019u) { os << "    cpu.r[" << n << "] >>= 8;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x4028u) { os << "    cpu.r[" << n << "] <<= 16;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x4029u) { os << "    cpu.r[" << n << "] >>= 16;\n"; return 1; }
            if ((op & 0xF0FFu) == 0x4010u) { os << "    cpu.r[" << n << "]--; cave::aot_set_t(cpu, cpu.r[" << n << "] == 0);\n"; return 1; }
            if ((op & 0xF0FFu) == 0x400Eu) { os << "    cave::sh3_set_sr(cpu, cpu.r[" << n << "]);\n"; return 1; }
            if ((op & 0xF0FFu) == 0x401Eu) { os << "    cpu.gbr = cpu.r[" << n << "];\n"; return 1; }
            if ((op & 0xF0FFu) == 0x402Eu) { os << "    cpu.vbr = cpu.r[" << n << "];\n"; return 1; }
            if ((op & 0xF0FFu) == 0x400Au) { os << "    cpu.mach = cpu.r[" << n << "];\n"; return 1; }
            if ((op & 0xF0FFu) == 0x401Au) { os << "    cpu.macl = cpu.r[" << n << "];\n"; return 1; }
            if ((op & 0xF0FFu) == 0x402Au) { os << "    cpu.pr = cpu.r[" << n << "];\n"; return 1; }
            break;

        case 0x5:
            os << "    cpu.r[" << n << "] = cave::aot_read32(cpu, cpu.r[" << m << "] + " << (d4 * 4u) << "u, pen);\n";
            return 1;

        case 0x6:
            switch (op & 0xFu) {
                case 0x0: os << "    cpu.r[" << n << "] = static_cast<cave::u32>(cave::aot_sext8(cave::aot_read8(cpu, cpu.r[" << m << "], pen)));\n"; return 1;
                case 0x1: os << "    cpu.r[" << n << "] = static_cast<cave::u32>(static_cast<cave::s16>(cave::aot_read16(cpu, cpu.r[" << m << "], pen)));\n"; return 1;
                case 0x2: os << "    cpu.r[" << n << "] = cave::aot_read32(cpu, cpu.r[" << m << "], pen);\n"; return 1;
                case 0x3: os << "    cpu.r[" << n << "] = cpu.r[" << m << "];\n"; return 1;
                case 0x4: os << "    cpu.r[" << n << "] = static_cast<cave::u32>(cave::aot_sext8(cave::aot_read8(cpu, cpu.r[" << m << "], pen))); cpu.r[" << m << "] += 1u;\n"; return 1;
                case 0x5: os << "    cpu.r[" << n << "] = static_cast<cave::u32>(static_cast<cave::s16>(cave::aot_read16(cpu, cpu.r[" << m << "], pen))); cpu.r[" << m << "] += 2u;\n"; return 1;
                case 0x6: os << "    cpu.r[" << n << "] = cave::aot_read32(cpu, cpu.r[" << m << "], pen); cpu.r[" << m << "] += 4u;\n"; return 1;
                case 0x7: os << "    cpu.r[" << n << "] = ~cpu.r[" << m << "];\n"; return 1;
                case 0x8: os << "    cpu.r[" << n << "] = (cpu.r[" << m << "] & 0xFFFF0000u) | ((cpu.r[" << m << "] & 0xFFu) << 8) | ((cpu.r[" << m << "] >> 8) & 0xFFu);\n"; return 1;
                case 0x9: os << "    cpu.r[" << n << "] = (cpu.r[" << m << "] >> 16) | (cpu.r[" << m << "] << 16);\n"; return 1;
                case 0xB: os << "    cpu.r[" << n << "] = static_cast<cave::u32>(-static_cast<cave::s32>(cpu.r[" << m << "]));\n"; return 1;
                case 0xC: os << "    cpu.r[" << n << "] = cpu.r[" << m << "] & 0xFFu;\n"; return 1;
                case 0xD: os << "    cpu.r[" << n << "] = cpu.r[" << m << "] & 0xFFFFu;\n"; return 1;
                case 0xE: os << "    cpu.r[" << n << "] = static_cast<cave::u32>(cave::aot_sext8(cpu.r[" << m << "]));\n"; return 1;
                case 0xF: os << "    cpu.r[" << n << "] = static_cast<cave::u32>(static_cast<cave::s16>(cpu.r[" << m << "]));\n"; return 1;
            }
            break;

        case 0x7:
            os << "    cpu.r[" << n << "] += static_cast<cave::u32>(" << static_cast<s32>(static_cast<s8>(d8)) << ");\n";
            return 1;

        case 0x8: {
            const u32 sub = (op >> 8) & 0xFu;
            if (sub == 0x0) { os << "    cave::aot_write8_io(cpu, cpu.r[" << m << "] + " << d4 << "u, static_cast<cave::u8>(cpu.r[0]), pen);\n"; return 1; }
            if (sub == 0x1) { os << "    cave::aot_write16_io(cpu, cpu.r[" << m << "] + " << (d4 * 2u) << "u, static_cast<cave::u16>(cpu.r[0]), pen);\n"; return 1; }
            if (sub == 0x4) { os << "    cpu.r[0] = static_cast<cave::u32>(cave::aot_sext8(cave::aot_read8(cpu, cpu.r[" << m << "] + " << d4 << "u, pen)));\n"; return 1; }
            if (sub == 0x5) { os << "    cpu.r[0] = static_cast<cave::u32>(static_cast<cave::s16>(cave::aot_read16(cpu, cpu.r[" << m << "] + " << (d4 * 2u) << "u, pen)));\n"; return 1; }
            if (sub == 0x8) { os << "    cave::aot_set_t(cpu, cpu.r[0] == static_cast<cave::u32>(" << static_cast<s32>(static_cast<s8>(d8)) << "));\n"; return 1; }
            break;
        }

        case 0x9:
            os << "    cpu.r[" << n << "] = static_cast<cave::u32>(static_cast<cave::s16>(cave::aot_read16(cpu, " << hex32(pc + 4u + d8 * 2u) << ", pen)));\n";
            return 1;

        case 0xC:
            if ((op & 0xFF00u) == 0xC000u) { os << "    cave::aot_write8_io(cpu, cpu.gbr + " << d8 << "u, static_cast<cave::u8>(cpu.r[0]), pen);\n"; return 1; }
            if ((op & 0xFF00u) == 0xC100u) { os << "    cave::aot_write16_io(cpu, cpu.gbr + " << (d8 * 2u) << "u, static_cast<cave::u16>(cpu.r[0]), pen);\n"; return 1; }
            if ((op & 0xFF00u) == 0xC200u) { os << "    cave::aot_write32_io(cpu, cpu.gbr + " << (d8 * 4u) << "u, cpu.r[0], pen);\n"; return 1; }
            if ((op & 0xFF00u) == 0xC400u) { os << "    cpu.r[0] = static_cast<cave::u32>(cave::aot_sext8(cave::aot_read8(cpu, cpu.gbr + " << d8 << "u, pen)));\n"; return 1; }
            if ((op & 0xFF00u) == 0xC500u) { os << "    cpu.r[0] = static_cast<cave::u32>(static_cast<cave::s16>(cave::aot_read16(cpu, cpu.gbr + " << (d8 * 2u) << "u, pen)));\n"; return 1; }
            if ((op & 0xFF00u) == 0xC600u) { os << "    cpu.r[0] = cave::aot_read32(cpu, cpu.gbr + " << (d8 * 4u) << "u, pen);\n"; return 1; }
            if ((op & 0xFF00u) == 0xC700u) { os << "    cpu.r[0] = " << hex32((pc & ~3u) + 4u + d8 * 4u) << ";\n"; return 1; }
            if ((op & 0xFF00u) == 0xC800u) { os << "    cave::aot_set_t(cpu, (cpu.r[0] & " << d8 << "u) == 0);\n"; return 1; }
            if ((op & 0xFF00u) == 0xC900u) { os << "    cpu.r[0] &= " << d8 << "u;\n"; return 1; }
            if ((op & 0xFF00u) == 0xCA00u) { os << "    cpu.r[0] ^= " << d8 << "u;\n"; return 1; }
            if ((op & 0xFF00u) == 0xCB00u) { os << "    cpu.r[0] |= " << d8 << "u;\n"; return 1; }
            break;

        case 0xD:
            os << "    cpu.r[" << n << "] = cave::aot_read32(cpu, " << hex32((pc & ~3u) + 4u + d8 * 4u) << ", pen);\n";
            return 1;

        case 0xE:
            os << "    cpu.r[" << n << "] = static_cast<cave::u32>(" << static_cast<s32>(static_cast<s8>(d8)) << ");\n";
            return 1;

        default:
            break;
    }

    supported = false;
    return 0;
}

} // namespace

bool CppEmitter::emit(const CfgProgram& prog, const std::string& out_dir, const std::string& game_id) const {
    std::filesystem::create_directories(out_dir);

    const std::string hpp_path = out_dir + "/" + game_id + "_aot.hpp";
    const std::string cpp_path = out_dir + "/" + game_id + "_aot.cpp";

    {
        std::ofstream hpp(hpp_path);
        if (!hpp) return false;
        hpp << "#pragma once\n"
            << "#include \"core/cpu/sh3/sh3_aot_runtime.hpp\"\n\n"
            << "namespace cave::aot {\n"
            << "const cave::Sh3AotTable& get_" << game_id << "_aot_table();\n"
            << "} // namespace cave::aot\n";
    }

    std::ofstream cpp(cpp_path);
    if (!cpp) return false;

    cpp << "// Auto-generated by tools/sh3_recomp from local user ROM (zero proprietary assets)\n"
        << "#include \"" << game_id << "_aot.hpp\"\n\n"
        << "namespace cave::aot {\n\n";

    for (const auto& [start_pc, bb] : prog.blocks) {
        cpp << "static void aot_blk_" << hex_id(start_pc) << "(cave::Sh3State& cpu) {\n";
        cpp << "    cave::u32 pen = 0;\n";
        u32 static_cycles = 0;

        const std::size_t n_insns = bb.insns.size();
        const std::size_t body_count = bb.ends_with_branch ? (bb.has_delay_slot ? n_insns - 2 : n_insns - 1) : n_insns;

        bool fell_back = false;
        for (std::size_t i = 0; i < body_count; ++i) {
            const auto& insn = bb.insns[i];
            std::ostringstream stmt;
            bool ok = false;
            const u32 c = emit_insn_body(stmt, insn.pc, insn.op, ok);
            if (!ok) {
                if (static_cycles > 0) {
                    cpp << "    cpu.cycles_remaining -= (" << static_cycles << "u + pen);\n";
                    cpp << "    cpu.total_cycles += (" << static_cycles << "u + pen);\n";
                }
                cpp << "    cpu.pc = " << hex32(insn.pc) << ";\n";
                cpp << "    cave::sh3_step(cpu);\n";
                cpp << "    return;\n";
                fell_back = true;
                break;
            }
            cpp << stmt.str();
            static_cycles += c;
        }

        if (!fell_back) {
            if (!bb.ends_with_branch) {
                cpp << "    cpu.pc = " << hex32(bb.end_pc) << ";\n";
                cpp << "    cpu.cycles_remaining -= (" << static_cycles << "u + pen);\n";
                cpp << "    cpu.total_cycles += (" << static_cycles << "u + pen);\n";
            } else {
                const auto& br = bb.has_delay_slot ? bb.insns[n_insns - 2] : bb.insns[n_insns - 1];
                const u16 bop = br.op;
                const u32 bn = (bop >> 8) & 0xFu;
                const u8 bhi = static_cast<u8>(bop >> 12);
                const u32 bsub = (bop >> 8) & 0xFu;

                cpp << "    pen += cave::aot_ifetch_pen(cpu, " << hex32(br.pc) << ");\n";
                cpp << "    (void)cave::aot_read16(cpu, " << hex32(br.pc) << ", pen);\n";

                auto emit_delay_slot = [&](const BasicBlock& blk) {
                    const auto& ds = blk.insns[n_insns - 1];
                    std::ostringstream dstmt;
                    bool dok = false;
                    const u32 dc = emit_insn_body(dstmt, ds.pc, ds.op, dok);
                    if (dok) {
                        cpp << dstmt.str();
                        static_cycles += dc;
                    } else {
                        cpp << "    cave::sh3_step(cpu);\n";
                    }
                };

                if (bop == 0x000Bu) { // RTS
                    cpp << "    const cave::u32 target = cpu.pr;\n";
                    emit_delay_slot(bb);
                    cpp << "    cpu.pc = target;\n";
                    static_cycles += 2;
                } else if (bop == 0x002Bu) { // RTE
                    cpp << "    const cave::u32 target = cpu.spc;\n";
                    cpp << "    const cave::u32 new_sr = cpu.ssr;\n";
                    emit_delay_slot(bb);
                    cpp << "    cave::sh3_set_sr(cpu, new_sr);\n";
                    cpp << "    cpu.pc = target;\n";
                    static_cycles += 4;
                } else if ((bop & 0xF0FFu) == 0x400Bu) { // JSR @Rn
                    cpp << "    const cave::u32 target = cpu.r[" << bn << "];\n";
                    cpp << "    cpu.pr = " << hex32(br.pc + 4u) << ";\n";
                    emit_delay_slot(bb);
                    cpp << "    cpu.pc = target;\n";
                    static_cycles += 2;
                } else if ((bop & 0xF0FFu) == 0x402Bu) { // JMP @Rn
                    cpp << "    const cave::u32 target = cpu.r[" << bn << "];\n";
                    emit_delay_slot(bb);
                    cpp << "    cpu.pc = target;\n";
                    static_cycles += 2;
                } else if ((bop & 0xF0FFu) == 0x0003u) { // BSRF Rn
                    cpp << "    const cave::u32 target = " << hex32(br.pc + 4u) << " + cpu.r[" << bn << "];\n";
                    cpp << "    cpu.pr = " << hex32(br.pc + 4u) << ";\n";
                    emit_delay_slot(bb);
                    cpp << "    cpu.pc = target;\n";
                    static_cycles += 2;
                } else if ((bop & 0xF0FFu) == 0x0023u) { // BRAF Rn
                    cpp << "    const cave::u32 target = " << hex32(br.pc + 4u) << " + cpu.r[" << bn << "];\n";
                    emit_delay_slot(bb);
                    cpp << "    cpu.pc = target;\n";
                    static_cycles += 2;
                } else if (bhi == 0xAu) { // BRA
                    emit_delay_slot(bb);
                    cpp << "    cpu.pc = " << hex32(bb.branch_target_pc) << ";\n";
                    static_cycles += 2;
                } else if (bhi == 0xBu) { // BSR
                    cpp << "    cpu.pr = " << hex32(br.pc + 4u) << ";\n";
                    emit_delay_slot(bb);
                    cpp << "    cpu.pc = " << hex32(bb.branch_target_pc) << ";\n";
                    static_cycles += 2;
                } else if (bhi == 0x8u && (bsub == 0x9u || bsub == 0xBu)) { // BT / BF
                    const char* cond = (bsub == 0x9u) ? "(cpu.sr & cave::Sh3State::kSrT)" : "!(cpu.sr & cave::Sh3State::kSrT)";
                    cpp << "    if (" << cond << ") {\n"
                        << "        cpu.pc = " << hex32(bb.branch_target_pc) << ";\n"
                        << "        cpu.cycles_remaining -= (" << (static_cycles + 3u) << "u + pen);\n"
                        << "        cpu.total_cycles += (" << (static_cycles + 3u) << "u + pen);\n"
                        << "    } else {\n"
                        << "        cpu.pc = " << hex32(bb.fallthrough_pc) << ";\n"
                        << "        cpu.cycles_remaining -= (" << (static_cycles + 1u) << "u + pen);\n"
                        << "        cpu.total_cycles += (" << (static_cycles + 1u) << "u + pen);\n"
                        << "    }\n"
                        << "    return;\n";
                } else if (bhi == 0x8u && (bsub == 0xDu || bsub == 0xFu)) { // BT/S / BF/S
                    const char* cond = (bsub == 0xDu) ? "(cpu.sr & cave::Sh3State::kSrT)" : "!(cpu.sr & cave::Sh3State::kSrT)";
                    cpp << "    if (" << cond << ") {\n";
                    const auto& ds = bb.insns[n_insns - 1];
                    std::ostringstream dstmt;
                    bool dok = false;
                    const u32 dc = emit_insn_body(dstmt, ds.pc, ds.op, dok);
                    if (dok) {
                        cpp << dstmt.str();
                    } else {
                        cpp << "        cave::sh3_step(cpu);\n";
                    }
                    cpp << "        cpu.pc = " << hex32(bb.branch_target_pc) << ";\n"
                        << "        cpu.cycles_remaining -= (" << (static_cycles + 2u + dc) << "u + pen);\n"
                        << "        cpu.total_cycles += (" << (static_cycles + 2u + dc) << "u + pen);\n"
                        << "    } else {\n"
                        << "        cpu.pc = " << hex32(br.pc + 2u) << ";\n"
                        << "        cpu.cycles_remaining -= (" << (static_cycles + 1u) << "u + pen);\n"
                        << "        cpu.total_cycles += (" << (static_cycles + 1u) << "u + pen);\n"
                        << "    }\n"
                        << "    return;\n";
                } else {
                    cpp << "    cpu.pc = " << hex32(br.pc) << ";\n";
                    cpp << "    cave::sh3_step(cpu);\n";
                    cpp << "    return;\n";
                }

                cpp << "    cpu.cycles_remaining -= (" << static_cycles << "u + pen);\n";
                cpp << "    cpu.total_cycles += (" << static_cycles << "u + pen);\n";
            }
        }
        cpp << "}\n\n";
    }

    cpp << "static const cave::Sh3AotEntry kAotEntries[] = {\n";
    for (const auto& [start_pc, _] : prog.blocks) {
        cpp << "    { " << hex32(start_pc) << ", &aot_blk_" << hex_id(start_pc) << " },\n";
    }
    cpp << "};\n\n"
        << "static const cave::Sh3AotTable kAotTable = {\n"
        << "    kAotEntries,\n"
        << "    sizeof(kAotEntries) / sizeof(kAotEntries[0])\n"
        << "};\n\n"
        << "const cave::Sh3AotTable& get_" << game_id << "_aot_table() {\n"
        << "    return kAotTable;\n"
        << "}\n\n"
        << "} // namespace cave::aot\n";

    return true;
}

} // namespace cave::recomp

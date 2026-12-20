#include "cfg_analyzer.hpp"
#include <queue>

namespace cave::recomp {

namespace {

inline s32 sext8(u32 v) { return static_cast<s32>(static_cast<s8>(v & 0xFFu)); }
inline s32 sext12(u32 v) {
    v &= 0xFFFu;
    return (v & 0x800u) ? static_cast<s32>(v | 0xFFFFF000u) : static_cast<s32>(v);
}

bool read_rom16(const std::vector<u8>& rom, u32 base_addr, u32 vaddr, u16& out) {
    const u32 phys = vaddr & 0x1FFFFFFFu;
    const u32 base_phys = base_addr & 0x1FFFFFFFu;
    if (phys < base_phys) return false;
    const u32 ofs = phys - base_phys;
    if (static_cast<std::size_t>(ofs) + 1 >= rom.size()) return false;
    out = static_cast<u16>((rom[ofs] << 8) | rom[ofs + 1]);
    return true;
}

} // namespace

CfgProgram CfgAnalyzer::analyze(const std::vector<u8>& rom, u32 base_addr, u32 entry_pc) const {
    CfgProgram prog;
    prog.base_addr = base_addr;
    prog.entry_pc = entry_pc;

    std::set<u32> leaders;
    std::queue<u32> work;
    std::set<u32> visited_starts;

    auto enqueue = [&](u32 pc) {
        if ((pc & 1u) != 0) return;
        leaders.insert(pc);
        if (visited_starts.insert(pc).second) {
            work.push(pc);
        }
    };

    enqueue(entry_pc);

    // First pass: discover all block leaders and constant pools
    while (!work.empty()) {
        u32 pc = work.front();
        work.pop();

        for (u32 steps = 0; steps < 4096; ++steps) {
            u16 op = 0;
            if (!read_rom16(rom, base_addr, pc, op)) break;

            const u8 hi = static_cast<u8>(op >> 12);
            const u32 d8 = op & 0xFFu;

            if (hi == 0x9) { // MOV.W @(disp, PC), Rn
                prog.const_pool_addrs.insert(pc + 4u + d8 * 2u);
            } else if (hi == 0xD) { // MOV.L @(disp, PC), Rn
                prog.const_pool_addrs.insert((pc & ~3u) + 4u + d8 * 4u);
            }

            if (op == 0x000B || op == 0x002B) { // RTS / RTE
                break;
            }
            if ((op & 0xF0FFu) == 0x400Bu || (op & 0xF0FFu) == 0x402Bu ||
                (op & 0xF0FFu) == 0x0003u || (op & 0xF0FFu) == 0x0023u) { // JSR / JMP / BSRF / BRAF
                if ((op & 0xF0FFu) == 0x400Bu || (op & 0xF0FFu) == 0x0003u) {
                    enqueue(pc + 4u); // Return address after delay slot
                }
                break;
            }
            if (hi == 0xA) { // BRA
                const u32 target = pc + 4u + static_cast<u32>(sext12(op) * 2);
                enqueue(target);
                break;
            }
            if (hi == 0xB) { // BSR
                const u32 target = pc + 4u + static_cast<u32>(sext12(op) * 2);
                enqueue(target);
                enqueue(pc + 4u);
                break;
            }
            if (hi == 0x8) {
                const u32 sub = (op >> 8) & 0xFu;
                if (sub == 0x9 || sub == 0xB) { // BT / BF
                    const u32 target = pc + 4u + static_cast<u32>(sext8(d8) * 2);
                    enqueue(target);
                    enqueue(pc + 2u);
                    break;
                }
                if (sub == 0xD || sub == 0xF) { // BT/S / BF/S
                    const u32 target = pc + 4u + static_cast<u32>(sext8(d8) * 2);
                    enqueue(target);
                    enqueue(pc + 4u);
                    break;
                }
            }
            if ((op & 0xFF00u) == 0xC300u) { // TRAPA
                enqueue(pc + 2u);
                break;
            }
            pc += 2u;
        }
    }

    // Second pass: build non-overlapping basic blocks at every leader
    for (u32 start : leaders) {
        u16 test_op = 0;
        if (!read_rom16(rom, base_addr, start, test_op)) continue;

        BasicBlock bb;
        bb.start_pc = start;
        u32 pc = start;

        for (u32 steps = 0; steps < 512; ++steps) {
            if (steps > 0 && leaders.count(pc) > 0) {
                bb.fallthrough_pc = pc;
                break;
            }
            u16 op = 0;
            if (!read_rom16(rom, base_addr, pc, op)) break;

            bb.insns.push_back({ pc, op });
            const u8 hi = static_cast<u8>(op >> 12);
            const u32 d8 = op & 0xFFu;

            auto push_delay_slot = [&](u32 slot_pc) {
                u16 slot_op = 0;
                if (read_rom16(rom, base_addr, slot_pc, slot_op)) {
                    bb.insns.push_back({ slot_pc, slot_op });
                    bb.has_delay_slot = true;
                }
            };

            if (op == 0x000B || op == 0x002B ||
                (op & 0xF0FFu) == 0x400Bu || (op & 0xF0FFu) == 0x402Bu ||
                (op & 0xF0FFu) == 0x0003u || (op & 0xF0FFu) == 0x0023u) {
                bb.ends_with_branch = true;
                push_delay_slot(pc + 2u);
                pc += 4u;
                break;
            }
            if (hi == 0xA || hi == 0xB) { // BRA / BSR
                bb.ends_with_branch = true;
                bb.branch_target_pc = pc + 4u + static_cast<u32>(sext12(op) * 2);
                bb.fallthrough_pc = pc + 4u;
                push_delay_slot(pc + 2u);
                pc += 4u;
                break;
            }
            if (hi == 0x8) {
                const u32 sub = (op >> 8) & 0xFu;
                if (sub == 0x9 || sub == 0xB) { // BT / BF
                    bb.ends_with_branch = true;
                    bb.branch_target_pc = pc + 4u + static_cast<u32>(sext8(d8) * 2);
                    bb.fallthrough_pc = pc + 2u;
                    pc += 2u;
                    break;
                }
                if (sub == 0xD || sub == 0xF) { // BT/S / BF/S
                    bb.ends_with_branch = true;
                    bb.branch_target_pc = pc + 4u + static_cast<u32>(sext8(d8) * 2);
                    bb.fallthrough_pc = pc + 4u;
                    push_delay_slot(pc + 2u);
                    pc += 4u;
                    break;
                }
            }
            if ((op & 0xFF00u) == 0xC300u) { // TRAPA
                bb.ends_with_branch = true;
                pc += 2u;
                break;
            }
            pc += 2u;
        }
        bb.end_pc = pc;
        if (!bb.insns.empty()) {
            prog.blocks[bb.start_pc] = std::move(bb);
        }
    }

    return prog;
}

} // namespace cave::recomp

#pragma once

#include "../../src/core/common/types.hpp"
#include <map>
#include <set>
#include <vector>

namespace cave::recomp {

struct Sh3Insn {
    u32 pc = 0;
    u16 op = 0;
};

struct BasicBlock {
    u32 start_pc = 0;
    u32 end_pc = 0; // Exclusive
    std::vector<Sh3Insn> insns;
    bool ends_with_branch = false;
    bool has_delay_slot = false;
    u32 fallthrough_pc = 0;
    u32 branch_target_pc = 0;
};

struct CfgProgram {
    u32 base_addr = 0;
    u32 entry_pc = 0;
    std::map<u32, BasicBlock> blocks;
    std::set<u32> const_pool_addrs;
};

class CfgAnalyzer {
public:
    CfgProgram analyze(const std::vector<u8>& rom, u32 base_addr, u32 entry_pc) const;
};

} // namespace cave::recomp

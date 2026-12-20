#pragma once

#include "cfg_analyzer.hpp"
#include <string>

namespace cave::recomp {

class CppEmitter {
public:
    bool emit(const CfgProgram& prog, const std::string& out_dir, const std::string& game_id) const;
};

} // namespace cave::recomp

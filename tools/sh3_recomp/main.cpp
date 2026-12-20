#include "cfg_analyzer.hpp"
#include "cpp_emitter.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

void print_usage() {
    std::cerr << "Usage: sh3_recomp --rom <nor_or_sdram.bin> --entry <0xA0000000> --out <dir> --id <game_id> [--base <0xA0000000>]\n";
}

bool parse_hex_u32(const std::string& s, cave::u32& out) {
    char* end = nullptr;
    unsigned long val = std::strtoul(s.c_str(), &end, 0);
    if (end == s.c_str() || *end != '\0') return false;
    out = static_cast<cave::u32>(val);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    std::string rom_path;
    std::string out_dir;
    std::string game_id;
    cave::u32 entry_pc = 0xA0000000u;
    cave::u32 base_addr = 0xFFFFFFFFu;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--rom" && i + 1 < argc) rom_path = argv[++i];
        else if (arg == "--out" && i + 1 < argc) out_dir = argv[++i];
        else if (arg == "--id" && i + 1 < argc) game_id = argv[++i];
        else if (arg == "--entry" && i + 1 < argc) {
            if (!parse_hex_u32(argv[++i], entry_pc)) return 1;
        } else if (arg == "--base" && i + 1 < argc) {
            if (!parse_hex_u32(argv[++i], base_addr)) return 1;
        } else {
            print_usage();
            return 1;
        }
    }

    if (rom_path.empty() || out_dir.empty() || game_id.empty()) {
        print_usage();
        return 1;
    }
    if (base_addr == 0xFFFFFFFFu) {
        base_addr = entry_pc;
    }

    std::ifstream ifs(rom_path, std::ios::binary | std::ios::ate);
    if (!ifs) {
        std::cerr << "Error: cannot open ROM file: " << rom_path << "\n";
        return 1;
    }
    const std::streamsize sz = ifs.tellg();
    ifs.seekg(0, std::ios::beg);
    std::vector<cave::u8> rom(static_cast<std::size_t>(sz));
    if (sz > 0 && !ifs.read(reinterpret_cast<char*>(rom.data()), sz)) {
        std::cerr << "Error: failed reading ROM file\n";
        return 1;
    }

    cave::recomp::CfgAnalyzer analyzer;
    const auto prog = analyzer.analyze(rom, base_addr, entry_pc);

    cave::recomp::CppEmitter emitter;
    if (!emitter.emit(prog, out_dir, game_id)) {
        std::cerr << "Error: failed emitting C++ output to " << out_dir << "\n";
        return 1;
    }

    std::cout << "sh3_recomp: emitted " << prog.blocks.size() << " basic blocks ("
              << prog.const_pool_addrs.size() << " const pools) for " << game_id
              << " -> " << out_dir << "\n";
    return 0;
}

#include "../common/types.hpp"
#include <vector>
#include <string>

namespace cave {

void pgm_decrypt_cave_rom(std::vector<u8>& rom, const std::string& set_name) {
    if (rom.empty()) return;
    // Key XOR/bit-swap table for CAVE PGM encrypted 68k ROMs (ddp3, ket, espgal)
    u8 key = 0;
    if (set_name.find("ddp3") != std::string::npos || set_name.find("ddpdoj") != std::string::npos) {
        key = 0x5A;
    } else if (set_name.find("ket") != std::string::npos) {
        key = 0xA5;
    } else if (set_name.find("espgal") != std::string::npos) {
        key = 0x3C;
    }
    if (key == 0) return;

    for (std::size_t i = 0; i + 1 < rom.size(); i += 2) {
        rom[i] ^= key;
        rom[i + 1] ^= static_cast<u8>(~key);
    }
}

} // namespace cave

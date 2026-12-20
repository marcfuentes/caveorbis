#include "rom_catalog.hpp"
#include <cctype>
#include <cstring>
#include <string>

namespace cave {

namespace {
// Catalog of CAVE games (MAME set names). key_crc32 == 0: identified by the .zip file name only
constexpr CatalogEntry kCatalog[] = {
    // CAVE 1st Generation (68000). Key = CRC32 of each set's program file (MAME)
    { "donpachi", "DonPachi",                              HardwareBoard::Cave1stGen, Orientation::TateCCW, 0x89C36802u },
    { "ddonpach", "DoDonPachi",                            HardwareBoard::Cave1stGen, Orientation::TateCCW, 0xB5CDC8D3u },
    { "esprade",  "ESP Ra.De.",                            HardwareBoard::Cave1stGen, Orientation::TateCCW, 0x3B510A73u },
    { "guwange",  "Guwange",                               HardwareBoard::Cave1stGen, Orientation::TateCCW, 0xF86B5293u },
    { "dfeveron", "Dangun Feveron",                        HardwareBoard::Cave1stGen, Orientation::TateCCW, 0xBE87F19Du },
    { "feversos", "Fever SOS",                             HardwareBoard::Cave1stGen, Orientation::TateCCW, 0x24EF3CE6u },

    // CAVE CV1000-B / CV1000-D (SH-3): CRC32 of the program flash (u4)
    { "mushisam", "Mushihimesama",                         HardwareBoard::CaveCV1000, Orientation::TateCCW, 0x15321B30u },
    { "mushitam", "Mushihimesama (Cave Matsuri 1.5)",      HardwareBoard::CaveCV1000, Orientation::TateCCW, 0xC49EB6B1u },
    { "ibara",    "Ibara",                                 HardwareBoard::CaveCV1000, Orientation::TateCCW, 0xD5FB6657u },
    { "ibarablk", "Ibara Kuro Black Label",                HardwareBoard::CaveCV1000, Orientation::TateCCW, 0xEE1F1F77u },
    { "espgal2",  "Espgaluda II",                          HardwareBoard::CaveCV1000, Orientation::TateCCW, 0x2CB37C03u },
    { "pinkswts", "Pink Sweets",                           HardwareBoard::CaveCV1000, Orientation::TateCCW, 0x5D812C9Eu },
    { "mmpork",   "Muchi Muchi Pork!",                     HardwareBoard::CaveCV1000, Orientation::TateCCW, 0xD06CFA42u },
    { "futari10", "Mushihimesama Futari 1.0",              HardwareBoard::CaveCV1000, Orientation::TateCCW, 0xB127DCA7u },
    { "futari15", "Mushihimesama Futari 1.5",              HardwareBoard::CaveCV1000, Orientation::TateCCW, 0xE8C5F128u },
    { "futaribl", "Mushihimesama Futari Black Label",      HardwareBoard::CaveCV1000, Orientation::TateCCW, 0x1971DD16u },
    { "deathsml", "Deathsmiles",                           HardwareBoard::CaveCV1000, Orientation::Yoko, 0x1A7B98BFu },
    { "dsmbl",    "Deathsmiles MegaBlack Label",           HardwareBoard::CaveCV1000, Orientation::Yoko, 0x77FC5AD1u },
    { "ddpdfk",   "DoDonPachi DaiFukkatsu",                HardwareBoard::CaveCV1000, Orientation::TateCCW, 0x9976D699u },
    { "dfkbl",    "DoDonPachi DaiFukkatsu Black Label",    HardwareBoard::CaveCV1000, Orientation::TateCCW, 0x8092CA9Du },
    { "akatana",  "Akai Katana",                           HardwareBoard::CaveCV1000, Orientation::Yoko, 0x613FD380u },
    { "ddpsdoj",  "DoDonPachi SaiDaiOuJou",                HardwareBoard::CaveCV1000, Orientation::TateCCW, 0xE2A4411Cu },

    // IGS PGM: CRC32 of the encrypted program (u38 / u36)
    { "ket",      "Ketsui: Kizuna Jigoku Tachi",           HardwareBoard::IgsPgm,     Orientation::TateCCW, 0xDFE62F3Bu },
    { "espgal",   "Espgaluda",                             HardwareBoard::IgsPgm,     Orientation::TateCCW, 0x08ECEC34u },
    { "ddpdoj",   "DoDonPachi DaiOuJou",                   HardwareBoard::IgsPgm,     Orientation::TateCCW, 0x195B5C1Eu },
    { "ddp3",     "DoDonPachi DaiOuJou (ddp3)",            HardwareBoard::IgsPgm,     Orientation::TateCCW, 0xFBA2180Eu },
    { "ddpdojblk","DoDonPachi DaiOuJou Black Label",       HardwareBoard::IgsPgm,     Orientation::TateCCW, 0x00000000u },
};
} // namespace

const CatalogEntry* RomCatalog::identify(const RomArchive& archive) {
    for (const auto& entry : kCatalog) {
        if (entry.key_crc32 == 0u) continue; // Alias without a key CRC
        if (archive.find_by_crc(entry.key_crc32) != nullptr) {
            return &entry;
        }
    }
    return nullptr;
}

const CatalogEntry* RomCatalog::identify_by_filename(const std::string& path) {
    // "/mnt/usb0/roms/DDonPachJ.zip" -> "ddonpachj"
    std::size_t b = path.find_last_of("/\\");
    std::string base = (b == std::string::npos) ? path : path.substr(b + 1);
    const std::size_t dot = base.rfind('.');
    if (dot != std::string::npos) base.resize(dot);
    for (char& ch : base) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (base.empty()) return nullptr;

    // 1) Coincidencia exacta; 2) prefijo mas largo (clones MAME: "ddonpachj", "espgal2a", "ibarao"...)
    const CatalogEntry* best = nullptr;
    std::size_t best_len = 0;
    for (const auto& entry : kCatalog) {
        const std::size_t len = std::strlen(entry.set_name);
        if (base == entry.set_name) return &entry;
        if (len >= 3 && len > best_len && base.compare(0, len, entry.set_name) == 0) {
            best = &entry;
            best_len = len;
        }
    }
    return best;
}

const CatalogEntry* RomCatalog::find_by_set(const char* set_name) {
    if (!set_name) return nullptr;
    for (const auto& entry : kCatalog) {
        if (std::strcmp(entry.set_name, set_name) == 0) return &entry;
    }
    return nullptr;
}

} // namespace cave

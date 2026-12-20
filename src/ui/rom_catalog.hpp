#pragma once
#include "../core/common/types.hpp"
#include "../core/common/rom_loader.hpp"
#include <string>

namespace cave {

struct CatalogEntry {
    const char* set_name;
    const char* title;
    HardwareBoard board;
    Orientation default_orient;
    u32 key_crc32;
};

class RomCatalog {
public:
    static const CatalogEntry* identify(const RomArchive& archive);
    static const CatalogEntry* find_by_set(const char* set_name);
    // Identifies by .zip file name (MAME/FBNeo set), with prefix support for clones
    static const CatalogEntry* identify_by_filename(const std::string& path);
};

} // namespace cave

#pragma once

#include "types.hpp"
#include <string>
#include <vector>
#include <unordered_map>

namespace cave {

struct RomEntry {
    std::string name;
    std::vector<u8> data;
    u32 crc32 = 0;
};

class RomArchive {
public:
    bool load_zip(const std::string& path);
    bool load_directory(const std::string& dir_path);

    const RomEntry* find_by_name(const std::string& name) const;
    const RomEntry* find_by_crc(u32 crc32) const;
    const std::vector<RomEntry>& entries() const { return entries_; }

    // Adds an entry built in memory (tests and tools); its CRC32 is computed
    void add_entry(std::string name, std::vector<u8> data);
    // Moves an entry's data out without copying (large ROMs: a CV1000 NAND is 138 MB). The entry is left empty.
    std::vector<u8> take_data(const RomEntry* entry) const;

    static u32 compute_crc32(const u8* data, std::size_t size);

private:
    std::vector<RomEntry> entries_;
};

} // namespace cave

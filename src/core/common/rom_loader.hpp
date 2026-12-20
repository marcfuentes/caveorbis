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

    static u32 compute_crc32(const u8* data, std::size_t size);

private:
    std::vector<RomEntry> entries_;
};

} // namespace cave

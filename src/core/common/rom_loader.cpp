#include "rom_loader.hpp"
#include "miniz/miniz.h"
#include <cstdio>
#include <filesystem>

namespace cave {

u32 RomArchive::compute_crc32(const u8* data, std::size_t size) {
    return static_cast<u32>(mz_crc32(MZ_CRC32_INIT, data, size));
}

bool RomArchive::load_zip(const std::string& path) {
    entries_.clear();
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0) {
        std::fclose(f);
        return false;
    }
    std::vector<u8> zip_bytes(static_cast<std::size_t>(sz));
    if (std::fread(zip_bytes.data(), 1, zip_bytes.size(), f) != zip_bytes.size()) {
        std::fclose(f);
        return false;
    }
    std::fclose(f);

    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, zip_bytes.data(), zip_bytes.size(), 0)) {
        return false;
    }

    const mz_uint count = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&zip, i, &stat)) continue;
        if (stat.m_is_directory) continue;

        RomEntry entry;
        entry.name = stat.m_filename;
        entry.crc32 = stat.m_crc32;
        entry.data.resize(static_cast<std::size_t>(stat.m_uncomp_size));
        if (mz_zip_reader_extract_to_mem(&zip, i, entry.data.data(), entry.data.size(), 0)) {
            entries_.push_back(std::move(entry));
        }
    }
    mz_zip_reader_end(&zip);
    return !entries_.empty();
}

bool RomArchive::load_directory(const std::string& dir_path) {
    entries_.clear();
    std::error_code ec;
    if (!std::filesystem::exists(dir_path, ec)) return false;

    for (const auto& p : std::filesystem::directory_iterator(dir_path, ec)) {
        if (!p.is_regular_file()) continue;
        FILE* f = std::fopen(p.path().string().c_str(), "rb");
        if (!f) continue;
        std::fseek(f, 0, SEEK_END);
        long sz = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (sz > 0) {
            RomEntry entry;
            entry.name = p.path().filename().string();
            entry.data.resize(static_cast<std::size_t>(sz));
            if (std::fread(entry.data.data(), 1, entry.data.size(), f) == entry.data.size()) {
                entry.crc32 = compute_crc32(entry.data.data(), entry.data.size());
                entries_.push_back(std::move(entry));
            }
        }
        std::fclose(f);
    }
    return !entries_.empty();
}

void RomArchive::add_entry(std::string name, std::vector<u8> data) {
    RomEntry e;
    e.name = std::move(name);
    e.crc32 = compute_crc32(data.data(), data.size());
    e.data = std::move(data);
    entries_.push_back(std::move(e));
}

std::vector<u8> RomArchive::take_data(const RomEntry* entry) const {
    // entries_ is never const-qualified storage; the const API is only a promise to the callers of load_rom()
    return std::move(const_cast<RomEntry*>(entry)->data);
}

const RomEntry* RomArchive::find_by_name(const std::string& name) const {
    for (const auto& e : entries_) {
        if (e.name == name) return &e;
    }
    return nullptr;
}

const RomEntry* RomArchive::find_by_crc(u32 crc32) const {
    for (const auto& e : entries_) {
        if (e.crc32 == crc32) return &e;
    }
    return nullptr;
}

} // namespace cave

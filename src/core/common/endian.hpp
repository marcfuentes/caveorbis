#pragma once

#include "types.hpp"

namespace cave {

inline u16 bswap16(u16 v) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_bswap16(v);
#else
    return static_cast<u16>((v >> 8) | (v << 8));
#endif
}

inline u32 bswap32(u32 v) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_bswap32(v);
#else
    return ((v & 0x000000FFu) << 24) |
           ((v & 0x0000FF00u) << 8)  |
           ((v & 0x00FF0000u) >> 8)  |
           ((v & 0xFF000000u) >> 24);
#endif
}

inline u16 read_be16(const void* ptr) {
    u16 v;
    std::memcpy(&v, ptr, sizeof(v));
    return bswap16(v);
}

inline u32 read_be32(const void* ptr) {
    u32 v;
    std::memcpy(&v, ptr, sizeof(v));
    return bswap32(v);
}

inline void write_be16(void* ptr, u16 v) {
    u16 be = bswap16(v);
    std::memcpy(ptr, &be, sizeof(be));
}

inline void write_be32(void* ptr, u32 v) {
    u32 be = bswap32(v);
    std::memcpy(ptr, &be, sizeof(be));
}

} // namespace cave

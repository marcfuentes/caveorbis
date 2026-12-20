#include "lz4.h"
#include <stdint.h>
#include <string.h>

/* Compact, fast LZ4-compatible block compressor/decompressor */
int LZ4_compressBound(int inputSize) {
    return inputSize + (inputSize / 255) + 16;
}

static void write_len(uint8_t** op, int len) {
    while (len >= 255) {
        *(*op)++ = 255;
        len -= 255;
    }
    *(*op)++ = (uint8_t)len;
}

int LZ4_compress_default(const char* src, char* dst, int srcSize, int dstCapacity) {
    if (srcSize <= 0 || dstCapacity < LZ4_compressBound(srcSize)) return 0;
    const uint8_t* ip = (const uint8_t*)src;
    const uint8_t* iend = ip + srcSize;
    const uint8_t* anchor = ip;
    uint8_t* op = (uint8_t*)dst;

    int hash_table[4096];
    memset(hash_table, -1, sizeof(hash_table));

    while (ip + 12 < iend) {
        uint32_t v;
        memcpy(&v, ip, 4);
        uint32_t h = (v * 2654435761u) >> 20;
        int ref_idx = hash_table[h];
        int cur_idx = (int)(ip - (const uint8_t*)src);
        hash_table[h] = cur_idx;

        if (ref_idx >= 0 && (cur_idx - ref_idx) < 65535 &&
            memcmp(ip, (const uint8_t*)src + ref_idx, 4) == 0) {
            const uint8_t* ref = (const uint8_t*)src + ref_idx;
            int lit_len = (int)(ip - anchor);
            uint8_t* token = op++;
            *token = (uint8_t)((lit_len < 15 ? lit_len : 15) << 4);
            if (lit_len >= 15) write_len(&op, lit_len - 15);
            memcpy(op, anchor, (size_t)lit_len);
            op += lit_len;

            uint16_t offset = (uint16_t)(ip - ref);
            *op++ = (uint8_t)(offset & 0xFF);
            *op++ = (uint8_t)(offset >> 8);

            ip += 4;
            ref += 4;
            int match_len = 0;
            while (ip < iend - 5 && *ip == *ref) {
                ip++;
                ref++;
                match_len++;
            }
            if (match_len >= 15) {
                *token |= 15;
                write_len(&op, match_len - 15);
            } else {
                *token |= (uint8_t)match_len;
            }
            anchor = ip;
        } else {
            ip++;
        }
    }

    int last_lit = (int)(iend - anchor);
    uint8_t* token = op++;
    *token = (uint8_t)((last_lit < 15 ? last_lit : 15) << 4);
    if (last_lit >= 15) write_len(&op, last_lit - 15);
    memcpy(op, anchor, (size_t)last_lit);
    op += last_lit;
    return (int)(op - (uint8_t*)dst);
}

int LZ4_decompress_safe(const char* src, char* dst, int compressedSize, int dstCapacity) {
    const uint8_t* ip = (const uint8_t*)src;
    const uint8_t* iend = ip + compressedSize;
    uint8_t* op = (uint8_t*)dst;
    uint8_t* oend = op + dstCapacity;

    while (ip < iend) {
        uint8_t token = *ip++;
        int lit_len = token >> 4;
        if (lit_len == 15) {
            while (ip < iend) {
                uint8_t s = *ip++;
                lit_len += s;
                if (s != 255) break;
            }
        }
        if (ip + lit_len > iend || op + lit_len > oend) return -1;
        memcpy(op, ip, (size_t)lit_len);
        ip += lit_len;
        op += lit_len;
        if (ip >= iend) break;

        if (ip + 2 > iend) return -1;
        uint16_t offset = (uint16_t)(ip[0] | ((uint16_t)ip[1] << 8));
        ip += 2;
        if (offset == 0 || op - offset < (uint8_t*)dst) return -1;

        int match_len = (token & 0x0F) + 4;
        if ((token & 0x0F) == 15) {
            while (ip < iend) {
                uint8_t s = *ip++;
                match_len += s;
                if (s != 255) break;
            }
        }
        if (op + match_len > oend) return -1;
        uint8_t* match = op - offset;
        for (int i = 0; i < match_len; ++i) {
            op[i] = match[i];
        }
        op += match_len;
    }
    return (int)(op - (uint8_t*)dst);
}

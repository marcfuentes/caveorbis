#include "miniz.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t crc32;
    uint32_t comp_size;
    uint32_t uncomp_size;
    uint32_t local_ofs;
    uint16_t method;
    uint16_t name_len;
    char name[512];
    int is_dir;
} mz_internal_entry;

static uint16_t rd16(const uint8_t* p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

mz_uint32 mz_crc32(mz_uint32 crc, const uint8_t* ptr, size_t buf_len) {
    crc = ~crc;
    for (size_t i = 0; i < buf_len; ++i) {
        crc ^= ptr[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

/* Minimal RFC1951 DEFLATE decompressor (uncompressed, fixed Huffman, dynamic Huffman) */
typedef struct {
    const uint8_t* src;
    size_t src_len;
    size_t src_pos;
    uint32_t bit_buf;
    int bit_cnt;
} bit_reader;

static uint32_t br_bits(bit_reader* r, int n) {
    while (r->bit_cnt < n) {
        uint8_t b = (r->src_pos < r->src_len) ? r->src[r->src_pos++] : 0;
        r->bit_buf |= ((uint32_t)b) << r->bit_cnt;
        r->bit_cnt += 8;
    }
    uint32_t val = r->bit_buf & ((1u << n) - 1u);
    r->bit_buf >>= n;
    r->bit_cnt -= n;
    return val;
}

typedef struct {
    uint16_t counts[16];
    uint16_t symbols[288];
} huff_table;

static void build_huff(huff_table* t, const uint8_t* lengths, int num_syms) {
    uint16_t offs[16];
    memset(t->counts, 0, sizeof(t->counts));
    for (int i = 0; i < num_syms; ++i) t->counts[lengths[i]]++;
    t->counts[0] = 0;
    uint16_t left = 0;
    for (int len = 1; len <= 15; ++len) {
        offs[len] = left;
        left = (uint16_t)(left + t->counts[len]);
    }
    for (int sym = 0; sym < num_syms; ++sym) {
        if (lengths[sym] != 0) {
            t->symbols[offs[lengths[sym]]++] = (uint16_t)sym;
        }
    }
}

static int decode_huff(bit_reader* r, const huff_table* t) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; ++len) {
        code |= (int)br_bits(r, 1);
        int count = t->counts[len];
        if (code - count < first) {
            return t->symbols[index + (code - first)];
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static int inflate_raw(const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_len) {
    static const uint16_t len_base[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
        35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const uint8_t len_extra[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const uint16_t dist_base[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
        257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static const uint8_t dist_extra[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };
    static const uint8_t cl_order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};

    bit_reader r = {src, src_len, 0, 0, 0};
    size_t out_pos = 0;
    int bfinal = 0;

    do {
        bfinal = (int)br_bits(&r, 1);
        int btype = (int)br_bits(&r, 2);
        if (btype == 0) {
            r.bit_buf = 0;
            r.bit_cnt = 0;
            if (r.src_pos + 4 > r.src_len) return 0;
            uint16_t len = rd16(r.src + r.src_pos);
            r.src_pos += 4;
            if (r.src_pos + len > r.src_len || out_pos + len > dst_len) return 0;
            memcpy(dst + out_pos, r.src + r.src_pos, len);
            r.src_pos += len;
            out_pos += len;
        } else if (btype == 1 || btype == 2) {
            huff_table litlen, dist;
            if (btype == 1) {
                uint8_t ll[288], dl[32];
                for (int i = 0; i <= 143; ++i) ll[i] = 8;
                for (int i = 144; i <= 255; ++i) ll[i] = 9;
                for (int i = 256; i <= 279; ++i) ll[i] = 7;
                for (int i = 280; i <= 287; ++i) ll[i] = 8;
                for (int i = 0; i < 32; ++i) dl[i] = 5;
                build_huff(&litlen, ll, 288);
                build_huff(&dist, dl, 32);
            } else {
                int hlit = (int)br_bits(&r, 5) + 257;
                int hdist = (int)br_bits(&r, 5) + 1;
                int hclen = (int)br_bits(&r, 4) + 4;
                uint8_t cl_lens[19];
                memset(cl_lens, 0, sizeof(cl_lens));
                for (int i = 0; i < hclen; ++i) cl_lens[cl_order[i]] = (uint8_t)br_bits(&r, 3);
                huff_table cl_tab;
                build_huff(&cl_tab, cl_lens, 19);

                uint8_t lens[320];
                memset(lens, 0, sizeof(lens));
                int idx = 0;
                while (idx < hlit + hdist) {
                    int sym = decode_huff(&r, &cl_tab);
                    if (sym < 0) return 0;
                    if (sym < 16) {
                        lens[idx++] = (uint8_t)sym;
                    } else {
                        int rep = 0;
                        uint8_t val = 0;
                        if (sym == 16) {
                            val = idx > 0 ? lens[idx - 1] : 0;
                            rep = 3 + (int)br_bits(&r, 2);
                        } else if (sym == 17) {
                            rep = 3 + (int)br_bits(&r, 3);
                        } else {
                            rep = 11 + (int)br_bits(&r, 7);
                        }
                        while (rep-- > 0 && idx < hlit + hdist) lens[idx++] = val;
                    }
                }
                build_huff(&litlen, lens, hlit);
                build_huff(&dist, lens + hlit, hdist);
            }

            for (;;) {
                int sym = decode_huff(&r, &litlen);
                if (sym < 0) return 0;
                if (sym < 256) {
                    if (out_pos >= dst_len) return 0;
                    dst[out_pos++] = (uint8_t)sym;
                } else if (sym == 256) {
                    break;
                } else {
                    int lidx = sym - 257;
                    if (lidx >= 29) return 0;
                    uint32_t length = len_base[lidx] + br_bits(&r, len_extra[lidx]);
                    int dsym = decode_huff(&r, &dist);
                    if (dsym < 0 || dsym >= 30) return 0;
                    uint32_t distance = dist_base[dsym] + br_bits(&r, dist_extra[dsym]);
                    if (distance > out_pos || out_pos + length > dst_len) return 0;
                    for (uint32_t k = 0; k < length; ++k) {
                        dst[out_pos] = dst[out_pos - distance];
                        out_pos++;
                    }
                }
            }
        } else {
            return 0;
        }
    } while (!bfinal);

    return out_pos == dst_len;
}

mz_bool mz_zip_reader_init_mem(mz_zip_archive* pZip, const void* pMem, size_t size, mz_uint flags) {
    (void)flags;
    if (!pZip || !pMem || size < 22) return 0;
    memset(pZip, 0, sizeof(*pZip));
    const uint8_t* data = (const uint8_t*)pMem;

    size_t eocd = size - 22;
    int found = 0;
    size_t min_ofs = (size > 65557) ? (size - 65557) : 0;
    for (size_t i = eocd;; --i) {
        if (rd32(data + i) == 0x06054b50u) {
            eocd = i;
            found = 1;
            break;
        }
        if (i == min_ofs) break;
    }
    if (!found) return 0;

    uint16_t total = rd16(data + eocd + 10);
    uint32_t cd_ofs = rd32(data + eocd + 16);
    if (cd_ofs >= size) return 0;

    mz_internal_entry* entries = (mz_internal_entry*)calloc(total > 0 ? total : 1, sizeof(mz_internal_entry));
    if (!entries) return 0;

    size_t pos = cd_ofs;
    mz_uint parsed = 0;
    for (uint16_t i = 0; i < total && pos + 46 <= size; ++i) {
        if (rd32(data + pos) != 0x02014b50u) break;
        mz_internal_entry* e = &entries[parsed];
        e->method = rd16(data + pos + 10);
        e->crc32 = rd32(data + pos + 16);
        e->comp_size = rd32(data + pos + 20);
        e->uncomp_size = rd32(data + pos + 24);
        e->name_len = rd16(data + pos + 28);
        uint16_t extra_len = rd16(data + pos + 30);
        uint16_t comm_len = rd16(data + pos + 32);
        e->local_ofs = rd32(data + pos + 42);
        size_t copy_len = e->name_len < 511 ? e->name_len : 511;
        if (pos + 46 + e->name_len > size) break;
        memcpy(e->name, data + pos + 46, copy_len);
        e->name[copy_len] = '\0';
        e->is_dir = (copy_len > 0 && e->name[copy_len - 1] == '/') ? 1 : 0;
        pos += 46 + e->name_len + extra_len + comm_len;
        parsed++;
    }

    pZip->m_pMem = data;
    pZip->m_mem_size = size;
    pZip->m_total_files = parsed;
    pZip->m_central_dir_ofs = cd_ofs;
    pZip->m_pEntries = entries;
    return 1;
}

mz_uint mz_zip_reader_get_num_files(mz_zip_archive* pZip) {
    return pZip ? pZip->m_total_files : 0;
}

mz_bool mz_zip_reader_file_stat(mz_zip_archive* pZip, mz_uint file_index, mz_zip_archive_file_stat* pStat) {
    if (!pZip || !pStat || file_index >= pZip->m_total_files) return 0;
    const mz_internal_entry* e = &((const mz_internal_entry*)pZip->m_pEntries)[file_index];
    memset(pStat, 0, sizeof(*pStat));
    pStat->m_file_index = file_index;
    pStat->m_method = e->method;
    pStat->m_crc32 = e->crc32;
    pStat->m_comp_size = e->comp_size;
    pStat->m_uncomp_size = e->uncomp_size;
    pStat->m_local_header_ofs = e->local_ofs;
    pStat->m_is_directory = e->is_dir;
    pStat->m_is_supported = (e->method == 0 || e->method == 8);
    memcpy(pStat->m_filename, e->name, sizeof(pStat->m_filename));
    return 1;
}

mz_bool mz_zip_reader_extract_to_mem(mz_zip_archive* pZip, mz_uint file_index, void* pBuf, size_t buf_size, mz_uint flags) {
    (void)flags;
    if (!pZip || !pBuf || file_index >= pZip->m_total_files) return 0;
    const mz_internal_entry* e = &((const mz_internal_entry*)pZip->m_pEntries)[file_index];
    if (buf_size < e->uncomp_size) return 0;
    if (e->local_ofs + 30 > pZip->m_mem_size) return 0;
    const uint8_t* lh = pZip->m_pMem + e->local_ofs;
    if (rd32(lh) != 0x04034b50u) return 0;
    uint16_t fn_len = rd16(lh + 26);
    uint16_t ex_len = rd16(lh + 28);
    size_t data_ofs = (size_t)e->local_ofs + 30 + fn_len + ex_len;
    if (data_ofs + e->comp_size > pZip->m_mem_size) return 0;
    const uint8_t* src = pZip->m_pMem + data_ofs;

    if (e->method == 0) {
        if (e->comp_size != e->uncomp_size) return 0;
        memcpy(pBuf, src, e->uncomp_size);
        return 1;
    } else if (e->method == 8) {
        return inflate_raw(src, e->comp_size, (uint8_t*)pBuf, e->uncomp_size);
    }
    return 0;
}

mz_bool mz_zip_reader_end(mz_zip_archive* pZip) {
    if (!pZip) return 0;
    free(pZip->m_pEntries);
    pZip->m_pEntries = NULL;
    pZip->m_total_files = 0;
    return 1;
}

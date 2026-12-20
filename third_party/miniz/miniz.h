#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned int mz_uint;
typedef uint16_t mz_uint16;
typedef uint32_t mz_uint32;
typedef uint64_t mz_uint64;
typedef int mz_bool;

#define MZ_CRC32_INIT (0)

typedef struct {
    mz_uint32 m_file_index;
    mz_uint64 m_central_dir_ofs;
    mz_uint16 m_version_made_by;
    mz_uint16 m_version_needed;
    mz_uint16 m_bit_flag;
    mz_uint16 m_method;
    mz_uint32 m_crc32;
    mz_uint64 m_comp_size;
    mz_uint64 m_uncomp_size;
    mz_uint16 m_internal_attr;
    mz_uint32 m_external_attr;
    mz_uint64 m_local_header_ofs;
    mz_uint32 m_comment_size;
    mz_bool m_is_directory;
    mz_bool m_is_encrypted;
    mz_bool m_is_supported;
    char m_filename[512];
} mz_zip_archive_file_stat;

typedef struct {
    const uint8_t* m_pMem;
    size_t m_mem_size;
    mz_uint m_total_files;
    mz_uint64 m_central_dir_ofs;
    void* m_pEntries;
} mz_zip_archive;

mz_uint32 mz_crc32(mz_uint32 crc, const uint8_t* ptr, size_t buf_len);
mz_bool mz_zip_reader_init_mem(mz_zip_archive* pZip, const void* pMem, size_t size, mz_uint flags);
mz_uint mz_zip_reader_get_num_files(mz_zip_archive* pZip);
mz_bool mz_zip_reader_file_stat(mz_zip_archive* pZip, mz_uint file_index, mz_zip_archive_file_stat* pStat);
mz_bool mz_zip_reader_extract_to_mem(mz_zip_archive* pZip, mz_uint file_index, void* pBuf, size_t buf_size, mz_uint flags);
mz_bool mz_zip_reader_end(mz_zip_archive* pZip);

#ifdef __cplusplus
}
#endif

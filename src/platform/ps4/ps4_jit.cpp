#include "../platform_interface.hpp"
#include <sys/mman.h>
#include <unistd.h>
#include <cstring>

#if defined(CAVEORBIS_PLATFORM_PS4)
#include <orbis/libkernel.h>
#endif

namespace cave {

#if defined(CAVEORBIS_PLATFORM_PS4)
namespace {
using FnJitCreateSharedMemory = int (*)(const char*, size_t, int, int*);
using FnJitCreateAlias = int (*)(int, int, int*);
using FnJitMapSharedMemory = int (*)(int, int, void**);

constexpr int kProtR = 0x01;
constexpr int kProtW = 0x02;
constexpr int kProtX = 0x04;
} // namespace
#endif

JitRegion PlatformJIT::allocate(std::size_t size) {
    JitRegion region{};
    if (size == 0) return region;

#if defined(CAVEORBIS_PLATFORM_PS4)
    // Level 1: Dual-mapped W^X via dynamic resolution in libkernel (handle 0x2001)
    constexpr int libk_handle = 0x2001;

    FnJitCreateSharedMemory fn_create = nullptr;
    FnJitCreateAlias fn_alias = nullptr;
    FnJitMapSharedMemory fn_map = nullptr;

    sceKernelDlsym(libk_handle, "sceKernelJitCreateSharedMemory", reinterpret_cast<void**>(&fn_create));
    sceKernelDlsym(libk_handle, "sceKernelJitCreateAliasOfSharedMemory", reinterpret_cast<void**>(&fn_alias));
    sceKernelDlsym(libk_handle, "sceKernelJitMapSharedMemory", reinterpret_cast<void**>(&fn_map));

    if (fn_create && fn_alias && fn_map) {
        int rx_handle = -1;
        int rw_handle = -1;
        if (fn_create("CaveOrbisJIT", size, kProtR | kProtW | kProtX, &rx_handle) == 0 && rx_handle >= 0) {
            if (fn_alias(rx_handle, kProtR | kProtW, &rw_handle) == 0 && rw_handle >= 0) {
                void* rx_addr = nullptr;
                void* rw_addr = nullptr;
                if (fn_map(rx_handle, kProtR | kProtX, &rx_addr) == 0 &&
                    fn_map(rw_handle, kProtR | kProtW, &rw_addr) == 0) {
                    region.rw_ptr = rw_addr;
                    region.rx_ptr = rx_addr;
                    region.size = size;
                    region.rx_handle = rx_handle;
                    region.rw_handle = rw_handle;
                    region.mode = JitMode::DualMapWX;
                    return region;
                }
                close(rw_handle);
            }
            close(rx_handle);
        }
    }

    // Level 2: Fallback direct RWX mmap (GoldHEN / HEN permissive kernel)
    void* rwx = mmap(nullptr, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (rwx != MAP_FAILED) {
        region.rw_ptr = rwx;
        region.rx_ptr = rwx;
        region.size = size;
        region.mode = JitMode::DirectRWX;
        return region;
    }

    // Level 3: Safe Interpreter fallback
    region.mode = JitMode::Interpreter;
    return region;
#else
    int flags = MAP_PRIVATE | MAP_ANON;
#if defined(__APPLE__) && defined(__aarch64__)
    void* mem = mmap(nullptr, size, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (mem != MAP_FAILED) {
        region.rw_ptr = mem;
        region.rx_ptr = mem;
        region.size = size;
        region.mode = JitMode::Interpreter;
    }
#else
    void* mem = mmap(nullptr, size, PROT_READ | PROT_WRITE | PROT_EXEC, flags, -1, 0);
    if (mem != MAP_FAILED) {
        region.rw_ptr = mem;
        region.rx_ptr = mem;
        region.size = size;
        region.mode = JitMode::DirectRWX;
    }
#endif
    return region;
#endif
}

void PlatformJIT::free(JitRegion& region) {
    if (region.size == 0) return;
    if (region.rw_ptr && region.rw_ptr != region.rx_ptr) {
        munmap(region.rw_ptr, region.size);
    }
    if (region.rx_ptr) {
        munmap(region.rx_ptr, region.size);
    }
    if (region.rw_handle >= 0) close(region.rw_handle);
    if (region.rx_handle >= 0) close(region.rx_handle);
    region = {};
}

void PlatformJIT::flush_icache(void* rx_ptr, std::size_t size) {
    if (!rx_ptr || size == 0) return;
#if defined(__GNUC__) || defined(__clang__)
    __builtin___clear_cache(static_cast<char*>(rx_ptr), static_cast<char*>(rx_ptr) + size);
#endif
}

} // namespace cave

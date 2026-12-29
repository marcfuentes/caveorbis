// Large allocations from the console's direct memory. malloc() draws on the application's flexible memory (448 MB at
// most, less what the system took), and a CV1000 game needs some 250 MB of large blocks while it runs and more while it
// loads. Direct memory is several gigabytes, and blocks of 2 MB aligned to 2 MB spare the CPU most of its page lookups.
//
// operator new sends the large blocks there and leaves the rest to malloc. If neither has room the size asked for is
// written to crash.log before giving up (the build has no exceptions: there is nobody to catch bad_alloc).
#include "ps4_diag.hpp"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <orbis/libkernel.h>

namespace {

constexpr std::size_t kLarge = 4u << 20, kAlign = 2u << 20;
constexpr int kMaxBlocks = 128;

struct Block {
    void* at;
    std::size_t size;
    off_t phys;
};
Block g_blocks[kMaxBlocks]; // (at == nullptr: free)
std::atomic_flag g_lock = ATOMIC_FLAG_INIT;
std::atomic<std::uintptr_t> g_lowest{UINTPTR_MAX}, g_highest{0}; // where any large block has ever been

struct Lock {
    Lock() { while (g_lock.test_and_set(std::memory_order_acquire)) sceKernelUsleep(10); }
    ~Lock() { g_lock.clear(std::memory_order_release); }
};

void* allocate_large(std::size_t size) {
    size = (size + kAlign - 1) / kAlign * kAlign;
    Lock lock;
    Block* slot = nullptr;
    for (Block& b : g_blocks) {
        if (!b.at) { slot = &b; break; }
    }
    if (!slot) return nullptr;
    off_t phys = 0;
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), size, kAlign, ORBIS_KERNEL_WB_ONION, &phys) < 0) return nullptr;
    void* at = nullptr;
    if (sceKernelMapDirectMemory(&at, size, 0x03 /* CPU read and write */, 0, phys, kAlign) < 0 || !at) {
        sceKernelReleaseDirectMemory(phys, size);
        return nullptr;
    }
    *slot = {at, size, phys};
    const auto a = reinterpret_cast<std::uintptr_t>(at);
    if (a < g_lowest.load()) g_lowest.store(a);
    if (a > g_highest.load()) g_highest.store(a);
    return at;
}

bool free_large(void* at) {
    const auto a = reinterpret_cast<std::uintptr_t>(at);
    if ((a & (kAlign - 1)) != 0 || a < g_lowest.load() || a > g_highest.load()) return false;
    Lock lock;
    for (Block& b : g_blocks) {
        if (b.at != at) continue;
        sceKernelMunmap(b.at, b.size);
        sceKernelReleaseDirectMemory(b.phys, b.size);
        b = {};
        return true;
    }
    return false;
}

void* allocate(std::size_t size) {
    if (size >= kLarge) {
        if (void* p = allocate_large(size)) return p;
    }
    return std::malloc(size ? size : 1);
}

} // namespace

namespace cave {
std::size_t large_memory_in_use() {
    Lock lock;
    std::size_t total = 0;
    for (const Block& b : g_blocks) if (b.at) total += b.size;
    return total;
}
} // namespace cave

void* operator new(std::size_t size) {
    if (void* p = allocate(size)) return p;
    char msg[96];
    std::snprintf(msg, sizeof(msg), "out of memory: %zu bytes asked for", size);
    cave::log_crash(msg);
    std::abort();
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return allocate(size); }
void* operator new[](std::size_t size) { return operator new(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return allocate(size); }
void operator delete(void* p) noexcept { if (p && !free_large(p)) std::free(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { operator delete(p); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { operator delete(p); }

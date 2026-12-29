#include "ps4_diag.hpp"

#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <string>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace cave {

namespace {

std::atomic<const char*> g_activity{"starting"};

void append(const char* text, std::size_t length) {
    const int fd = ::open("/data/caveorbis/logs/crash.log", O_WRONLY | O_CREAT | O_APPEND, 0777);
    if (fd < 0) return;
    (void)!::write(fd, text, length);
    ::close(fd);
}

// (the kernel hands a handler the signal, its code, the context and the address at fault)
void on_fault(int sig, long code, void* context, void* address) {
    ::signal(sig, SIG_DFL); // the fault comes again as this returns, and closes the application
    char line[256];
    int n = std::snprintf(line, sizeof(line), "SIGNAL %d code %ld address %p while: %s\nlog_crash is at %p\n", sig, code, address,
                          g_activity.load(), reinterpret_cast<void*>(&log_crash));
    append(line, static_cast<std::size_t>(n));
    const auto at = reinterpret_cast<std::uintptr_t>(context);
    if (at < 0x10000 || (at & 7)) return;
    const auto* words = static_cast<const std::uint64_t*>(context);
    for (int i = 0; i < 48; i += 4) {
        n = std::snprintf(line, sizeof(line), "ctx+%03x: %016llx %016llx %016llx %016llx\n", i * 8, static_cast<unsigned long long>(words[i]),
                          static_cast<unsigned long long>(words[i + 1]), static_cast<unsigned long long>(words[i + 2]),
                          static_cast<unsigned long long>(words[i + 3]));
        append(line, static_cast<std::size_t>(n));
    }
}

bool copy_file(const std::string& from, const std::string& to) {
    FILE* in = std::fopen(from.c_str(), "rb");
    if (!in) return false;
    FILE* out = std::fopen(to.c_str(), "wb");
    bool ok = out != nullptr;
    std::vector<u8> buffer(256 * 1024);
    while (ok) {
        const std::size_t n = std::fread(buffer.data(), 1, buffer.size(), in);
        if (n == 0) break;
        ok = std::fwrite(buffer.data(), 1, n, out) == n;
    }
    if (out) ok = std::fclose(out) == 0 && ok;
    std::fclose(in);
    return ok;
}

} // namespace

void set_activity(const char* where) { g_activity.store(where, std::memory_order_relaxed); }

void log_crash(const char* what) {
    char line[256];
    const int n = std::snprintf(line, sizeof(line), "%s while: %s\n", what, g_activity.load());
    append(line, static_cast<std::size_t>(n));
}

void install_crash_log() {
    struct sigaction action;
    std::memset(&action, 0, sizeof(action)); // (all zero but the handler: the same bytes for musl's layout and the kernel's)
    action.sa_handler = reinterpret_cast<void (*)(int)>(reinterpret_cast<void*>(&on_fault));
    for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP}) ::sigaction(sig, &action, nullptr);
}

int copy_logs_to_usb() {
    int drives = 0;
    for (int i = 0; i < 8; ++i) {
        const std::string base = "/mnt/usb" + std::to_string(i);
        DIR* drive = opendir(base.c_str());
        if (!drive) continue;
        closedir(drive);
        const std::string to = base + "/caveorbis_logs";
        mkdir(to.c_str(), 0777);
        DIR* logs = opendir(kLogDir);
        if (!logs) return drives;
        int copied = 0;
        while (struct dirent* e = readdir(logs)) {
            if (e->d_name[0] == '.') continue;
            copied += copy_file(std::string(kLogDir) + "/" + e->d_name, to + "/" + e->d_name) ? 1 : 0;
        }
        closedir(logs);
        if (copied > 0) ++drives;
    }
    return drives;
}

} // namespace cave

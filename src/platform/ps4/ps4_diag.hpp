#pragma once
#include "../../core/common/types.hpp"
#include <cstddef>

namespace cave {

// What the console leaves behind, in /data/caveorbis/logs
constexpr const char* kLogDir = "/data/caveorbis/logs";

// Notes what the application is doing, for crash.log. `where` must outlive the call (a literal)
void set_activity(const char* where);
// Adds a line to crash.log with the last activity noted
void log_crash(const char* what);
// From here on a fault (a bad access, abort(), an illegal instruction) is written to crash.log before the system closes the
// application: the signal, the address, and the processor's registers with a known function's address to place them by
void install_crash_log();

// Copies the logs to caveorbis_logs/ on every USB drive found. Returns the drives written
int copy_logs_to_usb();

// Bytes of direct memory held by operator new
std::size_t large_memory_in_use();

} // namespace cave

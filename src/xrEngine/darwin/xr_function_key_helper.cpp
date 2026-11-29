#include "xr_function_key_owner.h"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#include <IOKit/hidsystem/IOHIDParameter.h>
#include <fcntl.h>
#include <limits.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/stat.h>

namespace
{
struct HIDMode
{
    int lease;
    bool held = false;
    bool lock() { if (held) return true; held = flock(lease, LOCK_EX | LOCK_NB) == 0; return held; }
    void unlock() { if (held) flock(lease, LOCK_UN); held = false; }
    io_connect_t connection = IO_OBJECT_NULL;
    explicit HIDMode(int fd) : lease(fd) { connect(); }
    ~HIDMode() { disconnect(); }
    // A connection can go stale (sleep/wake, IOHIDSystem restart): every failed
    // call drops it and the next call opens a fresh one.
    bool connect()
    {
        if (connection) return true;
        auto service = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOHIDSystem"));
        if (!service) return false;
        if (IOServiceOpen(service, mach_task_self(), kIOHIDParamConnectType, &connection) != KERN_SUCCESS)
            connection = IO_OBJECT_NULL;
        IOObjectRelease(service);
        return connection;
    }
    void disconnect() { if (connection) IOServiceClose(connection); connection = IO_OBJECT_NULL; }
    bool read(int& mode)
    {
        if (!connect()) { fprintf(stderr, "[function keys] HID connection unavailable\n"); return false; }
        CFTypeRef value = nullptr;
        auto result = IOHIDCopyCFTypeParameter(connection, CFSTR(kIOHIDFKeyModeKey), &value);
        bool ok = result == KERN_SUCCESS && value && CFGetTypeID(value) == CFNumberGetTypeID() &&
            CFNumberGetValue((CFNumberRef)value, kCFNumberIntType, &mode) && (mode == 0 || mode == 1);
        if (value) CFRelease(value);
        if (!ok) { fprintf(stderr, "[function keys] HID mode read failed (%x)\n", result); disconnect(); }
        return ok;
    }
    bool write(int mode)
    {
        if (!connect()) { fprintf(stderr, "[function keys] HID connection unavailable\n"); return false; }
        CFNumberRef value = CFNumberCreate(nullptr, kCFNumberIntType, &mode);
        auto result = IOHIDSetCFTypeParameter(connection, CFSTR(kIOHIDFKeyModeKey), value);
        CFRelease(value);
        if (result != KERN_SUCCESS) { fprintf(stderr, "[function keys] HID mode write failed (%x)\n", result); disconnect(); }
        return result == KERN_SUCCESS;
    }
};
}

int main(int argc, char**)
{
    // No CLI mode setter: only the private inherited socket can request writes.
    int type = 0;
    socklen_t size = sizeof(type);
    if (argc != 1 || getsockopt(3, SOL_SOCKET, SO_TYPE, &type, &size) || type != SOCK_STREAM) return 2;
    int noSignal = 1;
    setsockopt(3, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal));
    // Per-user stable inode in the user's private temporary directory, never
    // unlinked: old helpers and new app instances must arbitrate the same lease.
    // Reject symlinks and unsafe preexisting files.
    char directory[PATH_MAX], path[PATH_MAX];
    const size_t length = confstr(_CS_DARWIN_USER_TEMP_DIR, directory, sizeof(directory));
    if (!length || length > sizeof(directory)) return 3;
    if (snprintf(path, sizeof(path), "%scom.elseform.function-keys.lock", directory) >= (int)sizeof(path)) return 3;
    int lock = open(path, O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
    struct stat st{};
    if (lock < 0 || fstat(lock, &st) || !S_ISREG(st.st_mode) || st.st_uid != getuid() ||
        (st.st_mode & 077)) return 3;
    HIDMode backend(lock);
    if (!backend.connect()) return 4;
    return xr_function_keys::serve(3, backend);
}

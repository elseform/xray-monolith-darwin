#pragma once
#include <cerrno>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

namespace xr_function_keys
{
// The independent helper owns both the snapshot and every write. A failed restore
// retains ownership, so another acquisition cannot overwrite its snapshot.
template<class Backend> class Owner
{
    Backend& backend;
    bool changed = false;
public:
    explicit Owner(Backend& value) : backend(value) {}
    bool acquire()
    {
        if (changed) return true;
        int mode;
        if (!backend.read(mode)) return false;
        if (mode == 1) return true;
        if (mode != 0) return false;
        // Arm recovery before attempting the write (including partial failures).
        changed = true;
        if (!backend.write(1)) { release(); return false; }
        if (!backend.read(mode) || mode != 1) { release(); return false; }
        return true;
    }
    bool release()
    {
        if (!changed) return true;
        int mode;
        if (!backend.read(mode)) return false;
        // A detectable external change supersedes our ownership.
        if (mode == 1 && !backend.write(0)) return false;
        if (mode == 1 && (!backend.read(mode) || mode != 0)) return false;
        changed = false;
        return true;
    }
};

inline bool send_byte(int fd, char value)
{
    ssize_t count;
    do { count = send(fd, &value, 1, 0); } while (count < 0 && errno == EINTR);
    return count == 1;
}

// EOF includes SIGKILL of the parent, even during acquisition. The helper is in
// its own process group and is the only process holding this endpoint.
// Restoration retries with backoff for restore_limit seconds, then gives up the
// lease so a permanently failing backend cannot block every later game start.
template<class Backend> int serve(int fd, Backend& backend, unsigned restore_limit = 300)
{
    Owner<Backend> owner(backend);
    char command;
    for (;;)
    {
        ssize_t count = read(fd, &command, 1);
        if (count < 0 && errno == EINTR) continue;
        if (count != 1) break;
        bool ok = command == 'A' ? backend.lock() && owner.acquire() : command == 'R' && owner.release();
        if (command == 'R' && ok) backend.unlock();
        if (!send_byte(fd, ok ? '1' : '0')) break;
    }
    // Transient read/write failures must not drop the lease immediately. Keep the
    // exclusive lock until a read proves restoration, a newer external mode is
    // observed or the retry window expires.
    unsigned waited = 0, delay = 1;
    while (!owner.release())
    {
        if (waited >= restore_limit)
        {
            fprintf(stderr, "[function keys] restoration failed for %us; releasing lease, mode may remain standard\n", waited);
            backend.unlock();
            return 5;
        }
        fprintf(stderr, "[function keys] restoration unavailable; retrying in %us\n", delay);
        sleep(delay);
        waited += delay;
        delay = delay < 30 ? delay * 2 : 30;
    }
    backend.unlock();
    return 0;
}
}

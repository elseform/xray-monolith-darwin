#include "../xrEngine/darwin/xr_function_key_owner.h"
#include <cassert>
#include <csignal>
#include <sys/mman.h>
#include <sys/wait.h>
#include <poll.h>
#include <fcntl.h>
#include <sys/file.h>

struct Fake
{
    int mode = 0, writes = 0, delay = 0;
    bool readOK = true, writeOK = true, partial = false, locked = false;
    bool lock() { locked = true; return true; }
    void unlock() { locked = false; }
    bool read(int& value) { value = mode; return readOK; }
    bool write(int value) { ++writes; if (writeOK || partial) mode = value; if (value == 1 && delay) usleep(delay); return writeOK; }
};
static char reply(int fd)
{
    pollfd p{fd, POLLIN, 0}; assert(poll(&p, 1, 3000) > 0);
    char value; assert(read(fd, &value, 1) == 1); return value;
}
static void wait_mode(Fake* state, int wanted)
{
    for (int i = 0; i < 300 && __atomic_load_n(&state->mode, __ATOMIC_SEQ_CST) != wanted; ++i) usleep(10000);
    assert(__atomic_load_n(&state->mode, __ATOMIC_SEQ_CST) == wanted);
}
int main()
{
    using xr_function_keys::Owner;
    using xr_function_keys::send_byte;
    Fake fake; Owner<Fake> owner(fake);
    for (int i = 0; i < 100; ++i) { assert(owner.acquire() && fake.mode == 1); assert(owner.release() && fake.mode == 0); }
    assert(fake.writes == 200);
    fake.mode = 1; assert(owner.acquire() && owner.release() && fake.writes == 200);
    fake.mode = 2; assert(!owner.acquire() && fake.writes == 200);
    fake.mode = 0; fake.readOK = false; assert(!owner.acquire() && fake.writes == 200);
    fake.readOK = true; fake.writeOK = false; assert(!owner.acquire() && fake.mode == 0);
    fake.writeOK = true; assert(owner.acquire());
    fake.readOK = false; assert(!owner.release());
    fake.readOK = true; fake.writeOK = false; assert(!owner.release() && fake.mode == 1);
    fake.writeOK = true; assert(owner.release() && fake.mode == 0);
    assert(owner.acquire()); fake.mode = 0; int writes = fake.writes;
    assert(owner.release() && fake.writes == writes); // newer external change
    fake.writeOK = false; fake.partial = true; assert(!owner.acquire() && fake.mode == 0);
    fake.writeOK = true; fake.partial = false; assert(owner.release());

    auto state = static_cast<Fake*>(mmap(nullptr, sizeof(Fake), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0));
    assert(state != MAP_FAILED); *state = Fake{};
    int pair[2]; assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    int noSignal = 1;
    for (int fd : pair) setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal));
    pid_t helper = fork(); assert(helper >= 0);
    if (!helper) { close(pair[0]); _exit(xr_function_keys::serve(pair[1], *state)); }
    close(pair[1]);
    for (int i = 0; i < 100; ++i)
    {
        assert(send_byte(pair[0], 'A') && reply(pair[0]) == '1');
        assert(send_byte(pair[0], 'R') && reply(pair[0]) == '1');
        assert(!state->locked);
    }
    assert(send_byte(pair[0], 'A') && reply(pair[0]) == '1');
    state->readOK = false;
    close(pair[0]); // shutdown/EOF while owning mode and restore read fails
    usleep(50000); assert(state->mode == 1 && state->locked);
    state->readOK = true;
    int status; assert(waitpid(helper, &status, 0) == helper && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(state->mode == 0 && !state->locked);

    // A permanently failing backend gives up after the retry window and frees the lease.
    *state = Fake{};
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    for (int fd : pair) setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal));
    helper = fork(); assert(helper >= 0);
    if (!helper) { close(pair[0]); _exit(xr_function_keys::serve(pair[1], *state, 2)); }
    close(pair[1]);
    assert(send_byte(pair[0], 'A') && reply(pair[0]) == '1');
    state->readOK = false; close(pair[0]);
    assert(waitpid(helper, &status, 0) == helper && WIFEXITED(status) && WEXITSTATUS(status) == 5);
    assert(state->mode == 1 && !state->locked);
    *state = Fake{};

    // Actual SIGKILL of a separate parent, helper outlives it. No host HID APIs.
    int ready[2]; assert(pipe(ready) == 0);
    state->delay = 100000;
    pid_t parent = fork(); assert(parent >= 0);
    if (!parent)
    {
        close(ready[0]);
        assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
        for (int fd : pair) setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal));
        if (!fork()) { close(pair[0]); close(ready[1]); _exit(xr_function_keys::serve(pair[1], *state)); }
        close(pair[1]); assert(send_byte(pair[0], 'A'));
        assert(write(ready[1], "1", 1) == 1); close(ready[1]);
        for (;;) pause();
    }
    close(ready[1]); char byte; assert(read(ready[0], &byte, 1) == 1); close(ready[0]);
    wait_mode(state, 1); assert(kill(parent, SIGKILL) == 0);
    assert(waitpid(parent, &status, 0) == parent && WIFSIGNALED(status));
    wait_mode(state, 0);
    // Kernel flock lease cannot be stolen by another instance, including during
    // restoration after a failed write. Unlock permits the next acquisition.
    char path[] = "/tmp/function-key-test.XXXXXX";
    int lease = mkstemp(path); assert(lease >= 0);
    int other = open(path, O_RDWR); assert(other >= 0);
    assert(flock(lease, LOCK_EX | LOCK_NB) == 0);
    assert(flock(other, LOCK_EX | LOCK_NB) != 0);
    assert(flock(lease, LOCK_UN) == 0 && flock(other, LOCK_EX | LOCK_NB) == 0);
    close(lease); close(other); unlink(path); munmap(state, sizeof(Fake));
    puts("Function-key ownership, failure recovery, bounded restore retry, rapid transitions, IPC and parent SIGKILL passed");
}

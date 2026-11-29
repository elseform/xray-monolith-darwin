#import <Foundation/Foundation.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#include "xr_function_keys.h"
#include "xr_function_key_owner.h"
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <cerrno>
#include <thread>
#include <cstdlib>
#include <cstring>
extern char** environ;

namespace
{
int channel = -1;
pid_t helper = -1;
bool focused = false;
bool failed = false;
void* hotkeys = nullptr;

void disconnect()
{
    if (channel >= 0) close(channel);
    channel = -1;
    if (helper > 0)
    {
        pid_t child = helper;
        std::thread([child] { while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {} }).detach();
    }
    helper = -1;
}

bool start()
{
    NSString* path = [[NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"Contents/Helpers"]
        stringByAppendingPathComponent:@"FunctionKeyHelper"];
    if (![[NSFileManager defaultManager] isExecutableFileAtPath:path]) return false;
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair)) return false;
    int parent = fcntl(pair[0], F_DUPFD_CLOEXEC, 10);
    int child = fcntl(pair[1], F_DUPFD_CLOEXEC, 10);
    close(pair[0]); close(pair[1]);
    if (parent < 0 || child < 0)
    {
        if (parent >= 0) close(parent);
        if (child >= 0) close(child);
        return false;
    }
    int noSignal = 1;
    setsockopt(parent, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal));
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, child, 3);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT | POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes, 0);
    char* arguments[] = {const_cast<char*>(path.fileSystemRepresentation), nullptr};
    int result = posix_spawn(&helper, arguments[0], &actions, &attributes, arguments, environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    close(child);
    if (result) { close(parent); helper = -1; return false; }
    channel = parent;
    return true;
}

// Requests never wait on the main thread: focus changes only send a byte. Replies
// are collected without blocking; any refusal or a lost helper latches failure.
bool collect()
{
    if (channel < 0) return true;
    for (;;)
    {
        pollfd ready{channel, POLLIN, 0};
        int result = poll(&ready, 1, 0);
        if (result < 0 && errno == EINTR) continue;
        if (result <= 0) return result == 0;
        char reply;
        ssize_t count = read(channel, &reply, 1);
        if (count < 0 && errno == EINTR) continue;
        if (count != 1 || reply != '1') return false;
    }
}

void pop_hotkeys()
{
    if (hotkeys) { PopSymbolicHotKeyMode(hotkeys); hotkeys = nullptr; }
}

// The helper restores on EOF; this client never writes the mode itself.
void fail(const char* reason)
{
    fprintf(stderr, "[function keys] %s; keeping ordinary keyboard input for this session\n", reason);
    pop_hotkeys();
    failed = true;
    disconnect();
}
}

void xr_function_keys_update()
{
    if (channel >= 0 && !collect()) fail("helper refused or lost a mode request");
}

void xr_function_keys_focus(bool active)
{
    if (active == focused) return;
    static const bool enabled = [] { const char* value = getenv("DARWIN_FUNCTION_KEYS"); return value && !strcmp(value, "1"); }();
    if (!enabled) return;
    focused = active;
    xr_function_keys_update();
    if (active)
    {
        if (failed) return;
        if ((channel < 0 && !start()) || !xr_function_keys::send_byte(channel, 'A'))
        {
            fail("helper unavailable");
            return;
        }
        if (AXIsProcessTrusted())
            hotkeys = PushSymbolicHotKeyMode(kHIHotKeyModeAllDisabledExceptUniversalAccess);
        else
            fprintf(stderr, "[function keys] Accessibility permission absent; macOS shortcuts can intercept F keys\n");
        fprintf(stderr, "[function keys] standard F-row requested while game window focused\n");
    }
    else
    {
        pop_hotkeys();
        if (channel >= 0 && !xr_function_keys::send_byte(channel, 'R'))
            fail("restore request not delivered; helper restores on disconnect");
    }
}

void xr_function_keys_shutdown()
{
    xr_function_keys_focus(false);
    disconnect();
}

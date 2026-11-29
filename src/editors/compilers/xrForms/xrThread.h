#pragma once
#include <pthread.h>
#include <atomic>
#include <exception>

class CThread
{
    static void* startup(void* payload) noexcept;
    pthread_t worker{};
    bool started = false;
    std::exception_ptr failure;
public:
    const u32 thID;
    std::atomic<float> thProgress{0};
    std::atomic<bool> thCompleted{false};
    BOOL thMessages = TRUE;
    BOOL thMonitor = FALSE;
    float thPerformance = 0;
    BOOL thDestroyOnComplete = TRUE;
    explicit CThread(u32 id) : thID(id) {}
    virtual ~CThread();
    void Start();
    std::exception_ptr Join() noexcept;
    virtual void Execute() = 0;
};

class CThreadManager
{
    xr_vector<CThread*> threads;
public:
    ~CThreadManager();
    void start(CThread* thread);
    void wait(u32 sleep_time = 1000);
};

IC void get_intervals(u32 max_threads, u32 num_items, u32& threads, u32& stride, u32& rest)
{
    threads = std::min(std::max(1u, max_threads), num_items);
    stride = threads ? num_items / threads : 0;
    rest = threads ? num_items % threads : 0;
}

#include "../../../xrCore/xrCore.h"
#include "cl_log.h"
#include "xrThread.h"
#include <system_error>

void* CThread::startup(void* payload) noexcept
{
    auto* thread = static_cast<CThread*>(payload);
    try { thread->Execute(); }
    catch (...) { thread->failure = std::current_exception(); }
    thread->thCompleted.store(true, std::memory_order_release);
    return nullptr;
}
void CThread::Start()
{
    R_ASSERT(!started);
    const int error = pthread_create(&worker, nullptr, startup, this);
    if (error) throw std::system_error(error, std::generic_category(), "compiler worker");
    started = true;
}
std::exception_ptr CThread::Join() noexcept
{
    if (started) { pthread_join(worker, nullptr); started = false; }
    return failure;
}
CThread::~CThread() { Join(); }
void CThreadManager::start(CThread* thread)
{
    // Own the worker before starting it so all prior workers drain on failure.
    threads.push_back(thread);
    thread->Start();
}
void CThreadManager::wait(u32)
{
    std::exception_ptr failure;
    for (auto*& thread : threads)
    {
        const auto error = thread->Join();
        if (!failure && error) failure = error;
        if (thread->thDestroyOnComplete) xr_delete(thread);
    }
    threads.clear();
    if (failure) std::rethrow_exception(failure);
}
CThreadManager::~CThreadManager()
{
    // Never destroy shared input until every started worker has joined.
    try { wait(); } catch (...) {}
}

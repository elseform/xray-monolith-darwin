#pragma once
#include <chrono>
#include <thread>

// A presentation can finish before AppKit's fullscreen animation. Keep servicing
// platform events before returning to synchronous loading, without running a game frame.
template<class Pending, class CanService, class Service>
bool xr_wait_startup_transition(Pending pending, CanService can_service, Service service,
    std::chrono::milliseconds timeout = std::chrono::seconds(8))
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (pending())
    {
        if (!can_service() || std::chrono::steady_clock::now() >= deadline)
            return false;
        service();
        if (pending()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

#pragma once
#include <functional>
#include <string>
#include <utility>

namespace xr_startup
{
enum class Status { ready, cancelled, aborted, failed };
enum class Action { retry, choose_installation, show_log, quit };
struct Result
{
    Status status = Status::ready;
    std::string stage, detail, repair, log_path;
    bool ready() const { return status == Status::ready; }
    static Result failure(std::string stage, std::string detail, std::string repair = {})
    { return {Status::failed, std::move(stage), std::move(detail), std::move(repair), {}}; }
};
// Retry only the failed stage. Choosing an installation restarts the frontend,
// before any engine initialization; cancelling the frontend is a normal exit.
// Aborting preparation closes the splash and returns to the launcher.
inline Result prepare(const std::function<Result(bool)>& installation,
    const std::function<bool()>& launcher, const std::function<Result()>& providers,
    const std::function<Action(const Result&)>& recover)
{
    bool choose = false;
    for (;;)
    {
        Result result = installation(choose);
        choose = false;
        if (result.status == Status::cancelled) return result;
        if (!result.ready())
        {
            const Action action = recover(result);
            if (action == Action::retry) continue;
            if (action == Action::choose_installation) { choose = true; continue; }
            return result;
        }
        for (;;)
        {
            if (!launcher()) return {Status::cancelled, "Launcher", {}, {}, {}};
            bool backToLauncher = false;
            for (;;)
            {
                result = providers();
                if (result.ready() || result.status == Status::cancelled) return result;
                if (result.status == Status::aborted) { backToLauncher = true; break; }
                const Action action = recover(result);
                if (action == Action::retry) continue;
                if (action == Action::choose_installation) { choose = true; break; }
                return result;
            }
            if (!backToLauncher) break;
        }
    }
}
}

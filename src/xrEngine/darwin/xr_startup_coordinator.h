#pragma once
#include <functional>
#include "xr_startup_result.h"
#ifdef __OBJC__
@class NSWindow;
#endif

// Startup lifecycle shared by installation selection, launcher and progress UI.
class StartupCoordinator
{
public:
    static bool prepareBundleLaunch(int& argc, char**& argv);
    static xr_startup::Result prepareBundleLaunchResult(int& argc, char**& argv, bool choose = false);
    // A skip or abort action requests cancellation; the modal loop still waits for work to drain.
    static xr_startup::Result runTask(const std::string& stage, const std::function<xr_startup::Result()>& work,
        const std::function<void()>& skip = {}, const std::function<void()>& abort = {});
    // Main queue only. A zero total shows an indeterminate bar.
    static void setProgress(const std::string& detail, size_t completed = 0, size_t total = 0,
        const char* stage = nullptr);
    static void beginGame();
    static xr_startup::Action recover(const xr_startup::Result& result,
        const std::function<xr_startup::Action(const xr_startup::Result&)>& prompt = {},
        const std::function<bool(const std::string&)>& openLog = {});
    static void setDiagnosticDirectory(const std::string& directory);
#ifdef __OBJC__
    static bool runLauncherWindow(NSWindow* window);
    static void showProgress(NSWindow* window);
#endif
    static void stopLauncher(bool play);
    static bool runWork(const std::function<bool()>& work);
    static bool progressPending();
    static void closeProgress();
    static void setLogSink(void (*sink)(const char*));
    // Diagnostic stage: always in the startup failure log, in stderr and the game log only with
    // DARWIN_DEBUG=1.
    static void trace(const char* stage);
    // Errors and summaries: always in every log.
    static void note(const char* stage);
};

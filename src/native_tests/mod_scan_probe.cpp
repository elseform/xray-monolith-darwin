// native port probe: runs xrCore's real file-system initialisation over an installed game and
// MO2 profile and reports overlay/locator phase timers. Read-only use: it opens no files for writing.
// Timing leaves DARWIN_DEBUG off. --vfs-stats restores the lookup counters.
// Usage: XRay.ModScanProbe <game folder with fsgame.ltx> <MO2 instance> [profile]
//        [--vfs-stats] [--dump-catalog PATH]
#include "stdafx.h"
#include "../xrCore/darwin/mod_runtime.h"
#include "../xrCore/darwin/mo2_import.h"
#include "../xrEngine/darwin/launcher/mod_install.h"
#include "../xrEngine/darwin/launcher/xr_launcher_scan_cache.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <stdexcept>
#include <pthread/qos.h>
#include <string>
#include <sys/resource.h>
#include <thread>
#include <unistd.h>
#include <vector>

LPCSTR get_modded_exes_name() { return "mod_scan_probe"; }
xr_string get_modded_exes_version_string() { return "0"; }
int get_modded_exes_version() { return 0; }
XRCORE_API u32 build_id = 0;
XRCORE_API LPCSTR build_date = "mod_scan_probe";

static void usage(const char* argv0)
{
    std::fprintf(stderr,
        "usage: %s <game> <mo2 instance> [profile] [--vfs-stats] [--dump-catalog PATH]\n", argv0);
}

static double seconds(uint64_t ns) { return ns / 1e9; }

static double peak_rss_mb()
{
    struct rusage usage {};
    getrusage(RUSAGE_SELF, &usage);
    return usage.ru_maxrss / (1024.0 * 1024.0);
}

static bool separator_name(const std::string& name)
{
    return name.size() >= 10 && name.compare(name.size() - 10, 10, "_separator") == 0;
}

static void print_phase(const char* name, uint64_t ns)
{
    std::printf("probe: %s %.3f s\n", name, seconds(ns));
}

static void measure_launcher_wait(const std::string& game, const std::string& instance,
                                  const std::string& profile)
{
    xr_mod::MO2Installation installation;
    std::string error;
    if (!xr_mod::read_mo2_installation(instance, installation, error)) {
        std::printf("probe: launcher wait skipped (%s)\n", error.c_str());
        return;
    }
    xr_mod::ModList modlist;
    if (!xr_mod::read_mo2_modlist(installation, profile, modlist, error, false)) {
        std::printf("probe: launcher wait skipped (%s)\n", error.c_str());
        return;
    }

    std::vector<xr_mod::ConflictLayer> layers;
    std::vector<std::string> enabled_mods;
    std::string detail_name, detail_path;
    for (const auto& entry : modlist.entries) {
        const bool separator = separator_name(entry.name);
        layers.push_back({entry.name, entry.directory, entry.enabled && !separator});
        if (separator) continue;
        enabled_mods.push_back(entry.directory);
        if (entry.enabled) {
            detail_name = entry.name;
            detail_path = entry.directory;
        }
    }

    auto cache = std::make_shared<xr_mod::ConflictInventory>();
    xr_scan_cache::Installation stored{installation.mods_directory, installation.overwrite_directory, game};
    const std::vector<std::string> ignore{".ds_store"};
    std::atomic_bool cancel{false};

    std::mutex mutex;
    std::condition_variable done;
    int running = 0;
    int holders[3] = {};
    auto begin = [&](int kind) {
        std::lock_guard<std::mutex> lock(mutex);
        ++running;
        ++holders[kind];
    };
    auto end = [&](int kind) {
        std::lock_guard<std::mutex> lock(mutex);
        if (holders[kind] > 0) --holders[kind];
        if (running > 0) --running;
        done.notify_all();
    };

    uint64_t conflict_ns = 0, reconcile_ns = 0, listings_ns = 0, scan_ns = 0, scripts_ns = 0, overwrite_ns = 0;
    int start_holders[3] = {};

    begin(0);
    begin(2);
    {
        std::lock_guard<std::mutex> lock(mutex);
        for (int i = 0; i < 3; ++i) start_holders[i] = holders[i];
    }
    const auto wait_start = std::chrono::steady_clock::now();

    std::thread conflict([&] {
        pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
        const auto start = std::chrono::steady_clock::now();
        try {
            auto mark = std::chrono::steady_clock::now();
            xr_scan_cache::reconcile(stored);
            reconcile_ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - mark).count());
            mark = std::chrono::steady_clock::now();
            xr_scan_cache::load_listings(stored, *cache, enabled_mods);
            listings_ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - mark).count());
            mark = std::chrono::steady_clock::now();
            xr_mod::scan_conflicts(layers, installation.overwrite_directory, game, cancel, cache, ignore);
            scan_ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - mark).count());
            mark = std::chrono::steady_clock::now();
            auto patches = xr_mod::scan_script_patches(layers, game, cancel, cache);
            size_t participants = 0;
            for (size_t count : patches.shared) participants += count != 0;
            size_t baseInteractions = 0;
            std::set<std::string> baseArchives;
            std::set<std::string> baseMods;
            for (const auto& target : patches.targets) {
                auto base = patches.base_providers.find(target.first);
                if (base == patches.base_providers.end()) continue;
                ++baseInteractions;
                baseArchives.insert(base->second.begin(), base->second.end());
                for (size_t index : target.second)
                    if (index < layers.size()) baseMods.insert(layers[index].name);
            }
            std::printf("probe: script patches %zu targets across %zu mods (%zu with base archives)\n",
                patches.targets.size(), participants, baseInteractions);
            for (const auto& archive : baseArchives)
                std::printf("probe: base patch provider %s\n", archive.c_str());
            for (const auto& mod : baseMods)
                std::printf("probe: base patch mod %s\n", mod.c_str());
            scripts_ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - mark).count());
        } catch (const std::exception& ex) {
            std::fprintf(stderr, "probe: conflict scan failed: %s\n", ex.what());
        }
        conflict_ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count());
        end(0);
    });

    std::thread overwrite([&] {
        pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
        const auto start = std::chrono::steady_clock::now();
        try {
            if (!installation.overwrite_directory.empty())
                xr_mod::browse_mod_files(installation.overwrite_directory, cancel);
        } catch (const std::exception& ex) {
            std::fprintf(stderr, "probe: overwrite count failed: %s\n", ex.what());
        }
        overwrite_ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count());
        end(2);
    });

    {
        std::unique_lock<std::mutex> lock(mutex);
        done.wait(lock, [&] { return running == 0; });
    }
    const double wait_s = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - wait_start).count();
    conflict.join();
    overwrite.join();

    std::printf("probe: launcher wait %.3f s holders: conflict=%d detail=%d overwrite=%d\n",
        wait_s, start_holders[0], start_holders[1], start_holders[2]);
    std::printf("probe: conflict scan %.3f s (reconcile %.3f s, listings %.3f s, conflicts %.3f s, scripts %.3f s)\n",
        seconds(conflict_ns), seconds(reconcile_ns), seconds(listings_ns), seconds(scan_ns), seconds(scripts_ns));
    print_phase("overwrite count", overwrite_ns);
    std::fflush(stdout);

    if (detail_path.empty()) {
        std::printf("probe: file-tree browse skipped (no enabled mod)\n");
        return;
    }
    const auto detail_start = std::chrono::steady_clock::now();
    try {
        xr_mod::browse_mod_files(detail_path, cancel);
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "probe: file-tree browse failed: %s\n", ex.what());
    }
    std::printf("probe: file-tree browse %.3f s (%s; not started at Play unless Files is open)\n",
        std::chrono::duration<double>(std::chrono::steady_clock::now() - detail_start).count(),
        detail_name.c_str());
}

int main(int argc, char** argv)
{
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    if (argc < 3) { usage(argv[0]); return 2; }

    int argi = 3;
    const char* profile = nullptr;
    bool vfs_stats = false;
    const char* dump_catalog = nullptr;
    if (argi < argc && argv[argi][0] != '-') profile = argv[argi++];
    for (; argi < argc; ++argi) {
        if (std::strcmp(argv[argi], "--vfs-stats") == 0) vfs_stats = true;
        else if (std::strcmp(argv[argi], "--dump-catalog") == 0 && argi + 1 < argc)
            dump_catalog = argv[++argi];
        else { usage(argv[0]); return 2; }
    }

    xr_set_command_line(argc, argv);
    setenv("DARWIN_MO2_INSTANCE", argv[2], 1);
    if (profile) setenv("DARWIN_MO2_PROFILE", profile, 1);
    if (vfs_stats) setenv("DARWIN_DEBUG", "1", 1);
    else { unsetenv("DARWIN_DEBUG"); }
    xr_mod::set_phase_stats_enabled(true);

    std::printf("probe: game %s\n", argv[1]);
    std::printf("probe: mo2 %s\n", argv[2]);
    std::printf("probe: profile %s\n", profile ? profile : "(ini selected)");
    std::printf("probe: vfs_stats %s\n", vfs_stats ? "on" : "off");
    std::fflush(stdout);

    // Launcher scans start before Play; Play waits, then the engine initialises.
    measure_launcher_wait(argv[1], argv[2], profile ? profile : "");
    std::printf("probe: peak RSS after launcher wait %.1f MB\n", peak_rss_mb());
    std::fflush(stdout);

    std::string prepare_error;
    if (!xr_mod_prepare_for_launch(argv[1], prepare_error)) {
        std::fprintf(stderr, "probe: prepare failed: %s\n", prepare_error.c_str());
        return 1;
    }

    const auto start = std::chrono::steady_clock::now();
    Core._initialize("xray", nullptr, TRUE, (std::string(argv[1]) + "/fsgame.ltx").c_str());
    const double core_seconds = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - start).count();

    auto& stats = xr_mod::overlay_stats();
    print_phase("index build", stats.index_build_ns.load(std::memory_order_relaxed));
    print_phase("fs init", stats.fs_init_ns.load(std::memory_order_relaxed));
    print_phase("register find+insert", stats.register_find_insert_ns.load(std::memory_order_relaxed));
    print_phase("register exist", stats.register_exist_ns.load(std::memory_order_relaxed));
    print_phase("archive open", stats.archive_open_ns.load(std::memory_order_relaxed));
    const uint64_t read_calls = stats.read_path_calls.load(std::memory_order_relaxed);
    const uint64_t lstat_calls = stats.overwrite_lstat_calls.load(std::memory_order_relaxed);
    std::printf("probe: read_path %.3f s (%llu calls)\n",
        seconds(stats.read_path_ns.load(std::memory_order_relaxed)),
        (unsigned long long)read_calls);
    std::printf("probe: overwrite lstat %.3f s (%llu calls)\n",
        seconds(stats.overwrite_lstat_ns.load(std::memory_order_relaxed)),
        (unsigned long long)lstat_calls);
    std::printf("probe: Core._initialize %.3f s\n", core_seconds);
    std::printf("probe: peak RSS %.1f MB\n", peak_rss_mb());
    std::printf("probe: catalog %zu files, %u archives\n", FS.catalog_size(), FS.m_archives.size());
    std::fflush(stdout);
    if (vfs_stats) xr_mod_stats_report("fs scan");
    if (dump_catalog) FS.dump_mod_scan_catalog(dump_catalog);
    // Engine teardown jumps into unmapped memory in this Core-only process.
    _exit(0);
}

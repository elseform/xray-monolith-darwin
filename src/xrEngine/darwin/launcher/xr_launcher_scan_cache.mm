#include "xr_launcher_scan_cache.h"
#include <CoreServices/CoreServices.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#include <filesystem>

namespace xr_scan_cache {
namespace {
namespace fs = std::filesystem;
std::mutex cacheMutex;

std::string canonical_path(const std::string& path)
{
    if (path.empty()) return {};
    std::error_code error;
    auto canonical = fs::weakly_canonical(path, error);
    return error || canonical.empty() ? path : canonical.string();
}
std::string user_cache_dir()
{
    char path[PATH_MAX];
    size_t size = confstr(_CS_DARWIN_USER_CACHE_DIR, path, sizeof(path));
    if (!size || size > sizeof(path)) return {};
    return canonical_path(path);
}
uint64_t path_hash(const std::string& text)
{
    uint64_t hash = 14695981039346656037ull;
    for (unsigned char c : text) { hash ^= c; hash *= 1099511628211ull; }
    return hash;
}
std::string hex_hash(const std::string& text)
{
    char name[17];
    std::snprintf(name, sizeof(name), "%016llx", (unsigned long long)path_hash(text));
    return name;
}
fs::path installation_dir(const Installation& installation)
{
    auto root = user_cache_dir();
    if (root.empty()) return {};
    auto identity = canonical_path(installation.mods) + "\n" + canonical_path(installation.overwrite) + "\n" +
                    canonical_path(installation.game);
    return fs::path(root) / "com.elseform.AnomalyDXMT" / "launcher" / "conflicts" / hex_hash(identity);
}
std::string listing_key(const std::string& path, bool asMod) { return path + (asMod ? "/mod" : "/base"); }
fs::path listing_file(const Installation& installation, const std::string& key)
{
    auto dir = installation_dir(installation);
    if (dir.empty() || key.empty()) return {};
    return dir / "layers" / hex_hash(key);
}
bool read_u32(std::istream& in, uint32_t& value)
{
    in.read(reinterpret_cast<char*>(&value), 4);
    return bool(in);
}
bool write_u32(std::ostream& out, uint32_t value)
{
    out.write(reinterpret_cast<const char*>(&value), 4);
    return bool(out);
}
bool read_text(std::istream& in, std::string& value)
{
    uint32_t count = 0;
    if (!read_u32(in, count) || count > 1024 * 1024) return false;
    value.resize(count);
    if (count) in.read(value.data(), count);
    return bool(in);
}
bool write_text(std::ostream& out, const std::string& value)
{
    if (value.size() > 1024 * 1024) return false;
    return write_u32(out, (uint32_t)value.size()) && (out.write(value.data(), value.size()), bool(out));
}
bool prepare_dir(const fs::path& file)
{
    std::error_code error;
    if (file.empty() || fs::is_symlink(file, error)) return false;
    fs::create_directories(file.parent_path(), error);
    return !error && !fs::is_symlink(file.parent_path());
}
bool replace_file(const fs::path& file, const std::string& bytes)
{
    if (!prepare_dir(file)) return false;
    auto temporary = file;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(bytes.data(), bytes.size());
        if (!out) return false;
    }
    int descriptor = open(temporary.c_str(), O_RDONLY);
    if (descriptor >= 0) { fsync(descriptor); close(descriptor); }
    if (rename(temporary.c_str(), file.c_str()) != 0) { unlink(temporary.c_str()); return false; }
    return true;
}
void remove_file(const fs::path& file)
{
    std::error_code error;
    if (!file.empty() && !fs::is_symlink(file, error)) fs::remove(file, error);
}
bool under(const std::string& root, const std::string& path, std::string& relative)
{
    if (root.empty()) return false;
    if (path == root) { relative.clear(); return true; }
    auto prefix = root + "/";
    if (path.compare(0, prefix.size(), prefix) != 0) return false;
    relative = path.substr(prefix.size());
    return true;
}
struct ReplayState {
    std::mutex mutex;
    bool mustScan = false;
    bool historyDone = false;
    std::vector<std::string> paths;
    dispatch_semaphore_t semaphore = nullptr;
};
void replay_callback(ConstFSEventStreamRef, void* info, size_t count, void* eventPaths,
                     const FSEventStreamEventFlags flags[], const FSEventStreamEventId*)
{
    auto* state = static_cast<ReplayState*>(info);
    auto paths = static_cast<char**>(eventPaths);
    std::lock_guard<std::mutex> guard(state->mutex);
    for (size_t i = 0; i < count; ++i)
    {
        if (flags[i] & (kFSEventStreamEventFlagMustScanSubDirs | kFSEventStreamEventFlagEventIdsWrapped |
                        kFSEventStreamEventFlagRootChanged | kFSEventStreamEventFlagUserDropped |
                        kFSEventStreamEventFlagKernelDropped))
            state->mustScan = true;
        if ((flags[i] & kFSEventStreamEventFlagHistoryDone) && !state->historyDone)
        {
            state->historyDone = true;
            if (state->semaphore) dispatch_semaphore_signal(state->semaphore);
        }
        else if (paths && paths[i])
            state->paths.emplace_back(paths[i]);
    }
}
void remove_layers(const Installation& installation)
{
    auto dir = installation_dir(installation);
    if (dir.empty()) return;
    std::error_code error;
    fs::remove_all(dir / "layers", error);
}
} // namespace

void clear_installation(const Installation& installation)
{
    auto dir = installation_dir(installation);
    if (dir.empty()) return;
    std::error_code error;
    if (!fs::is_symlink(dir, error)) fs::remove_all(dir, error);
}
void drop_listing(const Installation& installation, xr_mod::ConflictInventory& inventory,
                  const std::string& path, bool asMod)
{
    if (path.empty()) return;
    auto key = listing_key(path, asMod);
    {
        std::lock_guard<std::mutex> guard(inventory.mutex);
        inventory.layers.erase(key);
        inventory.scripts.erase(key);
    }
    remove_file(listing_file(installation, key));
}
Replay reconcile(const Installation& installation)
{
    Replay result;
    result.persistCursor = true;
    auto finish = [&] { result.eventId = FSEventsGetCurrentEventId(); return result; };
    auto dir = installation_dir(installation);
    if (dir.empty()) return finish();
    uint64_t since = 0;
    bool haveCursor = false;
    {
        std::ifstream in(dir / "cursor", std::ios::binary);
        char magic[4] = {};
        uint32_t version = 0;
        in.read(magic, 4);
        if (in && std::string(magic, 4) == "XRCC" && read_u32(in, version) && version == 1)
            haveCursor = bool(in.read(reinterpret_cast<char*>(&since), 8));
    }
    if (!haveCursor || since == 0) { remove_layers(installation); return finish(); }

    std::string mods = canonical_path(installation.mods);
    std::string overwrite = canonical_path(installation.overwrite);
    std::string scripts = canonical_path((fs::path(installation.game) / "gamedata" / "scripts").string());
    std::string gameDb = canonical_path((fs::path(installation.game) / "db").string());
    std::vector<std::string> roots;
    auto add_root = [&](const std::string& path) {
        std::error_code error;
        if (!path.empty() && fs::is_directory(path, error)) roots.push_back(path);
    };
    add_root(mods);
    add_root(overwrite);
    add_root(scripts);
    add_root(gameDb);
    if (roots.empty()) { remove_layers(installation); return finish(); }

    ReplayState state;
    dispatch_semaphore_t semaphore = dispatch_semaphore_create(0);
    state.semaphore = semaphore;
    CFMutableArrayRef watched = CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks);
    for (const auto& root : roots)
    {
        CFStringRef text = CFStringCreateWithCString(nullptr, root.c_str(), kCFStringEncodingUTF8);
        if (text) { CFArrayAppendValue(watched, text); CFRelease(text); }
    }
    FSEventStreamContext context {};
    context.info = &state;
    FSEventStreamRef stream = FSEventStreamCreate(
        nullptr, replay_callback, &context, watched, since, 0,
        kFSEventStreamCreateFlagNoDefer | kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagWatchRoot);
    CFRelease(watched);
    bool failed = !stream;
    if (stream)
    {
        dispatch_queue_t queue = dispatch_queue_create("com.elseform.AnomalyDXMT.scan-events", DISPATCH_QUEUE_SERIAL);
        FSEventStreamSetDispatchQueue(stream, queue);
        if (!FSEventStreamStart(stream) ||
            dispatch_semaphore_wait(state.semaphore, dispatch_time(DISPATCH_TIME_NOW, 15 * NSEC_PER_SEC)))
            failed = true;
        FSEventStreamStop(stream);
        FSEventStreamInvalidate(stream);
        FSEventStreamRelease(stream);
    }
    std::vector<std::string> events;
    bool mustScan = failed;
    {
        std::lock_guard<std::mutex> guard(state.mutex);
        mustScan = mustScan || state.mustScan || !state.historyDone;
        events.swap(state.paths);
    }
    if (mustScan) { remove_layers(installation); return finish(); }

    bool modsRoot = false, modChild = false;
    std::set<std::string> dirty;
    for (const auto& event : events)
    {
        std::string relative;
        if (under(mods, event, relative))
        {
            if (relative.empty()) modsRoot = true;
            else
            {
                modChild = true;
                auto name = relative.substr(0, relative.find('/'));
                dirty.insert(listing_key((fs::path(installation.mods) / name).string(), true));
            }
        }
        else if (under(overwrite, event, relative))
            dirty.insert(listing_key(installation.overwrite, true));
        else if (under(scripts, event, relative))
            dirty.insert(listing_key(installation.game, false));
        else if (under(gameDb, event, relative))
            dirty.insert(listing_key(installation.game, false));
    }
    if (modsRoot && !modChild) remove_layers(installation);
    else for (const auto& key : dirty) remove_file(listing_file(installation, key));
    return finish();
}
void load_listings(const Installation& installation, xr_mod::ConflictInventory& inventory,
                   const std::vector<std::string>& enabledMods)
{
    std::vector<std::pair<std::string, bool>> wanted;
    for (const auto& mod : enabledMods) wanted.push_back({mod, true});
    if (!installation.overwrite.empty()) wanted.push_back({installation.overwrite, true});
    if (!installation.game.empty()) wanted.push_back({installation.game, false});
    for (const auto& item : wanted)
    {
        auto key = listing_key(item.first, item.second);
        {
            std::lock_guard<std::mutex> guard(inventory.mutex);
            if (inventory.layers.count(key) || inventory.scripts.count(key)) continue;
        }
        auto file = listing_file(installation, key);
        std::ifstream in(file, std::ios::binary);
        if (!in) continue;
        char magic[4] = {};
        uint32_t version = 0, entries = 0, modules = 0, targets = 0, sourcedTargets = 0;
        std::string stored, warning;
        in.read(magic, 4);
        if (!in || std::string(magic, 4) != "XRCL" || !read_u32(in, version) || version != 4 ||
            !read_text(in, stored) || stored != key || !read_text(in, warning) || !read_u32(in, entries) ||
            entries > 2000000)
        {
            remove_file(file);
            continue;
        }
        xr_mod::ConflictInventory::Layer layer;
        layer.warning = std::move(warning);
        bool ok = true;
        for (uint32_t i = 0; i < entries && ok; ++i)
        {
            uint8_t directory = 0;
            xr_mod::ConflictInventory::Entry entry;
            ok = bool(in.read(reinterpret_cast<char*>(&directory), 1)) && read_text(in, entry.key);
            entry.directory = directory != 0;
            layer.entries.push_back(std::move(entry));
        }
        xr_mod::ConflictInventory::Scripts scripts;
        ok = ok && read_u32(in, modules) && modules <= 2000000;
        for (uint32_t i = 0; i < modules && ok; ++i)
        {
            std::string name;
            ok = read_text(in, name);
            scripts.modules.insert(std::move(name));
        }
        ok = ok && read_u32(in, targets) && targets <= 2000000;
        for (uint32_t i = 0; i < targets && ok; ++i)
        {
            std::string name;
            ok = read_text(in, name);
            scripts.targets.insert(std::move(name));
        }
        ok = ok && read_u32(in, sourcedTargets) && sourcedTargets <= 2000000;
        for (uint32_t i = 0; i < sourcedTargets && ok; ++i)
        {
            uint32_t sources = 0;
            std::string target;
            ok = read_text(in, target) && read_u32(in, sources) && sources <= 10000;
            for (uint32_t j = 0; j < sources && ok; ++j)
            {
                std::string source;
                ok = read_text(in, source);
                scripts.target_sources[target].insert(std::move(source));
            }
        }
        if (!ok) { remove_file(file); continue; }
        std::lock_guard<std::mutex> guard(inventory.mutex);
        if (!inventory.layers.count(key)) inventory.layers.emplace(key, std::move(layer));
        if (!inventory.scripts.count(key)) inventory.scripts.emplace(key, std::move(scripts));
    }
}
void store_listings(const Installation& installation, xr_mod::ConflictInventory& inventory,
                    const std::set<std::string>& hadLayers, const std::set<std::string>& hadScripts)
{
    std::map<std::string, std::pair<xr_mod::ConflictInventory::Layer, xr_mod::ConflictInventory::Scripts>> dirty;
    {
        std::lock_guard<std::mutex> guard(inventory.mutex);
        std::set<std::string> keys;
        for (const auto& item : inventory.layers)
            if (!hadLayers.count(item.first)) keys.insert(item.first);
        for (const auto& item : inventory.scripts)
            if (!hadScripts.count(item.first)) keys.insert(item.first);
        for (const auto& key : keys)
        {
            xr_mod::ConflictInventory::Layer layer;
            xr_mod::ConflictInventory::Scripts scripts;
            auto layers = inventory.layers.find(key);
            auto parsed = inventory.scripts.find(key);
            if (layers != inventory.layers.end()) layer = layers->second;
            if (parsed != inventory.scripts.end()) scripts = parsed->second;
            dirty.emplace(key, std::make_pair(std::move(layer), std::move(scripts)));
        }
    }
    for (const auto& item : dirty)
    {
        std::string bytes = "XRCL";
        auto append_u32 = [&](uint32_t value) { bytes.append(reinterpret_cast<const char*>(&value), 4); };
        auto append_text = [&](const std::string& text) {
            append_u32((uint32_t)text.size());
            bytes.append(text);
        };
        append_u32(4);
        append_text(item.first);
        append_text(item.second.first.warning);
        append_u32((uint32_t)item.second.first.entries.size());
        for (const auto& entry : item.second.first.entries)
        {
            uint8_t directory = entry.directory ? 1 : 0;
            bytes.push_back((char)directory);
            append_text(entry.key);
        }
        append_u32((uint32_t)item.second.second.modules.size());
        for (const auto& name : item.second.second.modules) append_text(name);
        append_u32((uint32_t)item.second.second.targets.size());
        for (const auto& name : item.second.second.targets) append_text(name);
        append_u32((uint32_t)item.second.second.target_sources.size());
        for (const auto& target : item.second.second.target_sources)
        {
            append_text(target.first);
            append_u32((uint32_t)target.second.size());
            for (const auto& source : target.second) append_text(source);
        }
        std::lock_guard<std::mutex> guard(cacheMutex);
        replace_file(listing_file(installation, item.first), bytes);
    }
}
void store_cursor(const Installation& installation, uint64_t eventId)
{
    auto dir = installation_dir(installation);
    if (dir.empty()) return;
    std::string bytes = "XRCC";
    uint32_t version = 1;
    bytes.append(reinterpret_cast<const char*>(&version), 4);
    bytes.append(reinterpret_cast<const char*>(&eventId), 8);
    std::lock_guard<std::mutex> guard(cacheMutex);
    replace_file(dir / "cursor", bytes);
}
} // namespace xr_scan_cache

#include "mod_overlay.h"
#include "mo2_import.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <shared_mutex>
#include <thread>
#include <unordered_set>

#include <dirent.h>
#include <fcntl.h>
#include <sys/attr.h>
#include <sys/stat.h>
#include <sys/vnode.h>
#include <unistd.h>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace xr_mod {

namespace {

namespace fs = std::filesystem;

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::string to_lower(std::string_view s) {
    std::string res;
    res.reserve(s.size());
    for (char c : s) {
        res.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return res;
}

bool runtime_entry_excluded(std::string_view name) {
    if (iequals(name, ".DS_Store") || iequals(name, "desktop.ini") ||
        iequals(name, "SAVandT.exe") || iequals(name, "fomod")) {
        return true;
    }
    const size_t dot = name.rfind('.');
    if (dot == std::string_view::npos) return false;
    const std::string_view suffix = name.substr(dot);
    return iequals(suffix, ".bak") || iequals(suffix, ".old");
}

bool is_excluded_entry(std::string_view name, bool at_mod_root) {
    if (runtime_entry_excluded(name) || iequals(name, ".git") || iequals(name, ".native-mod-backups")) {
        return true;
    }
    const std::string_view mohidden = ".mohidden";
    if (name.size() >= mohidden.size() && iequals(name.substr(name.size() - mohidden.size()), mohidden)) {
        return true;
    }
    return at_mod_root && iequals(name, "meta.ini");
}


std::atomic<bool> stats_enabled{false};

// Adds elapsed time to one counter when stats are enabled; free otherwise.
class StatsTimer {
public:
    explicit StatsTimer(std::atomic<uint64_t>* target)
        : target_(stats_enabled.load(std::memory_order_relaxed) ? target : nullptr) {
        if (target_) start_ = std::chrono::steady_clock::now();
    }
    ~StatsTimer() {
        if (!target_) return;
        const auto elapsed = std::chrono::steady_clock::now() - start_;
        target_->fetch_add(static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()),
            std::memory_order_relaxed);
    }
private:
    std::atomic<uint64_t>* target_;
    std::chrono::steady_clock::time_point start_;
};

void count(std::atomic<uint64_t>& counter) {
    if (stats_enabled.load(std::memory_order_relaxed))
        counter.fetch_add(1, std::memory_order_relaxed);
}

} // namespace

bool runtime_path_excluded(std::string_view path) {
    size_t start = 0;
    while (start < path.size()) {
        const size_t separator = path.find_first_of("/\\", start);
        const size_t end = separator == std::string_view::npos ? path.size() : separator;
        if (runtime_entry_excluded(path.substr(start, end - start))) return true;
        start = end + 1;
    }
    return false;
}

OverlayStats& overlay_stats() {
    static OverlayStats stats;
    return stats;
}

void set_overlay_stats_enabled(bool enabled) {
    stats_enabled.store(enabled, std::memory_order_relaxed);
}

bool overlay_stats_enabled() {
    return stats_enabled.load(std::memory_order_relaxed);
}

std::atomic<bool> phase_enabled{false};

void set_phase_stats_enabled(bool enabled) {
    phase_enabled.store(enabled, std::memory_order_relaxed);
}

bool phase_stats_enabled() {
    return phase_enabled.load(std::memory_order_relaxed);
}

// Listing cache for layers that do not change while the game runs (enabled mods and the

// Launch index of the layers that do not change while the game runs (enabled mods and the
// base game outside appdata). Built once by a parallel scan, then read under a shared lock.
// Overwrite and appdata stay live because the engine and the user write there.
struct IndexEntry {
    uint32_t layer = 0;
    bool directory = false;
    uint64_t size = 0;
    int64_t mtime = 0;
    std::string rel; // winning provider's spelling, '/' separated
};

struct LayerCache {
    std::shared_mutex mutex;
    std::vector<std::string> roots; // enabled mods in priority order, then the base game
    bool built = false;
    size_t directories = 0;
    // Lowercase logical paths -> highest-priority provider.
    std::unordered_map<std::string, IndexEntry> entries;
    // Lowercase directory -> its logical children (keys owned by `entries`).
    std::unordered_map<std::string, std::vector<const std::string*>> children;
    // Paths that are a file in one layer and a directory in another.
    std::unordered_set<std::string> conflicts;
    // Mod roots (priority order) with a top-level appdata/appdata_darwin entry. Live paths
    // walk only these: walking all mods per appdata lookup cost ~14 ms per directory.
    std::vector<std::string> live_mods;
};

namespace {

struct ScanItem {
    std::string rel;
    std::string lower;
    bool directory;
    uint64_t size;
    int64_t mtime;
};

bool is_live_name(const std::string& lower_first) {
    return lower_first == "appdata" || lower_first == "appdata_darwin";
}

struct DirId {
    dev_t dev;
    ino_t ino;
    bool operator==(const DirId& other) const { return dev == other.dev && ino == other.ino; }
};

class LayerScanner {
public:
    explicit LayerScanner(std::vector<ScanItem>& out, const std::atomic_bool* cancel = nullptr)
        : out_(out), cancel_(cancel) {}

    void scan(const std::string& root) {
        std::vector<DirId> ancestors;
        scan_dir(root, std::string(), std::string(), ancestors);
    }

private:
    std::vector<ScanItem>& out_;
    const std::atomic_bool* cancel_ = nullptr;

    bool cancelled() const {
        return cancel_ && cancel_->load(std::memory_order_relaxed);
    }

    void add(const std::string& parent_rel, const std::string& parent_lower, const std::string& name,
             bool directory, uint64_t size, int64_t mtime, const std::string& physical_dir,
             std::vector<DirId>& ancestors) {
        if (cancelled()) return;
        const bool at_root = parent_rel.empty();
        if (name == "." || name == ".." || is_excluded_entry(name, at_root)) return;
        ScanItem item;
        item.rel = at_root ? name : parent_rel + '/' + name;
        item.lower = at_root ? to_lower(name) : parent_lower + '/' + to_lower(name);
        item.directory = directory;
        item.size = size;
        item.mtime = mtime;
        out_.push_back(item);
        // Live roots are listed, never indexed below their first component.
        if (directory && !(at_root && is_live_name(to_lower(name))))
            scan_dir(physical_dir + '/' + name, item.rel, item.lower, ancestors);
    }

    // Symbolic links follow their target like a directory scan does; dangling links stay files.
    void add_link(const std::string& parent_rel, const std::string& parent_lower, const std::string& name,
                  const std::string& physical_dir, std::vector<DirId>& ancestors) {
        if (cancelled()) return;
        struct stat st {};
        if (stat((physical_dir + '/' + name).c_str(), &st) != 0) {
            add(parent_rel, parent_lower, name, false, 0, 0, physical_dir, ancestors);
            return;
        }
        add(parent_rel, parent_lower, name, S_ISDIR(st.st_mode), static_cast<uint64_t>(st.st_size),
            static_cast<int64_t>(st.st_mtime), physical_dir, ancestors);
    }

    void scan_dir(const std::string& physical, const std::string& rel, const std::string& lower,
                  std::vector<DirId>& ancestors) {
        if (cancelled()) return;
        const int fd = open(physical.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd < 0) return;
        struct stat dir_stat {};
        if (fstat(fd, &dir_stat) != 0) { close(fd); return; }
        const DirId id{dir_stat.st_dev, dir_stat.st_ino};
        // A symbolic link back into its own ancestry would otherwise never end.
        if (std::find(ancestors.begin(), ancestors.end(), id) != ancestors.end()) { close(fd); return; }
        ancestors.push_back(id);
        if (!scan_bulk(fd, physical, rel, lower, ancestors)) scan_readdir(physical, rel, lower, ancestors);
        close(fd);
        ancestors.pop_back();
    }

    // getattrlistbulk returns names, types, sizes and times for a whole directory in a few calls.
    bool scan_bulk(int fd, const std::string& physical, const std::string& rel, const std::string& lower,
                   std::vector<DirId>& ancestors) {
        attrlist request {};
        request.bitmapcount = ATTR_BIT_MAP_COUNT;
        request.commonattr = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME | ATTR_CMN_ERROR |
                             ATTR_CMN_OBJTYPE | ATTR_CMN_MODTIME;
        request.fileattr = ATTR_FILE_DATALENGTH;
        struct Found { std::string name; fsobj_type_t type; uint64_t size; int64_t mtime; };
        std::vector<Found> found;
        alignas(8) char buffer[64 * 1024];
        for (;;) {
            if (cancelled()) return true;
            const int count = getattrlistbulk(fd, &request, buffer, sizeof(buffer), 0);
            if (count < 0) {
                if (!found.empty() || errno != ENOTSUP) break;
                return false;
            }
            if (count == 0) break;
            const char* entry = buffer;
            for (int i = 0; i < count; ++i) {
                uint32_t length = 0;
                std::memcpy(&length, entry, sizeof(length));
                const char* field = entry + sizeof(uint32_t);
                attribute_set_t returned {};
                std::memcpy(&returned, field, sizeof(returned));
                field += sizeof(returned);
                uint32_t error = 0;
                if (returned.commonattr & ATTR_CMN_ERROR) {
                    std::memcpy(&error, field, sizeof(error));
                    field += sizeof(uint32_t);
                }
                Found item {};
                if (returned.commonattr & ATTR_CMN_NAME) {
                    attrreference_t name_ref {};
                    std::memcpy(&name_ref, field, sizeof(name_ref));
                    item.name.assign(field + name_ref.attr_dataoffset);
                    field += sizeof(attrreference_t);
                }
                if (returned.commonattr & ATTR_CMN_OBJTYPE) {
                    std::memcpy(&item.type, field, sizeof(item.type));
                    field += sizeof(fsobj_type_t);
                }
                if (returned.commonattr & ATTR_CMN_MODTIME) {
                    timespec time {};
                    std::memcpy(&time, field, sizeof(time));
                    item.mtime = time.tv_sec;
                    field += sizeof(timespec);
                }
                if (returned.fileattr & ATTR_FILE_DATALENGTH) {
                    off_t size = 0;
                    std::memcpy(&size, field, sizeof(size));
                    item.size = static_cast<uint64_t>(size);
                }
                if (!error && !item.name.empty()) found.push_back(std::move(item));
                entry += length;
            }
        }
        for (const auto& item : found) {
            if (cancelled()) return true;
            if (item.type == VLNK) add_link(rel, lower, item.name, physical, ancestors);
            else add(rel, lower, item.name, item.type == VDIR, item.size, item.mtime, physical, ancestors);
        }
        return true;
    }

    void scan_readdir(const std::string& physical, const std::string& rel, const std::string& lower,
                      std::vector<DirId>& ancestors) {
        if (cancelled()) return;
        DIR* dir = opendir(physical.c_str());
        if (!dir) return;
        std::vector<std::string> names;
        while (const dirent* entry = readdir(dir)) names.emplace_back(entry->d_name);
        closedir(dir);
        for (const auto& name : names) {
            if (cancelled()) return;
            add_link(rel, lower, name, physical, ancestors);
        }
    }
};

std::string parent_key(const std::string& key) {
    const size_t slash = key.rfind('/');
    return slash == std::string::npos ? std::string() : key.substr(0, slash);
}

std::string leaf_name(const std::string& rel) {
    const size_t slash = rel.rfind('/');
    return slash == std::string::npos ? rel : rel.substr(slash + 1);
}

// Scans every layer in parallel, then merges them by priority on one thread.
void build_index(LayerCache& cache, const ModScanProgress& progress, const std::atomic_bool* cancel = nullptr) {
    PhaseTimer index_build(&overlay_stats().index_build_ns);
    const auto is_cancelled = [cancel] {
        return cancel && cancel->load(std::memory_order_relaxed);
    };
    const auto clear_partial = [&] {
        cache.entries.clear();
        cache.children.clear();
        cache.conflicts.clear();
        cache.live_mods.clear();
        cache.directories = 0;
        cache.built = false;
    };
    const size_t layers = cache.roots.size();
    std::vector<std::vector<ScanItem>> scanned(layers);
    std::atomic<size_t> next{0};
    std::mutex progress_mutex;
    size_t mods_scanned = 0;
    const size_t mods_total = layers - 1; // The last layer is the game folder.
    std::chrono::steady_clock::time_point last_update;
    const size_t threads = std::max<size_t>(1, std::min<size_t>(8, std::thread::hardware_concurrency()));
    std::vector<std::thread> workers;
    for (size_t t = 0; t < std::min(threads, layers); ++t) {
        workers.emplace_back([&] {
            for (size_t layer; !is_cancelled() && (layer = next.fetch_add(1)) < layers;) {
                LayerScanner(scanned[layer], cancel).scan(cache.roots[layer]);
                if (progress && layer < mods_total && !is_cancelled()) {
                    std::lock_guard lock(progress_mutex);
                    const auto now = std::chrono::steady_clock::now();
                    if (++mods_scanned == mods_total || now - last_update >= std::chrono::milliseconds(33)) {
                        progress(leaf_name(cache.roots[layer]), mods_scanned, mods_total);
                        last_update = now;
                    }
                }
            }
        });
    }
    for (auto& worker : workers) worker.join();
    if (is_cancelled()) { clear_partial(); return; }
    if (progress) progress({}, 0, 0);

    clear_partial();
    for (size_t layer = 0; layer + 1 < layers; ++layer) {
        if (is_cancelled()) { clear_partial(); return; }
        for (const auto& item : scanned[layer])
            if (item.lower.find('/') == std::string::npos && is_live_name(item.lower)) {
                cache.live_mods.push_back(cache.roots[layer]);
                break;
            }
    }
    size_t total = 0;
    for (const auto& items : scanned) total += items.size();
    cache.entries.reserve(total);
    for (size_t layer = 0; layer < layers; ++layer) {
        if (is_cancelled()) { clear_partial(); return; }
        // Within one layer the first spelling of a case-insensitive name wins.
        for (auto& item : scanned[layer]) {
            const auto found = cache.entries.find(item.lower);
            if (found != cache.entries.end()) {
                if (found->second.directory != item.directory) cache.conflicts.insert(item.lower);
                continue;
            }
            IndexEntry entry;
            entry.layer = static_cast<uint32_t>(layer);
            entry.directory = item.directory;
            entry.size = item.size;
            entry.mtime = item.mtime;
            entry.rel = std::move(item.rel);
            const auto inserted = cache.entries.emplace(std::move(item.lower), std::move(entry)).first;
            cache.children[parent_key(inserted->first)].push_back(&inserted->first);
        }
        std::vector<ScanItem>().swap(scanned[layer]);
    }
    cache.directories = 1;
    for (const auto& entry : cache.entries)
        if (entry.second.directory) ++cache.directories;
    cache.built = true;
}

// Holds a shared lock on a built index, building it first when needed.
std::shared_lock<std::shared_mutex> read_index(LayerCache& cache, const ModScanProgress& progress = {},
                                               const std::atomic_bool* cancel = nullptr) {
    for (;;) {
        if (cancel && cancel->load(std::memory_order_relaxed)) return {};
        std::shared_lock<std::shared_mutex> shared(cache.mutex);
        if (cache.built) return shared;
        shared.unlock();
        std::unique_lock<std::shared_mutex> exclusive(cache.mutex);
        if (cancel && cancel->load(std::memory_order_relaxed)) return {};
        if (!cache.built) build_index(cache, progress, cancel);
        if (!cache.built) return {};
    }
}

// Mod layers a live (appdata) path can come from; every mod without an index.
std::vector<std::string> live_mod_roots(LayerCache* cache, const std::vector<std::string>& mods) {
    if (!cache) return mods;
    const auto lock = read_index(*cache);
    return cache->live_mods;
}

std::string index_physical(const LayerCache& cache, const IndexEntry& entry) {
    return cache.roots[entry.layer] + '/' + entry.rel;
}


// Relative path split once per request: lowercase keys plus the original spelling for the
// exclusion rules. `valid` is false when a component can never resolve.
struct RelParts {
    std::vector<std::string> lower;
    bool valid = true;
    bool empty = true;
};

RelParts split_rel(const fs::path& rel_path) {
    RelParts parts;
    if (rel_path.empty() || rel_path == ".") return parts;
    bool is_root = true;
    for (const auto& part : rel_path) {
        std::string comp = part.string();
        if (comp == "." || comp.empty()) continue;
        if (comp == "..") { parts.valid = false; return parts; }
        if (is_excluded_entry(comp, is_root)) { parts.valid = false; return parts; }
        parts.lower.push_back(to_lower(comp));
        is_root = false;
    }
    parts.empty = parts.lower.empty();
    return parts;
}

std::string provider_key(const RelParts& parts) {
    std::string key;
    for (const auto& part : parts.lower) {
        if (!key.empty()) key += '/';
        key += part;
    }
    return key;
}

bool is_live_path(const fs::path& rel) {
    if (rel.empty()) return false;
    const std::string first = to_lower(rel.begin()->string());
    return first == "appdata" || first == "appdata_darwin";
}

bool is_indexed_key(std::string_view key) {
    if (key.empty() || key.front() == '/' || key.front() == '.') return false;
    bool at_root = true;
    size_t start = 0;
    for (size_t i = 0; i <= key.size(); ++i) {
        if (i != key.size() && key[i] != '/') {
            if (key[i] == '\\' || (key[i] >= 'A' && key[i] <= 'Z')) return false;
            continue;
        }
        if (i == start) return false;
        const std::string_view comp = key.substr(start, i - start);
        if (comp == "." || comp == "..") return false;
        if (is_excluded_entry(comp, at_root)) return false;
        if (at_root && is_live_name(std::string(comp))) return false;
        at_root = false;
        start = i + 1;
    }
    return true;
}

bool try_indexed_key(std::string_view path, std::string_view root, std::string& key) {
    if (path.empty() || path.find('\\') != std::string_view::npos) return false;
    std::string_view rel;
    if (path.front() == '/') {
        if (root.empty() || path.size() <= root.size() || path[root.size()] != '/') return false;
        if (!iequals(path.substr(0, root.size()), root)) return false;
        rel = path.substr(root.size() + 1);
    } else {
        rel = path;
    }
    if (!is_indexed_key(rel)) return false;
    key.assign(rel);
    return true;
}

bool resolve_in_layer(
    const fs::path& layer_root,
    const fs::path& rel_path,
    fs::path& out_physical,
    bool& out_is_dir
) {
    std::error_code ec;
    fs::path curr = layer_root;

    if (rel_path.empty() || rel_path == ".") {
        if (fs::exists(curr)) {
            out_physical = curr;
            out_is_dir = fs::is_directory(curr);
            return true;
        }
        return false;
    }

    bool is_root = true;
    for (const auto& part : rel_path) {
        std::string comp = part.string();
        if (comp == "." || comp.empty()) continue;
        if (comp == "..") return false;

        if (is_excluded_entry(comp, is_root)) {
            return false;
        }

        if (!fs::is_directory(curr)) {
            return false;
        }

        bool found = false;
        fs::path next_curr;
        bool comp_is_dir = false;

        for (const auto& entry : fs::directory_iterator(curr, fs::directory_options::none)) {
            std::string fname = entry.path().filename().string();
            if (is_excluded_entry(fname, is_root)) {
                continue;
            }
            if (iequals(fname, comp)) {
                found = true;
                next_curr = entry.path();
                comp_is_dir = entry.is_directory();
                break;
            }
        }

        if (!found) {
            return false;
        }

        curr = next_curr;
        out_is_dir = comp_is_dir;
        is_root = false;
    }

    out_physical = curr;
    return true;
}

bool extract_relative_path(
    const std::string& input_path,
    const std::string& root_path,
    fs::path& rel_out,
    fs::path& logical_base_out
) {
    if (input_path.empty() || root_path.empty()) {
        return false;
    }

    fs::path p(input_path);
    fs::path root(root_path);

    if (p.is_absolute()) {
        fs::path norm_p = p.lexically_normal();
        fs::path norm_root = root.lexically_normal();

        auto [root_end, p_it] = std::mismatch(norm_root.begin(), norm_root.end(), norm_p.begin(), norm_p.end(), [](const fs::path& a, const fs::path& b) { return iequals(a.string(), b.string()); });
        if (root_end != norm_root.end()) {
            return false;
        }

        fs::path rel;
        for (; p_it != norm_p.end(); ++p_it) {
            rel /= *p_it;
        }
        rel_out = rel;
        logical_base_out = norm_p;
        return true;
    }

    fs::path norm_p = p.lexically_normal();
    for (const auto& part : norm_p) {
        if (part == "..") {
            return false;
        }
    }
    rel_out = norm_p;
    logical_base_out = (root.lexically_normal() / norm_p).lexically_normal();
    return true;
}

} // namespace

// Overwrite stays live: a lookup sees files the user or engine added during play. On a
// case-insensitive volume one lstat answers it; case-sensitive volumes walk the spelling.
static bool overwrite_find(const std::string& overwrite, bool case_sensitive, const fs::path& rel,
                           fs::path& out_physical, bool* out_is_dir) {
    if (case_sensitive) {
        bool is_dir = false;
        if (!resolve_in_layer(overwrite, rel, out_physical, is_dir)) return false;
        if (out_is_dir) *out_is_dir = is_dir;
        return true;
    }
    const std::string candidate = rel.empty() || rel == "." ? overwrite : overwrite + '/' + rel.generic_string();
    struct stat st {};
    int rc = 0;
    {
        PhaseTimer lstat_timer(&overlay_stats().overwrite_lstat_ns);
        rc = lstat(candidate.c_str(), &st);
    }
    if (phase_stats_enabled())
        overlay_stats().overwrite_lstat_calls.fetch_add(1, std::memory_order_relaxed);
    if (rc != 0) return false;
    if (out_is_dir) {
        struct stat target {};
        *out_is_dir = S_ISDIR(st.st_mode) || (S_ISLNK(st.st_mode) && stat(candidate.c_str(), &target) == 0 &&
                                              S_ISDIR(target.st_mode));
    }
    out_physical = candidate;
    return true;
}

static void fill_stat(Entry& entry) {
    struct stat st {};
    if (stat(entry.physical.c_str(), &st) != 0) return;
    entry.size = static_cast<uint64_t>(st.st_size);
    entry.mtime = static_cast<int64_t>(st.st_mtime);
    entry.has_stat = true;
}

// Uncached merge for live runtime paths (appdata), walking every layer as it is now.
static bool list_live(const std::string& overwrite, const std::vector<std::string>& mods,
                      const std::string& game_root, const fs::path& rel, std::vector<Entry>& out) {
    std::vector<std::pair<fs::path, bool>> layers;
    layers.emplace_back(overwrite, true);
    for (const auto& mod_path : mods) layers.emplace_back(mod_path, true);
    layers.emplace_back(game_root, false);

    std::vector<std::pair<fs::path, bool>> dirs;
    for (const auto& [layer_root, is_mod] : layers) {
        fs::path phys;
        bool is_dir = false;
        if (resolve_in_layer(layer_root, rel, phys, is_dir)) {
            if (!is_dir) throw std::runtime_error("MO2 directory is shadowed by a file: " + phys.string());
            dirs.emplace_back(phys, is_mod);
        }
    }
    std::unordered_map<std::string, size_t> merged;
    const bool at_root = rel.empty() || rel == ".";
    for (const auto& [dir, is_mod] : dirs) {
        for (const auto& item : fs::directory_iterator(dir, fs::directory_options::none)) {
            const std::string name = item.path().filename().string();
            if (is_excluded_entry(name, at_root && is_mod)) continue;
            const bool is_dir = item.is_directory();
            const std::string key = to_lower(name);
            const auto found = merged.find(key);
            if (found == merged.end()) {
                merged.emplace(key, out.size());
                out.push_back(Entry{name, (dir / name).string(), is_dir});
            } else if (out[found->second].directory != is_dir) {
                throw std::runtime_error("MO2 file/directory conflict at " + (dir / name).string());
            }
        }
    }
    return true;
}

ModOverlay::ModOverlay() = default;
ModOverlay::~ModOverlay() = default;


bool ModOverlay::load_mo2(
    const std::string& instance,
    const std::string& profile,
    const std::string& game_root,
    std::string& error
) {
    clear();
    error.clear();

    if (instance.empty()) {
        error = "Instance directory not specified";
        return false;
    }
    if (game_root.empty()) {
        error = "Game root directory not specified";
        return false;
    }

    std::error_code ec;
    fs::path inst_path = fs::absolute(instance).lexically_normal();
    if (!fs::exists(inst_path, ec) || !fs::is_directory(inst_path, ec)) {
        error = "Instance directory does not exist or is not a directory: " + instance;
        return false;
    }

    fs::path gr_path = fs::absolute(game_root).lexically_normal();
    if (!fs::exists(gr_path, ec) || !fs::is_directory(gr_path, ec)) {
        error = "Game root directory does not exist or is not a directory: " + game_root;
        return false;
    }

    if (fs::exists(gr_path / ".anomaly-flattener" / "manifest.json") ||
        fs::exists(gr_path / ".anomaly-flattener" / "inventory.sqlite3")) {
        error = "Direct MO2 loading needs the original game directory, not a flattened installation";
        return false;
    }

    MO2Installation installation;
    if (!read_mo2_installation(inst_path.string(), installation, error)) return false;
    ModList modlist;
    if (!read_mo2_modlist(installation, profile, modlist, error)) return false;
    const std::string effective_profile = profile.empty() ? installation.selected_profile : profile;
    const std::string overwrite_dir = installation.overwrite_directory;
    std::vector<std::string> enabled_mods;
    for (auto it = modlist.entries.rbegin(); it != modlist.entries.rend(); ++it)
        if (it->enabled) enabled_mods.push_back(it->directory);

    instance_ = inst_path.string();
    profile_ = effective_profile;
    game_root_ = gr_path.lexically_normal().string();
    mod_paths_ = std::move(enabled_mods);

    // Overwrite may not exist yet; new content files are created there on demand.
    overwrite_path_ = fs::path(overwrite_dir).lexically_normal().string();
    long case_sensitive = pathconf(overwrite_path_.c_str(), _PC_CASE_SENSITIVE);
    if (case_sensitive < 0) case_sensitive = pathconf(instance_.c_str(), _PC_CASE_SENSITIVE);
    overwrite_case_sensitive_ = case_sensitive != 0;
    finish_layers();
    return true;
}

bool ModOverlay::load_layers(const std::string& label, const std::vector<std::string>& layers,
    const std::string& live_top, const std::string& game_root, std::string& error) {
    clear();
    error.clear();
    std::error_code ec;
    const fs::path gr_path = fs::absolute(game_root).lexically_normal();
    if (game_root.empty() || !fs::is_directory(gr_path, ec)) {
        error = "Game root directory does not exist or is not a directory: " + game_root;
        return false;
    }
    if (live_top.empty()) {
        error = "Output mod not specified";
        return false;
    }
    for (const auto& layer : layers) {
        if (!fs::is_directory(layer, ec)) {
            error = "Source folder is not available: " + layer;
            return false;
        }
        mod_paths_.push_back(fs::absolute(layer).lexically_normal().string());
    }
    instance_ = label;
    profile_ = "editor project";
    game_root_ = gr_path.string();
    overwrite_path_ = fs::absolute(live_top).lexically_normal().string();
    const long case_sensitive = pathconf(overwrite_path_.c_str(), _PC_CASE_SENSITIVE);
    overwrite_case_sensitive_ = case_sensitive > 0;
    finish_layers();
    return true;
}

void ModOverlay::finish_layers() {
    std::error_code ec;
    // Resolve directory-root symlinks once, not on every relative Lua file access.
    physical_directory_roots_.clear();
    std::vector<std::string> directory_roots{overwrite_path_};
    directory_roots.insert(directory_roots.end(), mod_paths_.begin(), mod_paths_.end());
    directory_roots.push_back(game_root_);
    for (const auto& root : directory_roots) {
        const fs::path canonical_root = fs::weakly_canonical(root, ec);
        physical_directory_roots_.push_back(ec ? root : canonical_root.string());
        ec.clear();
    }
    cache_ = std::make_shared<LayerCache>();
    cache_->roots = mod_paths_;
    cache_->roots.push_back(game_root_);
    for (auto& root : cache_->roots)
        while (root.size() > 1 && root.back() == '/') root.pop_back();
    active_ = true;
}

bool ModOverlay::active() const {
    return active_;
}

const std::string& ModOverlay::profile() const {
    return profile_;
}

const std::string& ModOverlay::instance() const {
    return instance_;
}

const std::string& ModOverlay::game_root() const {
    return game_root_;
}

bool ModOverlay::manages(const std::string& path) const {
    fs::path relative, logical;
    return active_ && extract_relative_path(path, game_root_, relative, logical);
}

std::string ModOverlay::logical_directory(const std::string& physical) const {
    if (!active_) return physical;
    fs::path relative, logical;
    for (const auto& root : physical_directory_roots_)
        if (extract_relative_path(physical, root, relative, logical))
            return (fs::path(game_root_) / relative).lexically_normal().string();
    return physical;
}

std::string ModOverlay::write_path(const std::string& path) const {
    if (!active_) return path;
    count(overlay_stats().writes);
    fs::path rel, logical;
    if (!extract_relative_path(path, game_root_, rel, logical)) return path;
    const std::string existing = resolve(path);
    if (fs::exists(existing)) return existing;
    // The Anomaly plugin maps appdata onto the real game directory. Native runner
    // state likewise stays there, outside content-mod overwrite routing.
    const std::string key = to_lower(rel.generic_string());
    if (key == "appdata" || key.rfind("appdata/",0)==0 ||
        key == "appdata_darwin" || key.rfind("appdata_darwin/",0)==0)
        return logical.string();
    return (fs::path(overwrite_path_)/rel).string();
}

std::string ModOverlay::resolve_indexed(const std::string& key) const {
    if (!active_ || !cache_) return resolve(key);
    if (!is_indexed_key(key)) return resolve(key);

    OverlayStats& stats = overlay_stats();
    count(stats.resolves);
    const StatsTimer timer(&stats.resolve_ns);

    fs::path phys;
    const fs::path rel(key);
    if (overwrite_find(overwrite_path_, overwrite_case_sensitive_, rel, phys, nullptr)) {
        count(stats.overwrite_hits);
        return phys.string();
    }

    const auto lock = read_index(*cache_);
    const auto found = cache_->entries.find(key);
    if (found == cache_->entries.end()) {
        count(stats.missing);
        return game_root_ + '/' + key;
    }
    count(stats.cached);
    return index_physical(*cache_, found->second);
}

std::string ModOverlay::resolve(const std::string& path) const {
    if (!active_ || path.empty()) {
        return path;
    }

    if (cache_) {
        std::string key;
        if (try_indexed_key(path, game_root_, key))
            return resolve_indexed(key);
    }

    fs::path rel;
    fs::path logical_base;
    if (!extract_relative_path(path, game_root_, rel, logical_base)) {
        // Outside game_root: resolve unchanged
        return path;
    }

    if (rel.empty() || rel == ".") {
        return game_root_;
    }

    OverlayStats& stats = overlay_stats();
    count(stats.resolves);
    const StatsTimer timer(&stats.resolve_ns);

    // Excluded or escaping components never resolve in any layer.
    const RelParts parts = split_rel(rel);
    if (!parts.valid) {
        count(stats.missing);
        return {};
    }

    // Search order: Overwrite (highest) -> Enabled mods in modlist order -> Base (game_root)
    fs::path phys;
    if (overwrite_find(overwrite_path_, overwrite_case_sensitive_, rel, phys, nullptr)) {
        count(stats.overwrite_hits);
        return phys.string();
    }

    if (!cache_ || is_live_path(rel)) {
        count(stats.walked);
        bool is_dir = false;
        for (const auto& mod_path : live_mod_roots(cache_.get(), mod_paths_))
            if (resolve_in_layer(mod_path, rel, phys, is_dir)) return phys.string();
        if (resolve_in_layer(game_root_, rel, phys, is_dir)) return phys.string();
        count(stats.missing);
        return logical_base.string();
    }

    const auto lock = read_index(*cache_);
    const auto found = cache_->entries.find(provider_key(parts));
    if (found == cache_->entries.end()) {
        count(stats.missing);
        // Missing: returns logical base path
        return logical_base.string();
    }
    count(stats.cached);
    return index_physical(*cache_, found->second);
}

bool ModOverlay::list(const std::string& directory, std::vector<Entry>& out) const {
    out.clear();
    if (!active_ || directory.empty()) {
        return false;
    }

    fs::path rel;
    fs::path logical_base;
    if (!extract_relative_path(directory, game_root_, rel, logical_base)) {
        // Outside root: list returns false
        return false;
    }
    count(overlay_stats().lists);
    const StatsTimer timer(&overlay_stats().list_ns);

    const RelParts parts = split_rel(rel);
    if (!parts.valid) return true;
    if (!cache_ || is_live_path(rel)) {
        list_live(overwrite_path_, live_mod_roots(cache_.get(), mod_paths_), game_root_, rel, out);
    } else {
        // Overwrite changes during play and is listed live above the launch index.
        std::unordered_map<std::string, bool> overwrite_items;
        fs::path overwrite_dir;
        bool overwrite_is_dir = false;
        if (overwrite_find(overwrite_path_, overwrite_case_sensitive_, rel, overwrite_dir, &overwrite_is_dir)) {
            if (!overwrite_is_dir)
                throw std::runtime_error("MO2 directory is shadowed by a file: " + overwrite_dir.string());
            for (const auto& item : fs::directory_iterator(overwrite_dir, fs::directory_options::none)) {
                const std::string name = item.path().filename().string();
                if (is_excluded_entry(name, parts.empty)) continue;
                const bool is_dir = item.is_directory();
                if (!overwrite_items.emplace(to_lower(name), is_dir).second) continue;
                Entry entry{name, (overwrite_dir / name).string(), is_dir};
                fill_stat(entry);
                out.push_back(std::move(entry));
            }
        }

        const auto lock = read_index(*cache_);
        const std::string key = provider_key(parts);
        if (!key.empty()) {
            const auto self = cache_->entries.find(key);
            if (cache_->conflicts.count(key) || (self != cache_->entries.end() && !self->second.directory))
                throw std::runtime_error("MO2 directory is shadowed by a file: " +
                    (self != cache_->entries.end() ? index_physical(*cache_, self->second) : key));
        }
        const auto children = cache_->children.find(key);
        if (children != cache_->children.end()) {
            for (const std::string* child : children->second) {
                const IndexEntry& entry = cache_->entries.at(*child);
                const std::string physical = index_physical(*cache_, entry);
                const auto shadow = overwrite_items.find(leaf_name(*child));
                if (cache_->conflicts.count(*child) ||
                    (shadow != overwrite_items.end() && shadow->second != entry.directory))
                    throw std::runtime_error("MO2 file/directory conflict at " + physical);
                if (shadow != overwrite_items.end()) continue;
                out.push_back(Entry{leaf_name(entry.rel), physical, entry.directory,
                                    entry.size, entry.mtime, true});
            }
        }
    }

    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) {
        return a.name < b.name;
    });

    return true;
}

size_t ModOverlay::prewarm(const ModScanProgress& progress, const std::atomic_bool* cancel) const {
    if (!active_ || !cache_) return 0;
    const auto lock = read_index(*cache_, progress, cancel);
    if (!lock.owns_lock()) return 0;
    return cache_->directories;
}

void ModOverlay::invalidate_cache() const {
    if (!cache_) return;
    std::unique_lock<std::shared_mutex> lock(cache_->mutex);
    cache_->built = false;
    cache_->entries.clear();
    cache_->children.clear();
    cache_->conflicts.clear();
    cache_->directories = 0;
}


void ModOverlay::clear() {
    active_ = false;
    instance_.clear();
    profile_.clear();
    game_root_.clear();
    overwrite_path_.clear();
    overwrite_case_sensitive_ = false;
    mod_paths_.clear();
    physical_directory_roots_.clear();
    cache_.reset();
}

} // namespace xr_mod

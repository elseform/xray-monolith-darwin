#import <Foundation/Foundation.h>
#include "xr_shader_cache.h"
#include "launcher/xr_launcher_services.h"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <cstdio>
#include <cctype>
#include <map>
#include <set>
#include <sstream>
#include <spawn.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <libproc.h>
#include <mach-o/dyld.h>
#include <unistd.h>
extern char** environ;
namespace xr_shader_cache {
namespace {
namespace fs = std::filesystem;
constexpr const char* domain = "com.elseform.AnomalyDXMT";
std::string selected_fsgame;
int runtime_lock = -1; // Shared until exit, including engine shutdown.
void require(bool ok, const std::string& message) { if (!ok) throw std::runtime_error(message); }
std::string trim(std::string s) {
  auto start = s.find_first_not_of(" \t\r\n");
  if (start == std::string::npos) return {};
  return s.substr(start, s.find_last_not_of(" \t\r\n") - start + 1);
}
std::string user_cache() {
  char path[PATH_MAX]; size_t size = confstr(_CS_DARWIN_USER_CACHE_DIR, path, sizeof(path));
  require(size && size <= sizeof(path), "Cannot resolve Darwin user cache directory"); return path;
}
std::string executable() {
  uint32_t size = 0; _NSGetExecutablePath(nullptr, &size); std::vector<char> path(size);
  require(size && !_NSGetExecutablePath(path.data(), &size), "Cannot resolve executable"); return path.data();
}
bool other_game() {
  int bytes = proc_listpids(PROC_ALL_PIDS, 0, nullptr, 0);
  require(bytes > 0, "Cannot check for other native game processes");
  std::vector<pid_t> pids(bytes / sizeof(pid_t) + 128);
  bytes = proc_listpids(PROC_ALL_PIDS, 0, pids.data(), int(pids.size() * sizeof(pid_t)));
  require(bytes > 0, "Cannot check for other native game processes");
  for (size_t i = 0; i < size_t(bytes) / sizeof(pid_t); ++i) {
    if (!pids[i] || pids[i] == getpid()) continue;
    char path[PROC_PIDPATHINFO_MAXSIZE];
    if (proc_pidpath(pids[i], path, sizeof(path)) > 0 && fs::path(path).filename() == "AnomalyDXMT") return true;
  }
  return false;
}
int lock(bool exclusive) {
  auto root = fs::path(user_cache()) / domain;
  require(!fs::is_symlink(root), "Native cache root is a symlink"); fs::create_directories(root);
  int fd = open((root / "native-runtime.lock").c_str(), O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
  require(fd >= 0, "Cannot open native cache lock");
  if (flock(fd, (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB)) { close(fd); throw std::runtime_error("Another native game is using caches. Close it and retry."); }
  return fd;
}
void no_symlinks(const fs::path& path) {
  fs::path prefix;
  for (const auto& component : fs::absolute(path).lexically_normal()) {
    prefix /= component;
    // macOS /var and /tmp are system aliases. Targets use canonical parent roots.
    require(!fs::is_symlink(prefix), "Refusing symlink cache path: " + prefix.string());
  }
  if (fs::is_directory(path))
    for (const auto& e : fs::recursive_directory_iterator(path))
      require(!e.is_symlink(), "Refusing symlink cache entry: " + e.path().string());
}
bool database_name(const std::string& s) {
  if (s.rfind("shaders_", 0) != 0) return false;
  auto pos = s.find(".db", 8);
  if (pos == std::string::npos || pos == 8 || !std::all_of(s.begin()+8, s.begin()+pos, [](unsigned char c){ return std::isdigit(c); })) return false;
  auto suffix = s.substr(pos);
  return suffix == ".db" || suffix == ".db-wal" || suffix == ".db-shm" || suffix == ".db-lock" || suffix == ".db-journal";
}
} // namespace
std::vector<Target> targets(const std::string& game, const std::string& fsgame,
    const std::string& cache, const std::string& exe, const std::string& override_path, std::string& error) {
  try {
    auto root = fs::canonical(game);
    std::ifstream in(fsgame); require(bool(in), "Cannot read selected fsgame.ltx");
    std::map<std::string, std::pair<std::string, std::string>> aliases;
    std::string line;
    while (std::getline(in, line)) {
      line = trim(line.substr(0, line.find(';')));
      if (line.empty() || line[0] != '$') continue;
      auto eq = line.find('='); if (eq == std::string::npos) continue;
      std::string name = trim(line.substr(0, eq)); std::vector<std::string> fields;
      std::istringstream parts(line.substr(eq+1)); std::string part;
      while (std::getline(parts, part, '|')) fields.push_back(trim(part));
      if (fields.size() >= 3) aliases[name] = {fields[2], fields.size() >= 4 ? fields[3] : ""};
    }
    std::set<std::string> visiting;
    std::function<fs::path(std::string)> resolve = [&](std::string name) -> fs::path {
      if (name == "$fs_root$") return root;
      require(visiting.insert(name).second, "Cyclic fsgame path alias");
      auto found = aliases.find(name); require(found != aliases.end(), "Missing fsgame path alias: " + name);
      auto base = found->second.first; auto tail = found->second.second;
      std::replace(base.begin(), base.end(), '\\', '/'); std::replace(tail.begin(), tail.end(), '\\', '/');
      fs::path path = !base.empty() && base[0] == '$' ? resolve(base) : (fs::path(base).is_absolute() ? fs::path(base) : root / base);
      visiting.erase(name); return path / tail;
    };
    auto appdata = fs::weakly_canonical(resolve("$app_data_root$"));
    auto cacheRoot = fs::weakly_canonical(cache);
    auto dxmt = fs::path(override_path).is_absolute() ? fs::weakly_canonical(override_path) : cacheRoot / "dxmt" / fs::path(exe).filename();
    require(dxmt != dxmt.root_path(), "DXMT cache override cannot be the filesystem root");
    std::vector<Target> out{{(appdata / "shaders_cache/darwin/r4").string(), false}, {dxmt.string(), true}};
    out.push_back({(appdata / "texture_cache/darwin").string(), false});
    auto native = cacheRoot / domain;
    for (const char* name : {"com.apple.metal", "com.apple.metalfe", "com.apple.gpuarchiver"}) out.push_back({(native / name).string(), false});
    out.push_back({(cacheRoot / "dxmt" / fs::path(exe).filename() / "com.apple.metal").string(), false});
    out.push_back({(native / "launcher" / "conflicts").string(), false});
    out.push_back({(native / "launcher" / "saves").string(), false});
    error.clear(); return out;
  } catch (const std::exception& e) { error = e.what(); return {}; }
}
bool clear(const std::vector<Target>& entries, std::string& result) {
  bool ok = true; size_t removed = 0; result.clear();
  for (const auto& entry : entries) try {
    fs::path path(entry.path);
    require(path.is_absolute() && path != path.root_path(), "Invalid cache target");
    // Parent roots were canonicalized during resolution; never follow substituted links.
    if (!fs::exists(path) && !fs::is_symlink(path)) continue;
    if (entry.database_only) {
      // Only recognized DXMT-owned files; do not traverse a custom directory.
      fs::path prefix;
      for (const auto& component : path) { prefix /= component; require(!fs::is_symlink(prefix), "Refusing linked DXMT cache directory"); }
      auto pipelines = path / "pipelines-v1";
      if (fs::exists(pipelines) || fs::is_symlink(pipelines)) {
        no_symlinks(pipelines); removed += fs::remove_all(pipelines);
      }
      for (const auto& file : fs::directory_iterator(path)) if (database_name(file.path().filename().string())) {
        require(file.is_regular_file() && !file.is_symlink(), "Refusing non-file DXMT cache entry");
        require(fs::remove(file.path()), "Cannot remove DXMT cache entry"); ++removed;
      }
    } else {
      auto name = path.filename().string();
      auto parent = path.parent_path().filename().string();
      require(name == "com.apple.metal" || name == "com.apple.metalfe" || name == "com.apple.gpuarchiver" ||
              (name == "r4" && parent == "darwin" && path.parent_path().parent_path().filename() == "shaders_cache") ||
              (name == "darwin" && parent == "texture_cache") ||
              ((name == "conflicts" || name == "saves") && parent == "launcher" &&
               path.parent_path().parent_path().filename() == domain), "Unrecognized native cache target");
      no_symlinks(path); removed += fs::remove_all(path);
    }
  } catch (const std::exception& e) { ok = false; result += entry.path + ": " + e.what() + "\n"; }
  result = std::string(ok ? "Caches cleared. " : "Caches only partially cleared. ") + std::to_string(removed) + " entries removed.\n" + result;
  return ok;
}
void installation(int argc, char** argv) {
  selected_fsgame = (fs::current_path() / "fsgame.ltx").string();
  for (int i=1; i+1<argc; ++i) if (std::string(argv[i]) == "-fsltx") selected_fsgame = fs::absolute(argv[i+1]).string();
}
int startup(int argc, char** argv) {
  @autoreleasepool {
    if (argc != 3 || std::string(argv[1]) != "--clear-native-shader-cache") {
      try { runtime_lock = lock(false); } catch (const std::exception& e) { fprintf(stderr, "Shader cache lock: %s\n", e.what()); return 1; }
      return -1;
    }
    NSString* requestPath = @(argv[2]);
    NSDictionary* request = [NSDictionary dictionaryWithContentsOfFile:requestPath];
    std::string report; int guard = -1; bool ok = false;
    try {
      require(request && [request[@"parent"] intValue] > 1, "Invalid cache-clear request");
      pid_t parent = [request[@"parent"] intValue];
      for (int tries=0; !kill(parent, 0) && tries<200; ++tries) usleep(100000);
      require(kill(parent, 0) && errno == ESRCH, "Launcher did not exit; caches were retained");
      guard = lock(true); require(!other_game(), "Close other native game instances before clearing caches");
      std::vector<Target> entries;
      for (NSDictionary* entry in request[@"targets"]) entries.push_back({[entry[@"path"] fileSystemRepresentation], [entry[@"database"] boolValue]});
      require(!entries.empty(), "No cache targets in request");
      ok = clear(entries, report);
    } catch (const std::exception& e) { report = std::string("Caches were not fully cleared: ") + e.what(); }
    if (guard >= 0) close(guard);
    CFStringRef prefDomain = CFSTR("com.elseform.AnomalyDXMT");
    CFPreferencesSetAppValue(CFSTR("ShaderCacheClearResult"), (__bridge CFStringRef)@(report.c_str()), prefDomain);
    CFPreferencesSetAppValue(CFSTR("LauncherDebugAfterRestart"), kCFBooleanTrue, prefDomain);
    CFPreferencesAppSynchronize(prefDomain);
    [[NSFileManager defaultManager] removeItemAtPath:requestPath error:nil];
    NSString* bundle = request[@"bundle"];
    if (bundle.length) {
      std::vector<std::string> arguments{"open", "-n"};
      for (NSString* variable in request[@"metal_environment"]) {
        arguments.emplace_back("--env");
        arguments.emplace_back(variable.UTF8String);
      }
      arguments.emplace_back(bundle.fileSystemRepresentation);
      std::vector<char*> args;
      for (auto& argument : arguments) args.push_back(argument.data());
      args.push_back(nullptr);
      pid_t pid;
      if (posix_spawn(&pid, "/usr/bin/open", nullptr, nullptr, args.data(), environ))
        fprintf(stderr, "%s\n", report.c_str());
    }
    return ok ? 0 : 1;
  }
}
} // namespace xr_shader_cache
NSArray<NSDictionary*>* xr_shader_cache_locations(NSString* overridePath, NSString** error) {
  std::string failure;
  auto targets = xr_shader_cache::targets(std::filesystem::current_path().string(), xr_shader_cache::selected_fsgame,
      xr_shader_cache::user_cache(), xr_shader_cache::executable(), overridePath.UTF8String ?: "", failure);
  if (!failure.empty()) { if (error) *error = @(failure.c_str()); return nil; }
  NSMutableArray* result = [NSMutableArray new];
  for (auto& target : targets) [result addObject:@{@"path":@(target.path.c_str()), @"database":@(target.database_only)}];
  return result;
}
bool xr_shader_cache_restart(NSArray<NSDictionary*>* locations, NSString** error) {
  try {
    if (xr_shader_cache::other_game()) throw std::runtime_error("Close other native game instances before clearing caches.");
    auto file = std::string(NSTemporaryDirectory().fileSystemRepresentation) + "native-cache-clear-XXXXXX";
    std::vector<char> bytes(file.begin(), file.end()); bytes.push_back(0);
    int fd = mkstemp(bytes.data()); if (fd < 0) throw std::runtime_error("Cannot create cache-clear request"); close(fd);
    NSString* path = @(bytes.data());
    NSDictionary* request = @{@"parent":@(getpid()), @"bundle":NSBundle.mainBundle.bundlePath, @"targets":locations,
        @"metal_environment":relaunch_metal_environment()};
    NSError* writeError = nil;
    NSData* data = [NSPropertyListSerialization dataWithPropertyList:request format:NSPropertyListXMLFormat_v1_0 options:0 error:&writeError];
    if (!data || ![data writeToFile:path options:0 error:&writeError]) { unlink(bytes.data()); throw std::runtime_error("Cannot write cache-clear request"); }
    auto exe = xr_shader_cache::executable();
    char* args[] = {exe.data(), const_cast<char*>("--clear-native-shader-cache"), bytes.data(), nullptr};
    if (spawn_with_startup_environment(exe.c_str(), args)) { unlink(bytes.data()); throw std::runtime_error("Cannot start cache-clear helper"); }
    return true;
  } catch (const std::exception& e) { if (error) *error = @(e.what()); return false; }
}

#include "mod_runtime.h"
#include "mod_lfs.h"
#include "../DarwinEnv.h"
#include <memory>
#include "../../xr_save_path.h"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <cstdio>
#include <atomic>
#include <chrono>
#if defined(__APPLE__)
#include <sys/resource.h>
#endif
void Msg(const char* format, ...);
namespace {
 xr_mod::ModOverlay view;
 xr_mod_prepare_runner prepare_runner = nullptr;
 std::string prepared_identity;
 // DARWIN_DEBUG: which runtime adapter asked for a read, and per-frame peaks.
 enum class ReadSource { engine, lua_io, lua_dir };
 thread_local ReadSource read_source = ReadSource::engine;
 struct ReadScope {
  ReadSource previous;
  explicit ReadScope(ReadSource source) : previous(read_source) { read_source = source; }
  ~ReadScope() { read_source = previous; }
 };
 std::atomic<uint64_t> source_reads[3];
 uint64_t frame_resolves_seen = 0;
 uint64_t frame_peak = 0;
 std::chrono::steady_clock::time_point last_play_report;
 uint64_t take(std::atomic<uint64_t>& counter) { return counter.exchange(0, std::memory_order_relaxed); }
 // Relative Lua paths follow the process cwd, even when chdir selected a mod provider.
 std::string lua_logical_path(const char* input) {
  std::string native = input;
  std::replace(native.begin(), native.end(), '\\', '/');
  const std::filesystem::path path(native);
  if (path.is_absolute()) return path.lexically_normal().string();
  const auto cwd = view.logical_directory(std::filesystem::current_path().string());
  return (std::filesystem::path(cwd) / path).lexically_normal().string();
 }
}
void xr_mod_set_prepare_runner(xr_mod_prepare_runner runner) { prepare_runner = runner; }
const xr_mod::ModOverlay& xr_mod_overlay() { return view; }
namespace {
std::string preparation_identity(const std::string& root) {
 const char* instance = std::getenv("DARWIN_MO2_INSTANCE");
 const char* profile = std::getenv("DARWIN_MO2_PROFILE");
 std::error_code ec;
 const auto canonical=std::filesystem::weakly_canonical(root,ec);
 return (ec ? std::filesystem::path(root).lexically_normal().string() : canonical.string()) + "\n" +
     (instance ? instance : "") + "\n" + (profile ? profile : "");
}
struct EditorOutput {
 std::string game;
 std::string mod;
 std::string project;
 std::vector<std::string> layers;
};
EditorOutput editor_output;
std::string lower_ascii(std::string value) {
 for (char& c : value) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
 return value;
}
std::string slashed(std::string value) {
 std::replace(value.begin(), value.end(), '\\', '/');
 return value;
}
bool path_inside(const std::string& path, const std::string& root, std::string& rest) {
 const std::string folded_path = lower_ascii(slashed(path));
 std::string folded_root = lower_ascii(slashed(root));
 while (!folded_root.empty() && folded_root.back() == '/') folded_root.pop_back();
 if (folded_root.empty()) return false;
 if (folded_path == folded_root) { rest.clear(); return true; }
 const std::string prefix = folded_root + "/";
 if (folded_path.compare(0, prefix.size(), prefix) != 0) return false;
 rest = slashed(path).substr(prefix.size());
 return true;
}
bool prepare_view(const std::string& root, std::string& error, bool prewarm,
                  const xr_mod::ModScanProgress& progress = {}, const std::atomic_bool* cancel = nullptr) {
 view.clear(); error.clear();
 if (!editor_output.project.empty()) {
  try { return view.load_layers(editor_output.project, editor_output.layers, editor_output.mod, root, error); }
  catch (const std::exception& ex) { error = ex.what(); view.clear(); return false; }
 }
 const char* instance=std::getenv("DARWIN_MO2_INSTANCE");
 const char* profile=std::getenv("DARWIN_MO2_PROFILE");
 if(!instance || !*instance) {
  if(profile && *profile) { error="MO2 profile requires an MO2 instance folder"; return false; }
  return true;
 }
 try {
  if (!view.load_mo2(instance,profile?profile:"",root,error)) return false;
  const bool vfs=darwin_env::debug();
  xr_mod::set_overlay_stats_enabled(vfs);
  if (vfs) xr_mod::set_phase_stats_enabled(true);
  if (prewarm) {
   const size_t directories=view.prewarm(progress, cancel);
   if (cancel && cancel->load(std::memory_order_relaxed)) { view.clear(); return false; }
   std::fprintf(stderr,"Mod cache: prepared %zu content directories before engine scanning\n",directories);
  }
  return true;
 } catch(const std::exception& ex) { error=ex.what(); view.clear(); return false; }
}
}
bool xr_mod_prepare_for_launch(const std::string& root, std::string& error,
 const xr_mod::ModScanProgress& progress, const std::atomic_bool* cancel) {
 prepared_identity.clear();
 if (!prepare_view(root,error,true,progress,cancel)) return false;
 prepared_identity=preparation_identity(root);
 return true;
}
void xr_mod_reset_prepared() {
 prepared_identity.clear();
 view.clear();
}
bool xr_mod_initialize_from_mo2(const std::string& root, std::string& error) {
 const std::string identity=std::move(prepared_identity);
 prepared_identity.clear();
 if (!identity.empty() && identity==preparation_identity(root)) { error.clear(); xr_mod_stats_report("prewarm"); return true; }
 const auto prepare=[&] { return prepare_view(root,error,prepare_runner!=nullptr); };
 const bool result = prepare_runner ? prepare_runner(prepare) : prepare();
 if (result && prepare_runner) xr_mod_stats_report("prewarm");
 return result;
}

void xr_mod_stats_report(const char* phase) {
 if (!xr_mod::overlay_stats_enabled()) return;
 auto& stats = xr_mod::overlay_stats();
 const uint64_t resolves = take(stats.resolves);
 const double resolve_ms = take(stats.resolve_ns) / 1e6;
 const uint64_t lists = take(stats.lists);
 const double list_ms = take(stats.list_ns) / 1e6;
 double peak_rss_mb = 0;
#if defined(__APPLE__)
 struct rusage usage {};
 if (getrusage(RUSAGE_SELF, &usage) == 0)
  peak_rss_mb = usage.ru_maxrss / (1024.0 * 1024.0);
#endif
 Msg("VFS stats [%s]: resolve %llu (%.1f ms, %.2f us avg; overwrite %llu, cached %llu, "
  "walked %llu, missing %llu; engine %llu, lua io %llu, lua dir %llu), list %llu (%.1f ms), "
  "write %llu, frame peak %llu, peak RSS %.1f MB",
  phase, (unsigned long long)resolves, resolve_ms, resolves ? resolve_ms * 1000.0 / resolves : 0.0,
  (unsigned long long)take(stats.overwrite_hits), (unsigned long long)take(stats.cached),
  (unsigned long long)take(stats.walked), (unsigned long long)take(stats.missing),
  (unsigned long long)take(source_reads[0]), (unsigned long long)take(source_reads[1]),
  (unsigned long long)take(source_reads[2]), (unsigned long long)lists, list_ms,
  (unsigned long long)take(stats.writes), (unsigned long long)frame_peak, peak_rss_mb);
 if (xr_mod::phase_stats_enabled()) {
  const uint64_t read_calls = take(stats.read_path_calls);
  const double read_ms = take(stats.read_path_ns) / 1e6;
  const uint64_t lstat_calls = take(stats.overwrite_lstat_calls);
  const double lstat_ms = take(stats.overwrite_lstat_ns) / 1e6;
  const double index_ms = take(stats.index_build_ns) / 1e6;
  const double fs_init_ms = take(stats.fs_init_ns) / 1e6;
  const double find_ms = take(stats.register_find_insert_ns) / 1e6;
  const double exist_ms = take(stats.register_exist_ns) / 1e6;
  const double archive_ms = take(stats.archive_open_ns) / 1e6;
  char startup[192] = "";
  if (index_ms + fs_init_ms + find_ms + exist_ms + archive_ms > 0.05)
   std::snprintf(startup, sizeof(startup),
    ", index %.1f ms, fs init %.1f ms, find+insert %.1f ms, exist %.1f ms, archive %.1f ms",
    index_ms, fs_init_ms, find_ms, exist_ms, archive_ms);
  Msg("VFS phase [%s]: read_path %llu (%.1f ms), overwrite lstat %llu (%.1f ms)%s",
   phase, (unsigned long long)read_calls, read_ms, (unsigned long long)lstat_calls, lstat_ms, startup);
 }
 frame_resolves_seen = 0;
 frame_peak = 0;
 last_play_report = std::chrono::steady_clock::now();
}
void xr_mod_stats_frame() {
 if (!xr_mod::overlay_stats_enabled()) return;
 const uint64_t total = xr_mod::overlay_stats().resolves.load(std::memory_order_relaxed);
 frame_peak = std::max(frame_peak, total - frame_resolves_seen);
 frame_resolves_seen = total;
 if (std::chrono::steady_clock::now() - last_play_report >= std::chrono::seconds(60))
  xr_mod_stats_report("play 60s");
}
bool xr_editor_owns_path(const char* path) {
 if (!xr_editor_output_active() || !path || !path[0]) return false;
 std::string rest;
 return path_inside(slashed(path), editor_output.mod, rest) || path_inside(slashed(path), editor_output.project, rest);
}
bool xr_editor_output_active() { return !editor_output.mod.empty(); }
const std::string& xr_editor_output_root() { return editor_output.mod; }
const std::string& xr_editor_project_root() { return editor_output.project; }
std::string xr_editor_mapped_path(const char* logical) {
 if (!xr_editor_output_active() || !logical || !logical[0]) return {};
 const std::string native = slashed(logical);
 std::string rest;
 if (path_inside(native, editor_output.mod, rest) || path_inside(native, editor_output.project, rest)) return native;
 const std::filesystem::path project(editor_output.project);
 if (path_inside(native, editor_output.game, rest)) {
  if (rest == "gamedata" || rest.rfind("gamedata/", 0) == 0)
   return (std::filesystem::path(editor_output.mod) / rest).generic_string();
  if (rest == "rawdata" || rest.rfind("rawdata/", 0) == 0)
   return (project / rest).generic_string();
  if (rest.empty()) return (project / "editor").generic_string();
  return (project / "editor" / rest).generic_string();
 }
 if (!std::filesystem::path(native).is_absolute())
  return (project / "editor" / native).generic_string();
 return {};
}
std::string xr_editor_game_relative(const char* physical) {
 if (!xr_editor_output_active() || !physical || !physical[0]) return {};
 const std::string native = slashed(physical);
 std::string rest;
 if (path_inside(native, editor_output.mod, rest)) return rest;
 if (path_inside(native, editor_output.project, rest))
  return rest == "rawdata" || rest.rfind("rawdata/", 0) == 0 ? rest : std::string();
 const std::string logical = slashed(view.logical_directory(native));
 return path_inside(logical, editor_output.game, rest) ? rest : std::string();
}
bool xr_editor_set_project(const char* game_root, const char* project_root, const char* output_mod,
 const std::vector<std::string>& layers, std::string& error) {
 error.clear();
 editor_output = {};
 if (!game_root || !game_root[0] || !project_root || !project_root[0] || !output_mod || !output_mod[0]) {
  error = "Editors need the Anomaly folder, a project and an output mod";
  return false;
 }
 std::error_code ec;
 const auto game = std::filesystem::weakly_canonical(game_root, ec);
 if (ec || !std::filesystem::is_directory(game)) { error = "Anomaly folder is not a directory"; return false; }
 const auto project = std::filesystem::weakly_canonical(project_root, ec);
 if (ec || !std::filesystem::is_directory(project)) { error = "Project folder is not a directory"; return false; }
 std::filesystem::create_directories(output_mod, ec);
 if (ec) { error = "Cannot create the output mod"; return false; }
 const auto mod = std::filesystem::weakly_canonical(output_mod, ec);
 if (ec || !std::filesystem::is_directory(mod)) { error = "Output mod is not a directory"; return false; }
 std::string rest;
 for (const auto& folder : {mod, project}) {
  if (path_inside(folder.generic_string(), game.generic_string(), rest) ||
      path_inside(game.generic_string(), folder.generic_string(), rest)) {
   error = "Project and output mod must sit outside the Anomaly folder";
   return false;
  }
 }
 std::filesystem::create_directories(mod / "gamedata", ec);
 for (const char* folder : {"rawdata", "editor/temp", "editor/themes", "editor/cache"})
  std::filesystem::create_directories(project / folder, ec);
 editor_output.game = game.generic_string();
 editor_output.mod = mod.generic_string();
 editor_output.project = project.generic_string();
 editor_output.layers = layers;
 return true;
}
std::string xr_mod_read_path(const char* logical) {
 xr_mod::PhaseTimer timer(&xr_mod::overlay_stats().read_path_ns);
 if (xr_mod::phase_stats_enabled())
  xr_mod::overlay_stats().read_path_calls.fetch_add(1, std::memory_order_relaxed);
 std::string native=logical?logical:"";
 std::replace(native.begin(),native.end(),'\\','/');
 // Savedgame names cross CP1251 -> UTF-8 in the existing OS boundary, once.
 // The runner's save directory is physical state, not a content-mod mount.
 if (xr_save_path_suffix(native.c_str())) return native;
 if (xr_editor_output_active()) {
  const std::string mapped = xr_editor_mapped_path(native.c_str());
  std::error_code exists_error;
  if (!mapped.empty() && std::filesystem::is_regular_file(mapped, exists_error)) return mapped;
 }
 if (view.active() && xr_mod::overlay_stats_enabled())
  source_reads[static_cast<int>(read_source)].fetch_add(1, std::memory_order_relaxed);
 return view.active()?view.resolve(native):native;
}
std::string xr_mod_write_path(const char* logical, bool create_parents) {
 std::string native=logical?logical:"";
 std::replace(native.begin(),native.end(),'\\','/');
 if (xr_editor_output_active()) {
  const std::string mapped = xr_editor_mapped_path(native.c_str());
  if (!mapped.empty()) {
   if (create_parents) {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(mapped).parent_path(), ec);
   }
   return mapped;
  }
 }
 if(!view.active() || xr_save_path_suffix(native.c_str()))return logical?logical:"";
 const std::string result=view.write_path(native);
 if(create_parents && view.manages(native))std::filesystem::create_directories(std::filesystem::path(result).parent_path());
 return result;
}
// Bound through LuaJIT's optional hook; standalone LuaJIT does not link the engine.
// This physical view deliberately never exposes archive members to native Lua IO.
extern "C" __attribute__((visibility("default"))) int xr_mod_translate_path(char* out, size_t capacity, const char* path, const char* mode) {
 if(!view.active())return 0;
 try {
  const bool writes = mode && (mode[0] != 'r' || std::strchr(mode,'+'));
  const bool creates = mode && (mode[0] == 'w' || mode[0] == 'a');
  const std::string logical = lua_logical_path(path);
  const ReadScope scope(ReadSource::lua_io);
  const std::string resolved=writes?xr_mod_write_path(logical.c_str(),creates):xr_mod_read_path(logical.c_str());
  if(resolved.size()>=capacity) { errno=ENAMETOOLONG; if(capacity)out[0]=0; return -1; }
  std::memcpy(out,resolved.c_str(),resolved.size()+1);return 1;
 } catch(...) { errno=EIO;if(capacity)out[0]=0;return -1; }
}

namespace {
struct LuaDirectory {
 std::vector<xr_mod::Entry> entries;
 size_t index = 0;
};
}
extern "C" int xr_mod_dir_open(const char* path, void** directory) {
 *directory = nullptr;
 if (!view.active()) return 0;
 try {
  const std::string logical = lua_logical_path(path);
  if (xr_save_path_suffix(logical.c_str()) || !view.manages(logical)) return 0;
  const ReadScope scope(ReadSource::lua_dir);
  const std::string physical = xr_mod_read_path(logical.c_str());
  std::error_code error;
  const auto status = std::filesystem::status(physical, error);
  if (error) { errno = error.value(); return -1; }
  if (!std::filesystem::exists(status)) { errno = ENOENT; return -1; }
  if (!std::filesystem::is_directory(status)) { errno = ENOTDIR; return -1; }
  auto result = std::make_unique<LuaDirectory>();
  if (!view.list(logical, result->entries)) { errno = EIO; return -1; }
  *directory = result.release();
  return 1;
 } catch (...) { errno = EIO; return -1; }
}
extern "C" const char* xr_mod_dir_next(void* directory) {
 auto* cursor = static_cast<LuaDirectory*>(directory);
 const size_t index = cursor->index++;
 if (index == 0) return ".";
 if (index == 1) return "..";
 return index - 2 < cursor->entries.size() ? cursor->entries[index - 2].name.c_str() : nullptr;
}
extern "C" void xr_mod_dir_close(void* directory) {
 delete static_cast<LuaDirectory*>(directory);
}

extern "C" int xr_mod_change_dir(const char* path) {
 if (!view.active()) return 0;
 try {
  const std::string logical = lua_logical_path(path);
  const ReadScope scope(ReadSource::lua_dir);
  const std::string physical = xr_mod_read_path(logical.c_str());
  std::error_code error;
  std::filesystem::current_path(physical, error);
  if (error) { errno = error.value(); return -1; }
  return 1;
 } catch (...) { errno = EIO; return -1; }
}
extern "C" char* xr_mod_current_dir(void) {
 try {
  const std::string physical = std::filesystem::current_path().string();
  const std::string logical = view.logical_directory(physical);
  char* result = static_cast<char*>(std::malloc(logical.size() + 1));
  if (!result) { errno = ENOMEM; return nullptr; }
  std::memcpy(result, logical.c_str(), logical.size() + 1);
  return result;
 } catch (...) { errno = EIO; return nullptr; }
}

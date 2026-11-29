#pragma once
#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>
namespace xr_mod {
struct InstallLimits {
  size_t files = 300000;
  uint64_t bytes = 32ull * 1024 * 1024 * 1024;
};
// Owns only the newly created temporary directory. Never removes published
// mods.
class PackageStage {
  std::filesystem::path root_;
  std::string input_, mods_;
  bool deferred_ = false;
  uintmax_t input_size_ = 0;
  std::filesystem::file_time_type input_time_;
  std::map<std::string, std::string> raw_paths_;
  bool unpack_impl(const std::string&, const std::string&, std::atomic_bool&,
                   std::string&, InstallLimits, std::function<void(size_t, uint64_t)>,
                   bool, const std::set<std::string>*);

public:
  PackageStage() = default;
  ~PackageStage();
  PackageStage(const PackageStage &) = delete;
  PackageStage &operator=(const PackageStage &) = delete;
  const std::filesystem::path &root() const { return root_; }
  bool unpack(const std::string &input, const std::string &mods,
              std::atomic_bool &cancel, std::string &error,
              InstallLimits limits = {},
              std::function<void(size_t, uint64_t)> progress = {});
  // Index paths and load installer metadata/previews, leaving payload files empty.
  bool prepare(const std::string& input, const std::string& mods,
               std::atomic_bool& cancel, std::string& error);
  bool materialize(const std::map<std::string, std::string>& mapping,
                   std::atomic_bool& cancel, std::string& error,
                   std::function<void(size_t, uint64_t)> progress = {});
  // destination-relative logical path -> package-relative source path; selected
  // mappings only.
  bool publish(const std::string &name,
               const std::map<std::string, std::string> &mapping,
               const std::string &mods, std::atomic_bool &cancel,
               std::string &error);
};
bool safe_package_path(const std::string &raw, std::string &normalized);
struct Layout {
  std::string simple_root, fomod;
  std::vector<std::string> subpackages;
  bool wizard = false;
};
Layout inspect_layout(const std::filesystem::path &root);
std::map<std::string, std::string>
map_subpackages(const std::filesystem::path &root,
                const std::vector<std::string> &selected, std::string &error);
struct ConflictStatus {
  size_t wins = 0, losses = 0;
  size_t eligible_files = 0;
  size_t surviving_files = 0;
  bool fully_shadowed = false;
  std::string warning;
  std::vector<std::string> peers;
};
struct ConflictLayer {
  std::string name, path;
  bool enabled;
};
struct ConflictInventory {
  struct Entry {
    std::string key;
    bool directory = false;
  };
  struct Layer {
    std::vector<Entry> entries;
    std::string warning;
  };
  struct Scripts {
    std::set<std::string> modules, targets;
    std::map<std::string, std::set<std::string>> target_sources;
  };
  std::map<std::string, Scripts> scripts;
  std::mutex mutex;
  std::map<std::string, Layer> layers;
};
struct ModContent { std::set<std::string> types; std::string warning; };
// Reuses the complete loose-file inventory, including disabled mods.
ModContent classify_mod_content(const std::string& path, std::atomic_bool& cancel,
                                std::shared_ptr<ConflictInventory> cache = {});
// Browses unique and hidden files without following nested links. Ignores
// matching names or relative paths, including the contents of matched folders.
struct ModFile { std::string relative; bool directory = false, linked = false; };
std::vector<ModFile> browse_mod_files(const std::string& root, std::atomic_bool& cancel,
                                     const std::vector<std::string>& ignore = {});
// Caller holds the profile mutation lock. Descriptor-relative rename refuses links
// at every component and never replaces an existing destination.
bool set_mod_file_hidden(const std::string& root, const std::string& relative,
                         bool hidden, std::string& error);
bool rename_mod_file(const std::string& root, const std::string& relative,
                     const std::string& destination, std::string& error);
// Stage with the same path checks, then call the system Trash implementation.
bool trash_mod_file(const std::string& root, const std::string& relative,
                    const std::function<bool(const std::string&)>& trash, std::string& error);
// Only gamedata/, db/ and appdata/ reach the game; other mod-root files
// (readmes, fomod/, gamma-entry.toml) never count as conflicts.
bool game_loaded(const std::string &key);
// Ignore patterns are case-insensitive fnmatch globs; a pattern without '/'
// matches the file name at any depth, otherwise the whole relative path.
bool conflict_ignored(const std::string &key,
                      const std::vector<std::string> &ignore);
std::vector<ConflictStatus>
scan_conflicts(const std::vector<ConflictLayer> &layers,
               const std::string &overwrite, const std::string &base,
               std::atomic_bool &cancel,
               std::shared_ptr<ConflictInventory> cache = {},
               const std::vector<std::string> &ignore = {});
// Overlapping files of one layer, for the details panel.
struct ConflictFile {
  std::string key, relative, path, winner; // winner: provider that wins when this loses
  bool wins = false;
  bool identical_to_winner = false;
  std::vector<std::string> others; // other providers, lowest priority first
  std::set<std::string> identical_others; // peers in others with identical content
};
std::vector<ConflictFile>
conflict_details(const std::vector<ConflictLayer> &layers, size_t index,
                 const std::string &overwrite, const std::string &base,
                 std::atomic_bool &cancel,
                 std::shared_ptr<ConflictInventory> cache = {},
                 const std::vector<std::string> &ignore = {});
// Lexical scan of loose gamedata/scripts and scripts packed in base or mod db archives
// for `module.member =` and `function module.member(` targeting another script
// module. Overlaps are hints: chained wrappers are common and are not proven conflicts.
struct ScriptPatches {
  // target -> enabled layer indexes in priority order (last wins)
  std::map<std::string, std::vector<size_t>> targets;
  // target -> exact base archive labels, for example
  // "anomaly - 00_modded_exes_gamedata.db0"
  std::map<std::string, std::vector<std::string>> base_providers;
  std::vector<size_t> shared; // per layer: targets also patched by another
};
ScriptPatches scan_script_patches(const std::vector<ConflictLayer> &layers,
                                  const std::string &base,
                                  std::atomic_bool &cancel,
                                  std::shared_ptr<ConflictInventory> cache = {});
} // namespace xr_mod

#include "mod_update.h"
#include <algorithm>
#include <cctype>
#include <fcntl.h>
#include <fstream>
#include <stdexcept>
#include <sys/clonefile.h>
#include <sys/stat.h>
#include <unistd.h>
namespace xr_mod {
namespace {
namespace fs = std::filesystem;
void require(bool ok, const std::string& message) { if (!ok) throw std::runtime_error(message); }
std::string lower(std::string s) { for (char& c : s) c = std::tolower((unsigned char)c); return s; }
bool child_name(const std::string& name) {
  std::string safe;
  return safe_package_path(name, safe) && safe == name && name.front() != '.' && name.find('/') == std::string::npos;
}
void real_directory(const fs::path& path) {
  require(fs::is_directory(fs::symlink_status(path)), "Expected a real directory: " + path.string());
}
void make_directory(const fs::path& path) {
  fs::create_directory(path); real_directory(path);
}
using Inventory = std::map<std::string, fs::file_type>;
Inventory inventory(const fs::path& root, bool links, std::atomic_bool& cancel) {
  real_directory(root);
  Inventory result;
  for (const auto& entry : fs::recursive_directory_iterator(root)) {
    require(!cancel, "Installation cancelled");
    auto type = entry.symlink_status().type();
    require(type == fs::file_type::regular || type == fs::file_type::directory ||
            (links && type == fs::file_type::symlink), "Unsupported link or special file: " + entry.path().string());
    result.emplace(entry.path().lexically_relative(root).generic_string(), type);
  }
  return result;
}
bool equal_file(const fs::path& a, const fs::path& b, std::atomic_bool& cancel) {
  if (fs::file_size(a) != fs::file_size(b)) return false;
  std::ifstream left(a, std::ios::binary), right(b, std::ios::binary);
  require(bool(left) && bool(right), "Cannot read snapshot for verification");
  char x[65536], y[65536];
  for (;;) {
    require(!cancel, "Installation cancelled");
    left.read(x, sizeof x); right.read(y, sizeof y);
    if (left.gcount() != right.gcount() || !std::equal(x, x + left.gcount(), y)) return false;
    if (left.eof() && right.eof()) return true;
    require(bool(left) && bool(right), "Snapshot verification read failed");
  }
}
void verify_tree(const fs::path& source, const fs::path& copy, bool links, std::atomic_bool& cancel) {
  auto files = inventory(source, links, cancel);
  require(files == inventory(copy, links, cancel), "Snapshot directory inventory changed");
  for (const auto& file : files) {
    if (file.second == fs::file_type::regular)
      require(equal_file(source/file.first, copy/file.first, cancel), "Snapshot content changed: " + file.first);
    if (file.second == fs::file_type::symlink)
      require(fs::read_symlink(source/file.first) == fs::read_symlink(copy/file.first), "Snapshot link changed");
  }
  require(files == inventory(source, links, cancel), "Source changed during verification");
}
void merge_tree(const fs::path& old, const fs::path& incoming, const fs::path& result,
                std::atomic_bool& cancel) {
  auto existing = inventory(old, true, cancel), added = inventory(incoming, false, cancel);
  std::map<std::string, std::pair<std::string, fs::file_type>> names;
  for (const auto& entry : existing)
    require(names.emplace(lower(entry.first), entry).second, "Ambiguous case matches in installed mod");
  std::set<std::string> incomingNames;
  for (const auto& entry : added) {
    require(incomingNames.insert(lower(entry.first)).second, "Ambiguous case matches in package");
    auto found = names.find(lower(entry.first));
    if (found != names.end()) {
      require(found->second.first == entry.first, "Merge refuses differently cased paths: " + entry.first);
      require(found->second.second == entry.second, "Merge refuses file/directory or link collisions: " + entry.first);
    }
  }
  copy_mod_tree_verified(old.string(), result.string(), cancel, true);
  for (const auto& entry : added) {
    require(!cancel, "Installation cancelled");
    auto destination = result / entry.first;
    if (entry.second == fs::file_type::directory) fs::create_directory(destination);
    else fs::copy_file(incoming / entry.first, destination, fs::copy_options::overwrite_existing);
  }
  // Verify overwritten and new incoming bytes; the retained old bytes were verified above.
  for (const auto& entry : added) if (entry.second == fs::file_type::regular)
    require(equal_file(incoming / entry.first, result / entry.first, cancel), "Merged file verification failed");
}
uint64_t identity(const fs::path& path) {
  struct stat st;
  require(lstat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode), "Transaction folder missing or changed");
  return st.st_ino;
}
void flush_directory(const fs::path& path) {
  int fd = open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
  require(fd >= 0, "Cannot open transaction directory");
  bool ok = fsync(fd) == 0; close(fd); require(ok, "Cannot flush transaction directory");
}
void finish_transaction(const fs::path& live, const fs::path& slot) {
  auto transaction = slot / "transaction";
  if (!fs::exists(transaction)) return;
  real_directory(transaction);
  uint64_t before = 0, incoming = 0, snapshot = 0;
  std::ifstream journal(transaction / "journal"); journal >> before >> incoming >> snapshot;
  require(bool(journal) && before && incoming && snapshot, "Invalid retained-version transaction journal");
  auto current = identity(live);
  if (current == incoming) {
    auto previous = slot / "previous";
    if (!fs::exists(previous)) fs::rename(transaction / "snapshot", previous);
    else if (identity(previous) != snapshot) {
      require(identity(transaction / "snapshot") == snapshot, "Recovery snapshot changed");
      require(renamex_np((transaction / "snapshot").c_str(), previous.c_str(), RENAME_SWAP) == 0,
              "Cannot publish previous version");
    }
    require(identity(previous) == snapshot, "Retained snapshot publication failed");
    flush_directory(slot);
  } else require(current == before, "Mod changed during interrupted publication; retain transaction for manual recovery");
  fs::remove_all(transaction);
  flush_directory(slot);
}
// Candidate is already complete. The journal identifies which atomic swap happened,
// so recovery is idempotent even if interrupted while promoting the snapshot.
void publish_retained(const fs::path& candidate, const std::string& name,
                      ProfileDocument& doc, const ProfileMutationLock& guard,
                      std::atomic_bool& cancel) {
  require(guard.owns(doc), "Publication requires the mutation lock");
  auto mods = fs::path(doc.installation().mods_directory), live = mods / name;
  real_directory(live);
  make_directory(mods / ".native-mod-backups");
  auto slot = mods / ".native-mod-backups" / name;
  make_directory(slot); finish_transaction(live, slot);
  auto preparing = slot / "preparing";
  if (fs::exists(preparing)) { real_directory(preparing); fs::remove_all(preparing); }
  fs::create_directory(preparing);
  bool journaled = false;
  try {
    copy_mod_tree_verified(live.string(), (preparing / "snapshot").string(), cancel, true);
    copy_mod_tree_verified(candidate.string(), (preparing / "current").string(), cancel, true);
    std::string error;
    require(!cancel && doc.unchanged(error), cancel ? "Installation cancelled" : error);
    verify_tree(live, preparing / "snapshot", true, cancel);
    uint64_t before = identity(live), incoming = identity(preparing / "current"), snapshot = identity(preparing / "snapshot");
    {
      std::ofstream out(preparing / "journal"); out << before << ' ' << incoming << ' ' << snapshot << '\n';
      out.flush(); require(bool(out), "Cannot write retained-version journal");
    }
    int journal = open((preparing / "journal").c_str(), O_RDONLY | O_NOFOLLOW);
    require(journal >= 0, "Cannot open retained-version journal");
    bool flushed = fsync(journal) == 0; close(journal); require(flushed, "Cannot flush retained-version journal");
    flush_directory(preparing);
    require(!cancel && doc.unchanged(error), cancel ? "Installation cancelled" : error);
    fs::rename(preparing, slot / "transaction"); journaled = true; flush_directory(slot);
    require(!cancel && doc.unchanged(error), cancel ? "Installation cancelled" : error);
    require(identity(live) == before, "Mod changed before publication");
    require(renamex_np((slot / "transaction/current").c_str(), live.c_str(), RENAME_SWAP) == 0,
            "Cannot atomically publish mod version");
    flush_directory(mods);
    finish_transaction(live, slot);
  } catch (...) {
    if (!journaled) { std::error_code ignored; fs::remove_all(preparing, ignored); }
    throw;
  }
}
} // namespace
void copy_mod_tree_verified(const std::string& source, const std::string& destination,
                            std::atomic_bool& cancel, bool allow_links) {
  fs::path from(source), to(destination);
  auto files = inventory(from, allow_links, cancel);
  require(!fs::exists(to) && !fs::is_symlink(to), "Copy destination already exists");
  fs::create_directory(to);
  for (const auto& file : files) {
    require(!cancel, "Installation cancelled");
    auto src = from / file.first, dst = to / file.first;
    if (file.second == fs::file_type::directory) fs::create_directory(dst);
    else if (file.second == fs::file_type::symlink) fs::copy_symlink(src, dst);
    else {
      if (clonefile(src.c_str(), dst.c_str(), CLONE_NOFOLLOW) != 0) fs::copy_file(src, dst);
      fs::permissions(dst, fs::status(src).permissions());
    }
  }
  verify_tree(from, to, allow_links, cancel);
}
std::vector<std::string> find_update_candidates(
    const std::string& proposed, const std::string& mods, std::atomic_bool& cancel) {
  std::vector<std::string> result;
  const auto wanted = lower(proposed);
  for (const auto& entry : fs::directory_iterator(mods)) {
    if (cancel) return {};
    const auto name = entry.path().filename().string();
    if (child_name(name) && lower(name) == wanted && entry.is_directory()) result.push_back(name);
  }
  std::sort(result.begin(), result.end());
  return result;
}
bool recover_mod_updates(ProfileDocument& doc, const ProfileMutationLock& guard, std::string& error) {
  try {
    require(guard.owns(doc), "Recovery requires the mutation lock");
    auto mods = fs::path(doc.installation().mods_directory), backups = mods / ".native-mod-backups";
    if (!fs::exists(backups)) return true;
    real_directory(backups);
    for (const auto& entry : fs::directory_iterator(backups)) {
      auto name = entry.path().filename().string();
      if (!name.empty() && name.front() == '.') continue;
      require(child_name(name), "Invalid recovery folder");
      real_directory(entry.path()); finish_transaction(mods / name, entry.path());
      auto preparing = entry.path() / "preparing";
      if (fs::exists(preparing)) { real_directory(preparing); fs::remove_all(preparing); }
    }
    error.clear(); return true;
  } catch (const std::exception& e) { error = e.what(); return false; }
}
bool has_previous_mod_version(const std::string& mods, const std::string& name) {
  if (!child_name(name)) return false;
  std::error_code ec;
  auto path = fs::path(mods) / ".native-mod-backups" / name / "previous";
  return fs::is_directory(fs::symlink_status(path, ec));
}
bool restore_mod_version(const std::string& name, ProfileDocument& doc, const ProfileMutationLock& guard,
                         std::atomic_bool& cancel, std::string& error) {
  try {
    require(child_name(name) && guard.owns(doc), "Invalid restore target or mutation lock");
    require(recover_mod_updates(doc, guard, error), error);
    auto previous = fs::path(doc.installation().mods_directory) / ".native-mod-backups" / name / "previous";
    real_directory(previous);
    publish_retained(previous, name, doc, guard, cancel);
    error.clear(); return true;
  } catch (const std::exception& e) { error = e.what(); return false; }
}
bool duplicate_mod(const std::string& source_name, const std::string& name,
                   ProfileDocument& doc, const ProfileMutationLock& guard,
                   std::atomic_bool& cancel, std::string& error) {
  fs::path staging;
  try {
    require(child_name(source_name) && child_name(name) && guard.owns(doc) && !doc.dirty(),
            "Duplicating requires a valid mod name and a clean locked profile");
    require(doc.unchanged(error), error);
    const auto rows = doc.rows();
    const auto source_row = std::find_if(rows.begin(), rows.end(), [&](const auto& row) {
      return row.name == source_name && !row.separator && row.available;
    });
    require(source_row != rows.end(), "Select an installed mod in this profile");

    const fs::path mods = doc.installation().mods_directory;
    for (const auto& entry : fs::directory_iterator(mods))
      require(lower(entry.path().filename().string()) != lower(name), "A mod or folder already uses this name");

    auto updated = doc;
    require(updated.add_disabled(name, error), error);
    const auto position = static_cast<size_t>(std::distance(rows.begin(), source_row)) + 1;
    require(updated.move(rows.size(), position, error), error);

    auto pattern = (mods / ".native-duplicate-XXXXXX").string();
    require(mkdtemp(pattern.data()), "Cannot create duplicate staging directory");
    staging = pattern;
    const auto payload = staging / "payload";
    // A linked mod root can supply the payload, but never publish links into the duplicate.
    const auto source = fs::canonical(mods / source_name);
    copy_mod_tree_verified(source.string(), payload.string(), cancel);
    require(ensure_mod_metadata(payload.string(), error), error);
    require(!cancel && doc.unchanged(error), cancel ? "Duplication cancelled" : error);

    const auto destination = mods / name;
    require(renamex_np(payload.c_str(), destination.c_str(), RENAME_EXCL) == 0,
            "Cannot publish duplicate; its name may already exist");
    if (!updated.save(error, &guard)) {
      error += "; the verified copy remains on disk and can be discovered as a disabled mod";
      throw std::runtime_error(error);
    }

    doc = std::move(updated);
    std::error_code ignored;
    fs::remove(staging, ignored);
    error.clear();
    return true;
  } catch (const std::exception& e) {
    error = e.what();
    if (!staging.empty()) {
      std::error_code ignored;
      fs::remove_all(staging, ignored);
    }
    return false;
  }
}
bool replace_mod(PackageStage& package, const std::map<std::string, std::string>& mapping,
                 const std::string& name, ProfileDocument& doc, const ProfileMutationLock& guard,
                 std::atomic_bool& cancel, std::string& error,
                 const std::string& version, const std::string& source, ModUpdateMode mode) {
  try {
    require(guard.owns(doc) && child_name(name), "Invalid replacement target or mutation lock");
    require(doc.unchanged(error), error);
    require(recover_mod_updates(doc, guard, error), error);
    auto live = fs::path(doc.installation().mods_directory) / name;
    real_directory(live);
    auto prepared = package.root() / ".replacement";
    if (fs::exists(prepared)) fs::remove_all(prepared);
    fs::create_directory(prepared);
    require(package.publish(name, mapping, prepared.string(), cancel, error), error);
    auto candidate = prepared / name;
    if (mode == ModUpdateMode::Merge) {
      auto merged = prepared / ".merged";
      merge_tree(live, candidate, merged, cancel);
      candidate = merged;
    }
    auto meta = live / "meta.ini";
    if (fs::exists(meta) || fs::is_symlink(meta)) {
      require(fs::is_regular_file(fs::symlink_status(meta)), "Installed metadata must be a regular file");
      fs::copy_file(meta, candidate / "meta.ini", fs::copy_options::overwrite_existing);
    }
    require(ensure_mod_metadata(candidate.string(), error), error);
    if (!version.empty()) require(set_mod_version(candidate.string(), version, error), error);
    if (!source.empty()) require(set_mod_installation_file(candidate.string(), source, error), error);
    publish_retained(candidate, name, doc, guard, cancel);
    error.clear(); return true;
  } catch (const std::exception& e) { error = e.what(); return false; }
}
} // namespace xr_mod

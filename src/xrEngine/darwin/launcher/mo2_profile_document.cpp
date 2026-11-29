#include "mo2_profile_document.h"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
namespace xr_mod {
namespace {
namespace fs = std::filesystem;
std::string lower(std::string v) {
  for (char &c : v)
    c = std::tolower((unsigned char)c);
  return v;
}
std::string read(const std::string &p) {
  std::ifstream f(p, std::ios::binary);
  if (!f)
    throw std::runtime_error("Cannot read " + p);
  return {std::istreambuf_iterator<char>(f), {}};
}
bool valid(const std::string &n) {
  return !n.empty() && n != "." && n != ".." &&
         n.find_first_of("/\\:\r\n\0", 0, 6) == std::string::npos;
}
void write_all(int fd, const std::string &s) {
  size_t n = 0;
  while (n < s.size()) {
    ssize_t k = ::write(fd, s.data() + n, s.size() - n);
    if (k <= 0)
      throw std::runtime_error("Cannot write profile file");
    n += k;
  }
  if (fsync(fd))
    throw std::runtime_error("Cannot flush profile file");
}
bool child_name(const std::string& name) {
  return valid(name) && name.front() != '.' &&
      !std::isspace((unsigned char)name.front()) &&
      !std::isspace((unsigned char)name.back()) &&
      std::none_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; });
}
bool separator_name(const std::string& name) {
  return name.size() >= 10 && lower(name).substr(name.size() - 10) == "_separator";
}
void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}
// Never replace a destination, even if another non-cooperating writer creates it.
bool rename_exclusive(const fs::path& from, const fs::path& to) {
  return renamex_np(from.c_str(), to.c_str(), RENAME_EXCL) == 0;
}
std::string stage_profile(const std::string& path, const std::string& bytes) {
  std::string pattern = path + ".native-rename-XXXXXX";
  std::vector<char> temp(pattern.begin(), pattern.end()); temp.push_back(0);
  int fd = mkstemp(temp.data());
  require(fd >= 0, "Cannot stage profile rename: " + path);
  try {
    struct stat st;
    require(!stat(path.c_str(), &st) && !fchmod(fd, st.st_mode & 0777),
            "Cannot preserve profile permissions");
    write_all(fd, bytes);
    close(fd);
    return temp.data();
  } catch (...) { close(fd); unlink(temp.data()); throw; }
}
} // namespace
bool ProfileDocument::open(const std::string &instance,
                           const std::string &requested, std::string &error) {
  try {
    ProfileDocument d;
    d.instance_ = fs::absolute(instance).lexically_normal().string();
    d.requested_ = requested;
    if (!read_mo2_installation(d.instance_, d.installation_, error))
      return false;
    ModList check;
    if (!read_mo2_modlist(d.installation_, requested, check, error, false))
      return false;
    d.path_ =
        (fs::path(d.installation_.profiles_directory) /
         (requested.empty() ? d.installation_.selected_profile : requested) /
         "modlist.txt")
            .string();
    if (fs::is_symlink(d.path_))
      throw std::runtime_error(
          "Profile modlist is a symlink; replace it with a regular file to edit it here");
    d.canonical_profile_ = fs::canonical(d.path_).string();
    d.canonical_mods_ =
        fs::weakly_canonical(d.installation_.mods_directory).string();
    if (d.installation_.organizer_ini)
      d.ini_ = read((fs::path(d.instance_) / "ModOrganizer.ini").string());
    d.original_ = read(d.path_);
    if (d.original_.find('\0') != std::string::npos)
      throw std::runtime_error(
          "Profile contains NUL bytes; repair modlist.txt before editing");
    std::string text = d.original_;
    if (text.compare(0, 3, "\xef\xbb\xbf") == 0) {
      d.bom_ = text.substr(0, 3);
      text.erase(0, 3);
    }
    d.newline_ = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    std::set<std::string> seen;
    for (size_t p = 0; p < text.size();) {
      size_t end = text.find('\n', p);
      bool nl = end != std::string::npos;
      if (!nl)
        end = text.size();
      Record r;
      r.bytes = text.substr(p, end - p);
      if (nl) {
        r.ending = "\n";
        if (!r.bytes.empty() && r.bytes.back() == '\r') {
          r.bytes.pop_back();
          r.ending = "\r\n";
        }
      }
      std::string line = r.bytes;
      auto start = line.find_first_not_of(" \t\r\n");
      if (start != std::string::npos)
        line.erase(0, start);
      auto last = line.find_last_not_of(" \t\r\n");
      if (last != std::string::npos)
        line.erase(last + 1);
      if (!line.empty() && (line[0] == '+' || line[0] == '-')) {
        r.name = line.substr(1);
        auto a = r.name.find_first_not_of(" \t\r\n");
        if (a != std::string::npos)
          r.name.erase(0, a);
        auto b = r.name.find_last_not_of(" \t\r\n");
        if (b != std::string::npos)
          r.name.erase(b + 1);
        if (valid(r.name)) {
          r.managed = true;
          auto key = lower(r.name);
          r.separator =
              key.size() >= 10 && key.substr(key.size() - 10) == "_separator";
          if (!seen.insert(key).second)
            throw std::runtime_error("Duplicate mod record: " + r.name);
        }
      }
      d.records_.push_back(r);
      p = nl ? end + 1 : end;
    }
    *this = std::move(d);
    error.clear();
    return true;
  } catch (const std::exception &e) {
    error = e.what();
    return false;
  }
}
std::vector<ProfileRow> ProfileDocument::rows() const {
  std::vector<ProfileRow> out;
  for (auto i = records_.rbegin(); i != records_.rend(); ++i)
    if (i->managed) {
      auto pos = i->bytes.find_first_not_of(" \t\r\n");
      std::error_code ec;
      out.push_back(
          {i->name, i->bytes[pos] == '+', i->separator,
           fs::is_directory(fs::path(installation_.mods_directory) / i->name,
                            ec)});
    }
  return out;
}
std::string ProfileDocument::serialize() const {
  std::string s = bom_;
  for (const auto &r : records_)
    s += r.bytes + r.ending;
  return s;
}
bool ProfileDocument::toggle(size_t row, std::string &error) {
  size_t n = 0;
  for (auto i = records_.rbegin(); i != records_.rend(); ++i)
    if (i->managed && n++ == row) {
      if (i->separator) {
        error = "Separators cannot be enabled";
        return false;
      }
      size_t p = i->bytes.find_first_not_of(" \t\r\n");
      bool enable = i->bytes[p] != '+';
      if (enable &&
          !fs::is_directory(fs::path(installation_.mods_directory) / i->name)) {
        error = "Restore this mod folder before enabling it";
        return false;
      }
      i->bytes[p] = enable ? '+' : '-';
      return true;
    }
  error = "No mod selected";
  return false;
}
bool ProfileDocument::remove(size_t row, std::string &error) {
  size_t n = 0;
  for (auto i = records_.rbegin(); i != records_.rend(); ++i)
    if (i->managed && n++ == row) {
      auto at = std::next(i).base();
      // An unterminated final record passes its missing newline to the new last.
      if (at->ending.empty() && at != records_.begin())
        std::prev(at)->ending.clear();
      records_.erase(at);
      return true;
    }
  error = "No mod selected";
  return false;
}
bool ProfileDocument::move(size_t from, size_t to, std::string &error) {
  const auto count = (size_t)std::count_if(records_.begin(), records_.end(), [](const auto& r) { return r.managed; });
  if (from >= count || to >= count) {
    error = "Invalid priority position";
    return false;
  }
  return move_many({from}, from < to ? to + 1 : to, error);
}
bool ProfileDocument::move_many(const std::vector<size_t>& from, size_t before, std::string& error) {
  std::vector<size_t> slots;
  for (size_t i = records_.size(); i > 0; --i)
    if (records_[i - 1].managed)
      slots.push_back(i - 1);
  std::set<size_t> selected(from.begin(), from.end());
  if (selected.empty() || selected.size() != from.size() || *selected.rbegin() >= slots.size() || before > slots.size()) {
    error = "Invalid priority position";
    return false;
  }
  // Keep opaque records at their original slots; move complete managed records
  // only.
  std::vector<Record> moving, remaining;
  size_t insertion = before;
  for (size_t i = 0; i < slots.size(); ++i) {
    if (selected.count(i)) {
      moving.push_back(records_[slots[i]]);
      if (i < before) --insertion;
    } else remaining.push_back(records_[slots[i]]);
  }
  remaining.insert(remaining.begin() + insertion, moving.begin(), moving.end());
  for (size_t i = 0; i < slots.size(); ++i) records_[slots[i]] = std::move(remaining[i]);
  // A last record without a newline cannot be moved into the middle of a
  // document.
  for (size_t i = 0; i + 1 < records_.size(); ++i)
    if (records_[i].ending.empty())
      records_[i].ending = newline_;
  error.clear(); return true;
}
bool ProfileDocument::add_disabled(const std::string &name,
                                   std::string &error) {
  if (name.empty() || name.front() == ' ' || name.back() == ' ' ||
      name.front() == '\t' || name.back() == '\t' || !valid(name) ||
      (name.size() >= 10 &&
       lower(name).substr(name.size() - 10) == "_separator")) {
    error = "Invalid mod name";
    return false;
  }
  for (auto &r : records_)
    if (r.managed && lower(r.name) == lower(name)) {
      error = "Mod already listed: " + name;
      return false;
    }
  Record r;
  r.bytes = "-" + name;
  r.ending = newline_;
  r.name = name;
  r.managed = true;
  // Highest priority at top on disk. Preserve the header by inserting before
  // first managed record.
  auto it = std::find_if(records_.begin(), records_.end(),
                         [](auto &x) { return x.managed; });
  if (it == records_.end() && !records_.empty() &&
      records_.back().ending.empty())
    records_.back().ending = newline_;
  records_.insert(it, r);
  return true;
}
std::vector<std::string> ProfileDocument::unlisted_mods() const {
  std::set<std::string> listed;
  for (auto &r : records_)
    if (r.managed)
      listed.insert(lower(r.name));
  std::vector<std::string> out;
  std::error_code ec;
  for (fs::directory_iterator i(installation_.mods_directory, ec), end;
       !ec && i != end; i.increment(ec)) {
    std::error_code type;
    if (!i->is_directory(type))
      continue;
    auto name = i->path().filename().string();
    auto key = lower(name);
    if (name.empty() || name.front() == '.' || !valid(name) ||
        listed.count(key) ||
        (key.size() >= 10 && key.substr(key.size() - 10) == "_separator"))
      continue;
    out.push_back(name);
  }
  std::sort(out.begin(), out.end(), [](auto &a, auto &b) {
    auto x = lower(a), y = lower(b);
    return x != y ? x < y : a < b;
  });
  return out;
}
size_t ProfileDocument::register_discovered(
    const std::vector<std::string> &names, std::string &error) {
  // add_disabled inserts at disk top (visual bottom), so the batch reads A..Z downward.
  size_t added = 0;
  for (auto i = names.begin(); i != names.end(); ++i) {
    std::string skipped;
    if (add_disabled(*i, skipped))
      ++added;
    else if (skipped.rfind("Mod already listed", 0) != 0)
      error = skipped;
  }
  return added;
}
bool ProfileDocument::prune_missing_disabled(const ProfileMutationLock& guard,
                                             size_t& removed, std::string& error) {
  removed = 0;
  try {
    require(guard.owns(*this) && !dirty(), "Missing-mod cleanup requires a clean locked profile");
    require(unchanged(error), error);
    // Enumerate names without following links: a broken link or non-directory entry
    // needs repair, not automatic removal. Never infer absence from an I/O error.
    std::set<std::string> present;
    for (const auto& entry : fs::directory_iterator(installation_.mods_directory))
      present.insert(lower(entry.path().filename().string()));
    auto changed = records_;
    changed.erase(std::remove_if(changed.begin(), changed.end(), [&](const Record& r) {
      const size_t marker = r.bytes.find_first_not_of(" \t\r\n");
      return r.managed && !r.separator && marker != std::string::npos && r.bytes[marker] == '-' &&
             !present.count(lower(r.name));
    }), changed.end());
    removed = records_.size() - changed.size();
    records_ = std::move(changed);
    error.clear();
    return true;
  } catch (const std::exception& e) { error = e.what(); return false; }
}
bool ProfileDocument::create_separator(const std::string& title, size_t before,
                                       const ProfileMutationLock& guard, std::string& error) {
  fs::path folder, staging;
  bool published = false;
  ProfileDocument changed = *this;
  try {
    require(guard.owns(*this) && !dirty(), "Separator creation requires a clean locked profile");
    require(unchanged(error), error);
    require(child_name(title), "Invalid separator title");
    const auto name = title + "_separator";
    require(before <= rows().size(), "Invalid separator position");
    for (const auto& row : rows())
      require(lower(row.name) != lower(name), "Separator already listed: " + name);
    for (const auto& entry : fs::directory_iterator(installation_.mods_directory))
      require(lower(entry.path().filename().string()) != lower(name), "A folder with this name already exists");
    Record record;
    record.bytes = "-" + name; record.name = name;
    record.managed = record.separator = true; record.ending = newline_;
    auto it = std::find_if(changed.records_.begin(), changed.records_.end(), [](auto& r) { return r.managed; });
    if (it == changed.records_.end() && !changed.records_.empty() && changed.records_.back().ending.empty())
      changed.records_.back().ending = newline_;
    changed.records_.insert(it, record);
    require(changed.move(rows().size(), before, error), error);
    std::string pattern = (fs::path(installation_.mods_directory) / ".native-separator-XXXXXX").string();
    std::vector<char> temp(pattern.begin(), pattern.end()); temp.push_back(0);
    require(mkdtemp(temp.data()) != nullptr, "Cannot stage separator folder");
    staging = temp.data();
    require(!chmod(staging.c_str(), 0755), "Cannot set separator folder permissions");
    require(ensure_mod_metadata(staging.string(), error), error);
    require(unchanged(error), error);
    folder = fs::path(installation_.mods_directory) / name;
    require(rename_exclusive(staging, folder), "Cannot create separator folder");
    staging.clear(); published = true;
    require(changed.save(error, &guard), error);
    *this = std::move(changed);
    error.clear(); return true;
  } catch (const std::exception& e) {
    error = e.what();
    const auto cleanup = published ? folder : staging;
    if (!cleanup.empty()) {
      // Remove only our own metadata and empty folder, never unexpected content.
      unlink((cleanup / "meta.ini").c_str());
      if (rmdir(cleanup.c_str())) error += "; separator folder remains at " + cleanup.string();
    }
    return false;
  }
}

bool ProfileDocument::install_symlink(const std::string& name, const std::string& target_path,
                                      size_t before, bool enabled,
                                      const ProfileMutationLock& guard, std::string& error) {
  fs::path link_path;
  bool published = false;
  ProfileDocument changed = *this;
  try {
    require(guard.owns(*this) && !dirty(), "Installation requires a clean locked profile");
    require(unchanged(error), error);
    require(child_name(name), "Invalid mod name");
    require(!separator_name(name), "Mod names cannot end with “_separator”");
    require(before <= rows().size(), "Invalid mod position");

    const fs::path target = fs::absolute(target_path).lexically_normal();
    std::error_code ec;
    require(fs::is_directory(target, ec) && !ec, "Target path must be an existing directory: " + target_path);

    link_path = fs::path(installation_.mods_directory) / name;
    require(!fs::exists(fs::symlink_status(link_path, ec)), "A folder with this name already exists");
    for (const auto& entry : fs::directory_iterator(installation_.mods_directory))
      require(lower(entry.path().filename().string()) != lower(name), "A folder with this name already exists");
    for (const auto& row : rows())
      require(lower(row.name) != lower(name), "Mod already listed: " + name);
    require(!fs::equivalent(target, link_path, ec), "Target directory cannot be the mod folder itself");

    Record record;
    record.bytes = (enabled ? "+" : "-") + name; record.name = name;
    record.managed = true; record.separator = false; record.ending = newline_;
    auto it = std::find_if(changed.records_.begin(), changed.records_.end(), [](auto& r) { return r.managed; });
    if (it == changed.records_.end() && !changed.records_.empty() && changed.records_.back().ending.empty())
      changed.records_.back().ending = newline_;
    changed.records_.insert(it, record);
    require(changed.move(rows().size(), before, error), error);

    require(symlink(target.c_str(), link_path.c_str()) == 0, "Cannot create symbolic link");
    published = true;
    require(unchanged(error), error);
    require(changed.save(error, &guard), error);
    *this = std::move(changed);
    int mods = ::open(installation_.mods_directory.c_str(), O_RDONLY);
    if (mods >= 0) { fsync(mods); close(mods); }
    error.clear(); return true;
  } catch (const std::exception& e) {
    error = e.what();
    if (published && !link_path.empty()) {
      unlink(link_path.c_str());
    }
    return false;
  }
}

bool ProfileDocument::rename_mod(const std::string& name, const std::string& replacement,
                                 const ProfileMutationLock& guard, std::string& error) {
  struct Edit {
    ProfileDocument doc;
    std::string staged, rollback;
    int lock = -1;
    bool committed = false;
    ~Edit() {
      if (lock >= 0) close(lock);
      if (!staged.empty()) unlink(staged.c_str());
      if (!rollback.empty()) unlink(rollback.c_str());
    }
  };
  std::vector<std::unique_ptr<Edit>> edits;
  fs::path source, moved, originalSnapshot, movedSnapshot;
  try {
    require(guard.owns(*this) && !dirty(), "Renaming requires a clean locked profile");
    require(unchanged(error), error);
    require(child_name(name) && child_name(replacement), "Invalid mod or separator name");
    require(separator_name(name) == separator_name(replacement), "Renaming cannot change a mod into a separator");
    require(!separator_name(replacement) || replacement.size() > 10, "Separator title cannot be empty");
    if (name == replacement) { error.clear(); return true; }
    source = fs::path(installation_.mods_directory) / name;
    const auto destination = fs::path(installation_.mods_directory) / replacement;
    const bool is_link = fs::is_symlink(source);
    const bool present = fs::is_directory(source);
    require(present || separator_name(name), "Restore this mod folder before renaming it");
    for (const auto& entry : fs::directory_iterator(installation_.mods_directory)) {
      auto key = lower(entry.path().filename().string());
      require(key != lower(replacement) || (present && key == lower(name)), "A folder with this name already exists");
    }
    auto backups = fs::path(installation_.mods_directory) / ".native-mod-backups";
    originalSnapshot = backups / name;
    if (fs::exists(backups)) {
      require(fs::is_directory(fs::symlink_status(backups)), "Recovery tree must be a real directory");
      if (fs::exists(originalSnapshot)) {
        require(fs::is_directory(fs::symlink_status(originalSnapshot)), "Recovery snapshot must be a real directory");
        require(!fs::exists(originalSnapshot / "transaction"), "Reopen the launcher to recover the interrupted update before renaming");
        for (const auto& entry : fs::directory_iterator(backups))
          require(lower(entry.path().filename().string()) != lower(replacement) || lower(name) == lower(replacement),
                  "A recovery snapshot already uses this name");
      }
    }
    // Only the selected profile is tracked; other profiles keep their records.
    {
      auto edit = std::make_unique<Edit>();
      edit->doc = *this;
      bool found = false;
      for (const auto& record : edit->doc.records_) if (record.managed) {
        if (lower(record.name) == lower(name)) found = true;
        else require(lower(record.name) != lower(replacement), "Name already listed in this profile");
      }
      if (found) {
        for (auto& record : edit->doc.records_) if (record.managed && lower(record.name) == lower(name)) {
          const auto sign = record.bytes.find_first_not_of(" \t\r\n");
          const auto start = record.bytes.find_first_not_of(" \t", sign + 1);
          record.bytes.replace(start, record.name.size(), replacement);
          record.name = replacement;
        }
        edits.push_back(std::move(edit));
      }
    }
    for (auto& edit : edits) {
      edit->staged = stage_profile(edit->doc.path_, edit->doc.serialize());
      edit->rollback = stage_profile(edit->doc.path_, edit->doc.original_);
      auto backup = stage_profile(edit->doc.path_, edit->doc.original_);
      if (::rename(backup.c_str(), (edit->doc.path_ + ".native-backup").c_str())) {
        unlink(backup.c_str()); throw std::runtime_error("Cannot preserve profile backup");
      }
    }
    require(unchanged(error), error);
    if (present) {
      require(fs::is_symlink(source) == is_link && fs::is_directory(source), "Mod folder changed externally. Reload before renaming.");
      if (lower(name) == lower(replacement)) {
        std::string pattern = (source.parent_path() / ".native-rename-XXXXXX").string();
        std::vector<char> temp(pattern.begin(), pattern.end()); temp.push_back(0);
        require(mkdtemp(temp.data()) != nullptr, "Cannot stage case-only rename");
        require(!rmdir(temp.data()), "Cannot prepare case-only rename");
        require(rename_exclusive(source, temp.data()), "Cannot stage mod folder rename");
        moved = temp.data();
        require(rename_exclusive(moved, destination), "Cannot rename mod folder");
      } else require(rename_exclusive(source, destination), "Cannot rename mod folder");
      moved = destination;
    }
    if (fs::exists(originalSnapshot)) {
      auto snapshotDestination = originalSnapshot.parent_path() / replacement;
      if (lower(name) == lower(replacement)) {
        std::string pattern = (originalSnapshot.parent_path() / ".native-rename-XXXXXX").string();
        std::vector<char> temp(pattern.begin(), pattern.end()); temp.push_back(0);
        require(mkdtemp(temp.data()) && !rmdir(temp.data()), "Cannot stage recovery snapshot rename");
        require(rename_exclusive(originalSnapshot, temp.data()), "Cannot stage recovery snapshot rename");
        movedSnapshot = temp.data();
        require(rename_exclusive(movedSnapshot, snapshotDestination), "Cannot rename recovery snapshot");
      } else require(rename_exclusive(originalSnapshot, snapshotDestination), "Cannot rename recovery snapshot");
      movedSnapshot = snapshotDestination;
    }
    for (auto& edit : edits) {
      require(edit->doc.unchanged(error), error);
      require(!::rename(edit->staged.c_str(), edit->doc.path_.c_str()), "Cannot replace profile during rename");
      edit->staged.clear(); edit->committed = true;
    }
    for (auto& edit : edits) {
      edit->doc.original_ = edit->doc.serialize();
      int dir = ::open(fs::path(edit->doc.path_).parent_path().c_str(), O_RDONLY);
      if (dir >= 0) { fsync(dir); close(dir); }
      if (edit->doc.path_ == path_) *this = edit->doc;
    }
    int mods = ::open(source.parent_path().c_str(), O_RDONLY);
    if (mods >= 0) { fsync(mods); close(mods); }
    error.clear(); return true;
  } catch (const std::exception& e) {
    error = e.what();
    for (auto i = edits.rbegin(); i != edits.rend(); ++i) if ((*i)->committed) {
      // Do not overwrite a new external edit while trying to recover.
      bool restored = false;
      try {
        restored = read((*i)->doc.path_) == (*i)->doc.serialize() &&
            !::rename((*i)->rollback.c_str(), (*i)->doc.path_.c_str());
      } catch (...) {}
      if (restored) (*i)->rollback.clear();
      else error += "; restore profile from " + (*i)->doc.path_ + ".native-backup";
    }
    if (!movedSnapshot.empty() && !rename_exclusive(movedSnapshot, originalSnapshot))
      error += "; restore recovery snapshot " + movedSnapshot.string() + " to " + originalSnapshot.string();
    if (!moved.empty() && !rename_exclusive(moved, source))
      error += "; restore folder " + moved.string() + " to " + source.string();
    return false;
  }
}

bool ensure_mod_metadata(const std::string &mod_directory,
                         std::string &error) {
  auto path = fs::path(mod_directory) / "meta.ini";
  std::error_code ec;
  if (fs::exists(fs::symlink_status(path, ec)))
    return true;
  std::string temp = (fs::path(mod_directory) / ".meta.ini.native-XXXXXX").string();
  std::vector<char> t(temp.begin(), temp.end());
  t.push_back(0);
  int fd = mkstemp(t.data());
  if (fd < 0) {
    error = "Cannot create meta.ini in " + mod_directory;
    return false;
  }
  try {
    fchmod(fd, 0644);
    write_all(fd, "[General]\nmodid=0\nversion=\nnewestVersion=\n"
                  "category=\ninstallationFile=\n");
    close(fd);
    fd = -1;
    // link() fails rather than replacing a meta.ini created concurrently.
    if (link(t.data(), path.c_str()) && errno != EEXIST)
      throw std::runtime_error("Cannot create meta.ini in " + mod_directory);
    unlink(t.data());
    return true;
  } catch (const std::exception &e) {
    if (fd >= 0)
      close(fd);
    unlink(t.data());
    error = e.what();
    return false;
  }
}

bool set_mod_version(const std::string &mod_directory, const std::string &version,
                     std::string &error) {
  if (version.empty() || version.size() > 128 ||
      version.find_first_of("\r\n", 0) != std::string::npos) {
    error = "Invalid mod version";
    return false;
  }
  try {
    if (!ensure_mod_metadata(mod_directory, error))
      return false;
    auto path = fs::path(mod_directory) / "meta.ini";
    std::string text = read(path.string());
    std::string out;
    bool general = false, wrote = false;
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line)) {
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      std::string trimmed = line;
      while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t'))
        trimmed.pop_back();
      if (!trimmed.empty() && trimmed.front() == '[') {
        if (general && !wrote) {
          out += "version=" + version + "\n";
          wrote = true;
        }
        general = trimmed == "[General]" || trimmed == "[general]";
        out += line + "\n";
        continue;
      }
      auto eq = trimmed.find('=');
      if (general && eq != std::string::npos) {
        std::string key = trimmed.substr(0, eq);
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t'))
          key.pop_back();
        std::string lower = key;
        for (char &c : lower)
          c = (char)std::tolower((unsigned char)c);
        if (lower == "version") {
          out += "version=" + version + "\n";
          wrote = true;
          continue;
        }
      }
      out += line + "\n";
    }
    if (!wrote) {
      if (!general)
        out += "[General]\n";
      out += "version=" + version + "\n";
    }
    std::string temp = (fs::path(mod_directory) / ".meta.ini.native-XXXXXX").string();
    std::vector<char> t(temp.begin(), temp.end());
    t.push_back(0);
    int fd = mkstemp(t.data());
    if (fd < 0) {
      error = "Cannot update meta.ini in " + mod_directory;
      return false;
    }
    fchmod(fd, 0644);
    write_all(fd, out);
    close(fd);
    if (rename(t.data(), path.c_str()) != 0) {
      unlink(t.data());
      error = "Cannot update meta.ini in " + mod_directory;
      return false;
    }
    error.clear();
    return true;
  } catch (const std::exception &e) {
    error = e.what();
    return false;
  }
}

bool set_mod_installation_file(const std::string &mod_directory,
                               const std::string &filename, std::string &error) {
  try {
    if (!ensure_mod_metadata(mod_directory, error))
      return false;
    auto path = fs::path(mod_directory) / "meta.ini";
    std::string text = read(path.string());
    std::string out;
    bool general = false, wrote = false;
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line)) {
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      std::string trimmed = line;
      while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t'))
        trimmed.pop_back();
      if (!trimmed.empty() && trimmed.front() == '[') {
        if (general && !wrote) {
          out += "installationFile=" + filename + "\n";
          wrote = true;
        }
        general = trimmed == "[General]" || trimmed == "[general]";
        out += line + "\n";
        continue;
      }
      auto eq = trimmed.find('=');
      if (general && eq != std::string::npos) {
        std::string key = trimmed.substr(0, eq);
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t'))
          key.pop_back();
        std::string lower = key;
        for (char &c : lower)
          c = (char)std::tolower((unsigned char)c);
        if (lower == "installationfile") {
          out += "installationFile=" + filename + "\n";
          wrote = true;
          continue;
        }
      }
      out += line + "\n";
    }
    if (!wrote) {
      if (!general)
        out += "[General]\n";
      out += "installationFile=" + filename + "\n";
    }
    std::string temp = (fs::path(mod_directory) / ".meta.ini.native-XXXXXX").string();
    std::vector<char> t(temp.begin(), temp.end());
    t.push_back(0);
    int fd = mkstemp(t.data());
    if (fd < 0) {
      error = "Cannot update meta.ini in " + mod_directory;
      return false;
    }
    fchmod(fd, 0644);
    write_all(fd, out);
    close(fd);
    if (rename(t.data(), path.c_str()) != 0) {
      unlink(t.data());
      error = "Cannot update meta.ini in " + mod_directory;
      return false;
    }
    error.clear();
    return true;
  } catch (const std::exception &e) {
    error = e.what();
    return false;
  }
}

bool set_mod_meta_color(const std::string &mod_directory,
                        const std::string &color_value, std::string &error) {
  try {
    if (!ensure_mod_metadata(mod_directory, error))
      return false;
    auto path = fs::path(mod_directory) / "meta.ini";
    std::string text = read(path.string());
    std::string out;
    bool general = false, wrote = false;
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line)) {
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      std::string trimmed = line;
      while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t'))
        trimmed.pop_back();
      if (!trimmed.empty() && trimmed.front() == '[') {
        if (general && !wrote && !color_value.empty()) {
          out += "color=" + color_value + "\n";
          wrote = true;
        }
        general = trimmed == "[General]" || trimmed == "[general]";
        out += line + "\n";
        continue;
      }
      auto eq = trimmed.find('=');
      if (general && eq != std::string::npos) {
        std::string key = trimmed.substr(0, eq);
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t'))
          key.pop_back();
        std::string lower = key;
        for (char &c : lower)
          c = (char)std::tolower((unsigned char)c);
        if (lower == "color") {
          if (!color_value.empty()) {
            out += "color=" + color_value + "\n";
            wrote = true;
          }
          continue;
        }
      }
      out += line + "\n";
    }
    if (!wrote && !color_value.empty()) {
      if (!general)
        out += "[General]\n";
      out += "color=" + color_value + "\n";
    }
    std::string temp = (fs::path(mod_directory) / ".meta.ini.native-XXXXXX").string();
    std::vector<char> t(temp.begin(), temp.end());
    t.push_back(0);
    int fd = mkstemp(t.data());
    if (fd < 0) {
      error = "Cannot update meta.ini in " + mod_directory;
      return false;
    }
    fchmod(fd, 0644);
    write_all(fd, out);
    close(fd);
    if (rename(t.data(), path.c_str()) != 0) {
      unlink(t.data());
      error = "Cannot update meta.ini in " + mod_directory;
      return false;
    }
    error.clear();
    return true;
  } catch (const std::exception &e) {
    error = e.what();
    return false;
  }
}
bool create_mo2_profile(const std::string& instance, const std::string& name,
                        const ProfileDocument* source, std::string& error) {
  int mods = -1;
  fs::path staging;
  std::unique_ptr<ProfileMutationLock> source_lock;
  try {
    require(child_name(name), "Invalid profile name. Use a name without path separators or surrounding whitespace.");
    MO2Installation installation;
    require(read_mo2_installation(instance, installation, error), error);
    const auto ini = installation.organizer_ini
        ? read((fs::path(installation.instance) / "ModOrganizer.ini").string())
        : std::string();
    const auto mods_root = fs::canonical(installation.mods_directory);
    if (source) {
      require(!source->dirty(), "Save pending changes before duplicating a profile.");
      require(fs::canonical(source->installation().instance) == fs::canonical(installation.instance),
              "Source profile belongs to another MO2 installation.");
      source_lock = std::make_unique<ProfileMutationLock>(*source, error);
      require(source_lock->owns(*source) && source->unchanged(error), error);
    } else {
      mods = ::open((mods_root / ".native-management.lock").c_str(), O_CREAT | O_RDWR | O_NOFOLLOW, 0600);
      require(mods >= 0 && !flock(mods, LOCK_EX | LOCK_NB),
              "Another launcher is managing this mods directory.");
    }
    fs::create_directories(installation.profiles_directory);
    const auto profiles = fs::canonical(installation.profiles_directory);
    auto check_target = [&] {
      MO2Installation current;
      require(read_mo2_installation(installation.instance, current, error) &&
                  current.organizer_ini == installation.organizer_ini &&
                  (!installation.organizer_ini ||
                   read((fs::path(installation.instance) / "ModOrganizer.ini").string()) == ini) &&
                  fs::canonical(current.profiles_directory) == profiles &&
                  fs::canonical(current.mods_directory) == mods_root,
              "Mod library changed externally. Refresh before creating a profile.");
      for (const auto& entry : fs::directory_iterator(profiles))
        require(lower(entry.path().filename().string()) != lower(name), "A profile with this name already exists.");
      if (source) require(source->unchanged(error), error);
    };
    check_target();
    std::string pattern = (profiles / ".native-profile-XXXXXX").string();
    std::vector<char> temp(pattern.begin(), pattern.end()); temp.push_back(0);
    require(mkdtemp(temp.data()) != nullptr, "Cannot create a profile staging folder.");
    staging = temp.data();
    if (source) {
      const auto from = fs::path(source->path()).parent_path();
      for (const auto& entry : fs::directory_iterator(from))
        fs::copy(entry.path(), staging / entry.path().filename(), fs::copy_options::recursive | fs::copy_options::copy_symlinks);
      require(read((staging / "modlist.txt").string()) == source->serialize(),
              "Source profile changed while being copied. Refresh and try again.");
    } else {
      int fd = ::open((staging / "modlist.txt").c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
      require(fd >= 0, "Cannot create modlist.txt.");
      const int flushed = fsync(fd);
      close(fd);
      require(!flushed, "Cannot flush modlist.txt.");
    }
    check_target();
    require(rename_exclusive(staging, profiles / name), "Cannot publish profile. Check its name and folder permissions.");
    staging.clear();
    if (mods >= 0) close(mods);
    error.clear();
    return true;
  } catch (const std::exception& e) {
    if (!staging.empty()) { std::error_code ignored; fs::remove_all(staging, ignored); }
    if (mods >= 0) close(mods);
    error = e.what();
    return false;
  }
}
bool inspect_mod_library(const std::string& instance, bool& needs_initialization,
                         std::string& profile, std::string& error) {
  try {
    needs_initialization = false; profile.clear(); error.clear();
    std::error_code ec;
    const fs::path root = fs::absolute(instance).lexically_normal();
    require(fs::is_directory(root, ec) && !ec,
            "Mod library directory does not exist.");
    require(access(root.c_str(), R_OK | W_OK | X_OK) == 0,
            "Mod library directory is not readable and writable.");
    const auto ini_status = fs::symlink_status(root / "ModOrganizer.ini", ec);
    if (ec == std::errc::no_such_file_or_directory) ec.clear();
    const bool organizer = ini_status.type() != fs::file_type::not_found;
    require(!ec, "Cannot inspect the selected mod library.");
    if (organizer) {
      MO2Installation installation;
      require(read_mo2_installation(root.string(), installation, error), error);
      if (!installation.selected_profile.empty() &&
          std::find(installation.profiles.begin(), installation.profiles.end(),
                    installation.selected_profile) != installation.profiles.end())
        profile = installation.selected_profile;
      else if (!installation.profiles.empty())
        profile = installation.profiles.front();
      needs_initialization = profile.empty();
      return true;
    }
    for (const char* name : {"downloads", "mods", "overwrite", "profiles"}) {
      const fs::path path = root / name;
      ec.clear();
      const auto status = fs::symlink_status(path, ec);
      if (ec == std::errc::no_such_file_or_directory) ec.clear();
      require(!ec, "Cannot inspect " + path.string());
      if (status.type() == fs::file_type::not_found) {
        needs_initialization = true;
        continue;
      }
      require(fs::is_directory(path, ec) && !ec,
              "Expected a usable directory at " + path.string());
    }
    const fs::path profiles = root / "profiles";
    if (fs::is_directory(profiles, ec)) {
      std::vector<std::string> names;
      for (const auto& entry : fs::directory_iterator(profiles)) {
        std::error_code entry_error;
        if (entry.is_directory(entry_error) &&
            fs::is_regular_file(entry.path() / "modlist.txt", entry_error))
          names.push_back(entry.path().filename().string());
      }
      std::sort(names.begin(), names.end());
      if (!names.empty()) profile = names.front();
    }
    if (profile.empty()) needs_initialization = true;
    return true;
  } catch (const std::exception& e) {
    needs_initialization = false; profile.clear(); error = e.what();
    return false;
  }
}
bool initialize_mod_library(const std::string& instance, std::string& profile,
                            std::string& error) {
  std::vector<fs::path> created;
  int library_lock = -1;
  bool library_lock_owned = false;
  fs::path library_lock_path;
  try {
    profile.clear(); error.clear();
    std::error_code ec;
    const fs::path root = fs::absolute(instance).lexically_normal();
    require(fs::is_directory(root, ec), "Mod library directory does not exist.");
    const auto ini_status = fs::symlink_status(root / "ModOrganizer.ini", ec);
    if (ec == std::errc::no_such_file_or_directory) ec.clear();
    const bool organizer = ini_status.type() != fs::file_type::not_found;
    require(!ec, "Cannot inspect the selected mod library.");

    if (!organizer) {
      library_lock_path = root / ".native-library.lock";
      library_lock = ::open(library_lock_path.c_str(), O_CREAT | O_RDWR | O_NOFOLLOW, 0600);
      require(library_lock >= 0, "Cannot lock this mod library for initialization.");
      library_lock_owned = !flock(library_lock, LOCK_EX | LOCK_NB);
      require(library_lock_owned, "Another launcher is initializing this mod library.");
      for (const char* name : {"downloads", "mods", "overwrite", "profiles"}) {
        const fs::path path = root / name;
        ec.clear();
        const auto status = fs::symlink_status(path, ec);
        if (ec == std::errc::no_such_file_or_directory) ec.clear();
        require(!ec, "Cannot inspect " + path.string());
        if (status.type() == fs::file_type::not_found) {
          require(fs::create_directory(path, ec) && !ec,
                  "Cannot create " + path.string());
          created.push_back(path);
        } else {
          require(fs::is_directory(path, ec) && !ec,
                  "Expected a usable directory at " + path.string());
        }
      }
    }

    MO2Installation installation;
    require(read_mo2_installation(root.string(), installation, error), error);
    if (!installation.selected_profile.empty() &&
        std::find(installation.profiles.begin(), installation.profiles.end(),
                  installation.selected_profile) != installation.profiles.end())
      profile = installation.selected_profile;
    else if (!installation.profiles.empty())
      profile = installation.profiles.front();
    if (!profile.empty()) {
      if (library_lock >= 0) { close(library_lock); if (library_lock_owned) unlink(library_lock_path.c_str()); }
      return true;
    }

    require(fs::is_directory(installation.mods_directory, ec) && !ec,
            "The configured mods directory is missing or unusable.");
    fs::create_directories(installation.profiles_directory, ec);
    require(!ec, "Cannot create the configured profiles directory.");

    std::set<std::string> occupied;
    for (const auto& entry : fs::directory_iterator(installation.profiles_directory))
      occupied.insert(lower(entry.path().filename().string()));
    for (unsigned suffix = 1;; ++suffix) {
      profile = suffix == 1 ? "Default" : "Default " + std::to_string(suffix);
      if (!occupied.count(lower(profile))) break;
    }
    if (!create_mo2_profile(root.string(), profile, nullptr, error)) {
      MO2Installation raced;
      if (read_mo2_installation(root.string(), raced, error) && !raced.profiles.empty()) {
        profile = raced.profiles.front();
        if (library_lock >= 0) { close(library_lock); if (library_lock_owned) unlink(library_lock_path.c_str()); }
        return true;
      }
      throw std::runtime_error(error);
    }
    if (library_lock >= 0) { close(library_lock); if (library_lock_owned) unlink(library_lock_path.c_str()); }
    error.clear();
    return true;
  } catch (const std::exception& e) {
    if (std::find(created.begin(), created.end(), fs::absolute(instance).lexically_normal() / "mods") != created.end()) {
      std::error_code ignored;
      fs::remove(fs::absolute(instance).lexically_normal() / "mods/.native-management.lock", ignored);
    }
    for (auto i = created.rbegin(); i != created.rend(); ++i) {
      std::error_code ignored;
      fs::remove(*i, ignored); // Only succeeds for directories still empty.
    }
    if (library_lock >= 0) { close(library_lock); if (library_lock_owned) unlink(library_lock_path.c_str()); }
    profile.clear(); error = e.what();
    return false;
  }
}
bool ProfileDocument::unchanged(std::string &error) const {
  try {
    if (fs::canonical(path_).string() != canonical_profile_ ||
        fs::weakly_canonical(installation_.mods_directory).string() !=
            canonical_mods_)
      throw std::runtime_error(
          "MO2 target links changed. Reload before applying.");
    if (read(path_) != original_ ||
        fs::is_symlink(path_))
      throw std::runtime_error(
          "MO2 profile changed externally. Reload before applying.");
    MO2Installation now;
    if (!read_mo2_installation(instance_, now, error))
      return false;
    if (now.organizer_ini != installation_.organizer_ini ||
        (now.organizer_ini && read((fs::path(instance_) / "ModOrganizer.ini").string()) != ini_) ||
        now.mods_directory != installation_.mods_directory ||
        now.profiles_directory != installation_.profiles_directory)
      throw std::runtime_error("Mod library target changed. Reload before applying.");
    return true;
  } catch (const std::exception &e) {
    error = e.what();
    return false;
  }
}
ProfileMutationLock::ProfileMutationLock(const ProfileDocument& doc, std::string& error) {
  path_ = doc.path();
  if (path_.empty()) { error = "No profile is open"; return; }
  mods_ = ::open((fs::path(doc.installation().mods_directory) / ".native-management.lock").c_str(),
                 O_CREAT | O_RDWR | O_NOFOLLOW, 0600);
  if (mods_ < 0 || flock(mods_, LOCK_EX | LOCK_NB)) {
    error = "Another launcher is managing this mods directory";
    if (mods_ >= 0) close(mods_);
    mods_ = -1; return;
  }
  profile_ = ::open((path_ + ".native-lock").c_str(), O_CREAT | O_RDWR | O_NOFOLLOW, 0600);
  if (profile_ < 0 || flock(profile_, LOCK_EX | LOCK_NB)) {
    error = "Another launcher is editing this profile";
    if (profile_ >= 0) close(profile_);
    close(mods_); mods_ = profile_ = -1; return;
  }
  error.clear();
}
ProfileMutationLock::~ProfileMutationLock() { release(); }
void ProfileMutationLock::release() {
  if (profile_ >= 0) close(profile_);
  if (mods_ >= 0) close(mods_);
  mods_ = profile_ = -1;
}
bool ProfileMutationLock::owns(const ProfileDocument& doc) const {
  return mods_ >= 0 && profile_ >= 0 && path_ == doc.path();
}
bool ProfileDocument::save(std::string &error, const ProfileMutationLock* held) {
  std::unique_ptr<ProfileMutationLock> local;
  if (!held) { local = std::make_unique<ProfileMutationLock>(*this, error); held = local.get(); }
  if (!held->owns(*this)) return false;
  if (!dirty())
    return unchanged(error);
  int fd = -1;
  std::string temp, backupTemp;
  try {
    if (!unchanged(error))
      throw std::runtime_error(error);
    std::string backup = path_ + ".native-backup-XXXXXX";
    std::vector<char> b(backup.begin(), backup.end());
    b.push_back(0);
    fd = mkstemp(b.data());
    if (fd < 0)
      throw std::runtime_error("Cannot back up modlist.txt");
    backupTemp = b.data();
    write_all(fd, original_);
    close(fd);
    fd = -1;
    if (rename(backupTemp.c_str(), (path_ + ".native-backup").c_str()))
      throw std::runtime_error("Cannot preserve previous profile backup");
    backupTemp.clear();
    temp = path_ + ".native-write-XXXXXX";
    std::vector<char> t(temp.begin(), temp.end());
    t.push_back(0);
    fd = mkstemp(t.data());
    if (fd < 0)
      throw std::runtime_error("Cannot stage modlist.txt");
    temp = t.data();
    struct stat st;
    if (stat(path_.c_str(), &st) || fchmod(fd, st.st_mode & 0777))
      throw std::runtime_error("Cannot preserve profile permissions");
    auto bytes = serialize();
    write_all(fd, bytes);
    close(fd);
    fd = -1;
    if (!unchanged(error))
      throw std::runtime_error(error);
    if (rename(temp.c_str(), path_.c_str()))
      throw std::runtime_error("Cannot replace modlist.txt");
    temp.clear();
    original_ = bytes;
    int dir = ::open(fs::path(path_).parent_path().c_str(), O_RDONLY);
    if (dir >= 0) {
      fsync(dir);
      close(dir);
    }
    error.clear();
    return true;
  } catch (const std::exception &e) {
    if (fd >= 0)
      close(fd);
    if (!temp.empty())
      unlink(temp.c_str());
    if (!backupTemp.empty())
      unlink(backupTemp.c_str());
    error = e.what();
    return false;
  }
}
} // namespace xr_mod

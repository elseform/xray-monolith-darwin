#include "mod_install.h"
#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <libxml/parser.h>
#include <libxml/tree.h>
#include "../../../xrCore/rt_lzo1x.h"
#include <cctype>
#include <cerrno>
#include <cstring>
#include <copyfile.h>
#include <fcntl.h>
#include <dirent.h>
#include <limits.h>
#include <string_view>
#include <fnmatch.h>
#include <fstream>
#include <sstream>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/clonefile.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <mach-o/dyld.h>
#include <crt_externs.h>
#include <set>
#include <stdexcept>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
extern "C" int xr_launcher_lzo1x_decompress_safe(const lzo_bytep, lzo_uint,
                                                  lzo_bytep, lzo_uintp, lzo_voidp);
extern "C" bool xr_launcher_lzhuf_decompress(const unsigned char*, unsigned,
                                              unsigned char*, unsigned);
namespace xr_mod {
namespace {
namespace fs = std::filesystem;
std::string sevenzip() {
  char executable[4096]; uint32_t size = sizeof executable;
  if (!_NSGetExecutablePath(executable, &size)) {
    auto helper = fs::path(executable).parent_path().parent_path() / "Helpers/7zz";
    if (access(helper.c_str(), X_OK) == 0) return helper.string();
  }
  for (const char* helper : {"/opt/homebrew/bin/7zz", "/usr/local/bin/7zz"})
    if (access(helper, X_OK) == 0) return helper;
  throw std::runtime_error("The packaged 7-Zip helper is missing. Reinstall this app.");
}
// Capture bounded stdout without a shell. Poll so cancellation also stops decoding.
std::string sevenzip_read(std::vector<std::string> args, size_t limit, std::atomic_bool& cancel) {
  args.insert(args.begin(), sevenzip());
  std::vector<char*> argv;
  for (auto& arg : args) argv.push_back(arg.data());
  argv.push_back(nullptr);
  int pipefd[2];
  if (pipe(pipefd)) throw std::runtime_error("Cannot open 7-Zip output pipe");
  posix_spawn_file_actions_t actions; posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_adddup2(&actions, pipefd[1], STDOUT_FILENO);
  posix_spawn_file_actions_addclose(&actions, pipefd[0]);
  posix_spawn_file_actions_addclose(&actions, pipefd[1]);
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
  pid_t pid = 0;
  // Use the process environment for locale; command output encoding is explicit.
  int spawned = posix_spawn(&pid, args[0].c_str(), &actions, nullptr, argv.data(), *_NSGetEnviron());
  posix_spawn_file_actions_destroy(&actions); close(pipefd[1]);
  if (spawned) { close(pipefd[0]); throw std::runtime_error("Cannot start 7-Zip"); }
  std::string output;
  try {
    for (;;) {
      if (cancel) throw std::runtime_error("Installation cancelled");
      pollfd ready{pipefd[0], POLLIN, 0};
      int result = poll(&ready, 1, 100);
      if (result < 0) { if (errno == EINTR) continue; throw std::runtime_error("Cannot read 7-Zip output"); }
      if (!result) continue;
      char buffer[65536]; ssize_t count = read(pipefd[0], buffer, sizeof buffer);
      if (!count) break;
      if (count < 0) { if (errno == EINTR) continue; throw std::runtime_error("Cannot read 7-Zip output"); }
      if ((size_t)count > limit - output.size()) throw std::runtime_error("7-Zip metadata size limit exceeded");
      output.append(buffer, count);
    }
    close(pipefd[0]); pipefd[0] = -1;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) throw std::runtime_error("Cannot wait for 7-Zip");
    pid = 0;
    if (!WIFEXITED(status) || WEXITSTATUS(status)) throw std::runtime_error("Cannot read archive metadata with 7-Zip");
    return output;
  } catch (...) {
    if (pipefd[0] >= 0) close(pipefd[0]);
    if (pid > 0) { kill(pid, SIGKILL); while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {} }
    throw;
  }
}
std::string lower(std::string s) {
  for (char &c : s)
    c = std::tolower((unsigned char)c);
  return s;
}
bool excluded(const fs::path &p) {
  for (const auto &c : p) {
    auto s = lower(c.string());
    if (s == ".git" || s == ".native-mod-backups" || s == "__macosx" || s == ".ds_store" ||
        (s.size() >= 9 && s.substr(s.size() - 9) == ".mohidden"))
      return true;
  }
  return false;
}
void require(bool b, const std::string &message) {
  if (!b)
    throw std::runtime_error(message);
}
std::string key(const fs::path &p) { return lower(p.generic_string()); }
bool content(const fs::path &root) {
  for (auto &e : fs::directory_iterator(root))
    if (e.is_directory() &&
        (lower(e.path().filename().string()) == "gamedata" ||
         lower(e.path().filename().string()) == "db"))
      return true;
  return false;
}
fs::path case_path(const fs::path &root, const fs::path &rel) {
  fs::path p = root;
  for (const auto &c : rel) {
    if (!fs::is_directory(p))
      return {};
    std::string wanted = lower(c.string());
    bool found = false;
    for (auto &e : fs::directory_iterator(p))
      if (lower(e.path().filename().string()) == wanted) {
        p = e.path();
        found = true;
        break;
      }
    if (!found)
      return {};
  }
  return p;
}
void stage_file_copy(const fs::path &src, const fs::path &dst) {
  if (clonefile(src.c_str(), dst.c_str(), 0) == 0)
    return;
  if (copyfile(src.c_str(), dst.c_str(), nullptr, COPYFILE_DATA) == 0)
    return;
  fs::copy_file(src, dst);
}
// Image paths declared beside fomod/, so choice staging can extract them.
void note_fomod_images(const std::string& xml, const std::string& fomod_rel,
                       std::unordered_map<std::string, std::string>& out) {
  if (xml.size() > 2 * 1024 * 1024) return;
  // Parse the same XML attribute spelling/entities the chooser accepts. Do not
  // load DTDs or external resources while discovering optional preview files.
  auto document = std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)>(
      xmlReadMemory(xml.data(), static_cast<int>(xml.size()), nullptr, nullptr,
                    XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING), xmlFreeDoc);
  if (!document || document->intSubset || document->extSubset) return;
  auto prefix = fs::path(fomod_rel).parent_path().parent_path();
  std::vector<xmlNode*> pending;
  if (auto root = xmlDocGetRootElement(document.get())) pending.push_back(root);
  while (!pending.empty()) {
    auto node = pending.back(); pending.pop_back();
    for (auto child = node->children; child; child = child->next)
      if (child->type == XML_ELEMENT_NODE) pending.push_back(child);
    if (!xmlStrEqual(node->name, BAD_CAST "image") &&
        !xmlStrEqual(node->name, BAD_CAST "moduleImage")) continue;
    xmlChar* attribute = xmlGetProp(node, BAD_CAST "path");
    if (!attribute) continue;
    std::string raw(reinterpret_cast<const char*>(attribute));
    xmlFree(attribute);
    std::string rel;
    if (!safe_package_path(raw, rel)) continue;
    auto stored = (prefix / rel).generic_string();
    out.emplace(lower(stored), stored);
  }
}
} // namespace
bool safe_package_path(const std::string &raw, std::string &out) {
  out.clear();
  if (raw.find('\0') != std::string::npos)
    return false;
  std::string s = raw;
  std::replace(s.begin(), s.end(), '\\', '/');
  while (!s.empty() && s.front() == '/')
    s.erase(s.begin());
  while (s.size() > 1 && s.back() == '/')
    s.pop_back();
  if (s.empty() || s.find(':') != std::string::npos)
    return false;
  fs::path p;
  for (const auto &c : fs::path(s)) {
    auto t = c.string();
    if (t == "..")
      return false;
    if (t != "." && !t.empty())
      p /= c;
  }
  out = p.generic_string();
  return !out.empty();
}
PackageStage::~PackageStage() {
  if (!root_.empty()) {
    std::error_code ec;
    fs::remove_all(root_, ec);
  }
}
bool PackageStage::unpack(const std::string &input, const std::string &mods,
                          std::atomic_bool &cancel, std::string &error,
                          InstallLimits limits,
                          std::function<void(size_t, uint64_t)> progress) {
  return unpack_impl(input, mods, cancel, error, limits, progress, false, nullptr);
}
bool PackageStage::prepare(const std::string& input, const std::string& mods,
                           std::atomic_bool& cancel, std::string& error) {
  try {
    input_ = fs::absolute(input).string(); mods_ = mods;
    input_time_ = fs::last_write_time(input_);
    if (fs::is_regular_file(input_)) input_size_ = fs::file_size(input_);
    if (!unpack_impl(input_, mods_, cancel, error, {}, {}, true, nullptr)) return false;
    deferred_ = true; return true;
  } catch (const std::exception& e) { error = e.what(); return false; }
}
bool PackageStage::materialize(const std::map<std::string, std::string>& mapping,
                               std::atomic_bool& cancel, std::string& error,
                               std::function<void(size_t, uint64_t)> progress) {
  if (!deferred_) return true;
  try {
    require(!cancel, "Installation cancelled");
    require(fs::last_write_time(input_) == input_time_ &&
                (!fs::is_regular_file(input_) || fs::file_size(input_) == input_size_),
            "Package changed while choosing options. Select it again.");
    std::set<std::string> selected;
    for (const auto& pair : mapping) selected.insert(lower(pair.second));
    require(!selected.empty(), "No install files selected");
    PackageStage extracted;
    extracted.raw_paths_ = raw_paths_;
    if (!extracted.unpack_impl(input_, mods_, cancel, error, {}, progress, false, &selected)) return false;
    for (const auto& pair : mapping) {
      std::string safe;
      require(safe_package_path(pair.second, safe) && safe == pair.second &&
                  fs::is_regular_file(extracted.root_ / safe), "Selected package file is missing");
    }
    require(fs::last_write_time(input_) == input_time_ &&
                (!fs::is_regular_file(input_) || fs::file_size(input_) == input_size_),
            "Package changed during extraction. Select it again.");
    root_.swap(extracted.root_); deferred_ = false;
    error.clear(); return true;
  } catch (const std::exception& e) { error = e.what(); return false; }
}
bool PackageStage::unpack_impl(const std::string &input, const std::string &mods,
                          std::atomic_bool &cancel, std::string &error,
                          InstallLimits limits,
                          std::function<void(size_t, uint64_t)> progress,
                          bool choices_only, const std::set<std::string>* selected) {
  struct archive *a = nullptr;
  try {
    require(root_.empty(), "Package is already staged");
    require(fs::is_directory(mods), "Configured mods directory does not exist");
    fs::path parent = fs::canonical(mods).parent_path();
    std::string pattern = (parent / ".native-mod-stage-XXXXXX").string();
    std::vector<char> temp(pattern.begin(), pattern.end());
    temp.push_back(0);
    char *made = mkdtemp(temp.data());
    require(made, "Cannot create package staging beside mods directory");
    root_ = made;
    size_t count = 0;
    uint64_t bytes = 0;
    uint64_t declared = 0;
    std::unordered_map<std::string, std::string> choice_previews;
    std::vector<std::pair<std::string, uint64_t>> preview_candidates;
    std::string fomod_xml, fomod_rel;
    auto needed = [&](const std::string& path) {
      auto normalized = lower(path);
      if (selected) return selected->count(normalized) != 0;
      if (!choices_only) return true;
      if (normalized.rfind("fomod/", 0) == 0 || normalized.find("/fomod/") != std::string::npos)
        return true;
      // FOMOD image paths often sit beside fomod/, not inside it (HIP portraits).
      return choice_previews.count(normalized) != 0;
    };
    auto account_declared = [&](uint64_t size) {
      require(size <= limits.bytes - declared, "Package expanded-size limit exceeded");
      declared += size;
    };
    std::unordered_set<std::string> seen, created_dirs;
    std::unordered_map<std::string, std::string> spelling;
    auto ensure_dir = [&](const fs::path &dir) {
      if (created_dirs.insert(dir.generic_string()).second)
        fs::create_directories(dir);
    };
    auto target = [&](const std::string &raw, bool directory) -> fs::path {
      require(!cancel, "Installation cancelled");
      std::string rel;
      require(safe_package_path(raw, rel), "Unsafe package path: " + raw);
      if (excluded(rel))
        return {};
      fs::path prefix;
      for (const auto &component : fs::path(rel)) {
        prefix /= component;
        auto k = key(prefix);
        auto inserted = spelling.emplace(k, prefix.generic_string());
        require(inserted.second ||
                    inserted.first->second == prefix.generic_string(),
                "Case-colliding package paths: " + rel);
      }
      auto normalized = lower(rel);
      require(++count <= limits.files, "Package file-count limit exceeded");
      if (!directory) {
        require(seen.insert(normalized).second,
                "Duplicate package path: " + rel);
        raw_paths_[normalized] = raw;
      }
      fs::path dst = root_ / rel;
      ensure_dir(directory ? dst : dst.parent_path());
      return dst;
    };
    auto account = [&](size_t n) {
      require(n <= limits.bytes - bytes,
              "Package expanded-size limit exceeded");
      bytes += n;
      require(!cancel, "Installation cancelled");
      if (progress)
        progress(count, bytes);
    };
    require(!fs::is_symlink(input),
            "Choose a real source folder/file rather than a symlink");
    if (fs::is_directory(input)) {
      auto canonical = fs::canonical(input);
      auto destination = fs::canonical(mods);
      auto staging = fs::canonical(root_);
      auto inside = [](const fs::path &a, const fs::path &b) {
        auto r = a.lexically_relative(b);
        return !r.empty() && *r.begin() != "..";
      };
      require(!inside(staging, canonical) && canonical != destination,
              "Source cannot contain staging or be the mods directory");
      for (fs::recursive_directory_iterator i(input), end; i != end; ++i) {
        auto rel = i->path().lexically_relative(input);
        if (excluded(rel)) {
          if (i->is_directory())
            i.disable_recursion_pending();
          continue;
        }
        require(!i->is_symlink(),
                "Package links are unsupported: " + rel.string());
        bool dir = i->is_directory();
        require(dir || i->is_regular_file(), "Package contains a special file");
        auto dst = target(rel.generic_string(), dir);
        if (dst.empty() || dir)
          continue;
        auto fsize = i->file_size();
        account_declared(fsize);
        if (!needed(rel.generic_string())) {
          if (choices_only) {
            int fd = ::open(dst.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
            require(fd >= 0, "Cannot index package file");
            close(fd);
          }
          continue;
        }
        account(fsize);
        stage_file_copy(i->path(), dst);
        if (choices_only && key(rel).size() >= 22 &&
            key(rel).substr(key(rel).size() - 22) == "fomod/moduleconfig.xml") {
          std::ifstream in(dst);
          std::string xml((std::istreambuf_iterator<char>(in)), {});
          note_fomod_images(xml, rel.generic_string(), choice_previews);
        }
      }
      if (choices_only)
        for (const auto& preview : choice_previews) {
          std::error_code ec;
          auto dst = root_ / preview.second;
          if (fs::is_regular_file(dst, ec) && fs::file_size(dst, ec) != 0) continue;
          auto src = case_path(input, preview.second);
          if (src.empty() || !fs::is_regular_file(src, ec)) continue;
          fs::create_directories(dst.parent_path());
          auto fsize = fs::file_size(src, ec);
          if (fsize > 32 * 1024 * 1024) continue;
          account(fsize);
          stage_file_copy(src, dst);
        }
    } else if (choices_only && lower(fs::path(input).extension().string()) == ".7z") {
      const auto listing = sevenzip_read({"l", "-slt", "-ba", "-sccUTF-8", "--", input}, 128 * 1024 * 1024, cancel);
      std::istringstream lines(listing);
      std::map<std::string, std::string> fields;
      std::vector<std::string> metadata_names;
      std::vector<std::pair<fs::path, uint64_t>> metadata_checks;
      uint64_t metadata_bytes = 0;
      auto entry = [&] {
        if (fields.empty()) return;
        require(fields.count("Path") && fields.count("Size") && fields.count("Attributes") && fields.count("Encrypted"),
                "Malformed 7z metadata record");
        require(fields["Encrypted"] == "-" && !fields.count("Symbolic Link") && !fields.count("Hard Link"),
                "Encrypted archives and package links are unsupported");
        const auto& attributes = fields["Attributes"];
        require(attributes.find('l') == std::string::npos && attributes.find('s') == std::string::npos,
                "Package links and special files are unsupported");
        const auto permissions = attributes.substr(attributes.find_last_of(' ') + 1);
        require(permissions.size() < 10 || permissions.front() == '-' || permissions.front() == 'd',
                "Package contains a special file");
        bool directory = attributes.find('D') != std::string::npos || attributes.find(" drw") != std::string::npos;
        size_t parsed = 0;
        auto fsize = std::stoull(fields["Size"], &parsed);
        require(parsed == fields["Size"].size(), "Invalid 7z file size");
        if (!directory) account_declared(fsize);
        auto path = target(fields["Path"], directory);
        if (!directory && !path.empty()) {
          if (needed(path.lexically_relative(root_).generic_string())) {
            require(fsize <= 32 * 1024 * 1024 && metadata_bytes + fsize <= 128 * 1024 * 1024,
                    "Installer metadata exceeds size limit");
            metadata_bytes += fsize;
            metadata_names.push_back(fields["Path"]);
            metadata_checks.emplace_back(path, fsize);
          } else {
            auto rel = path.lexically_relative(root_).generic_string();
            if (fsize <= 32 * 1024 * 1024)
              preview_candidates.emplace_back(rel, fsize);
            int fd = ::open(path.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
            require(fd >= 0, "Cannot index package file");
            close(fd);
          }
        }
        fields.clear();
      };
      std::string line;
      while (std::getline(lines, line)) {
        require(!cancel, "Installation cancelled");
        if (line.empty()) { entry(); continue; }
        auto split = line.find(" = ");
        require(split != std::string::npos && line.find('\r') == std::string::npos && line.find('\0') == std::string::npos,
                "Unsupported newline or malformed 7z filename/metadata");
        require(fields.emplace(line.substr(0, split), line.substr(split + 3)).second, "Duplicate 7z metadata field");
      }
      entry();
      if (!metadata_names.empty()) {
        auto listfile = root_ / ".native-7z-list.txt";
        {
          std::ofstream out(listfile, std::ios::binary);
          for (const auto& name : metadata_names) out << name << "\n";
          require(bool(out), "Cannot write 7z metadata list");
        }
        sevenzip_read({"x", "-y", "-bd", "-spd", "-scsUTF-8", "-sccUTF-8",
                       "-o" + root_.string(), "-i@" + listfile.string(), "--", input},
                      64 * 1024 * 1024, cancel);
        fs::remove(listfile);
        for (const auto& check : metadata_checks) {
          std::error_code ec;
          require(fs::is_regular_file(check.first, ec) && fs::file_size(check.first, ec) == check.second,
                  "Incomplete installer metadata");
          auto rel = check.first.lexically_relative(root_);
          if (key(rel).size() >= 22 && key(rel).substr(key(rel).size() - 22) == "fomod/moduleconfig.xml") {
            std::ifstream in(check.first);
            std::string xml((std::istreambuf_iterator<char>(in)), {});
            note_fomod_images(xml, rel.generic_string(), choice_previews);
          }
        }
        std::vector<std::pair<std::string, std::string>> preview_names;
        std::vector<std::pair<fs::path, uint64_t>> preview_checks;
        constexpr uint64_t kMaxTotalPreviewBytes = 512ull * 1024 * 1024;
        uint64_t preview_bytes = 0;
        for (const auto& candidate : preview_candidates) {
          if (!choice_previews.count(lower(candidate.first))) continue;
          if (candidate.second > 32 * 1024 * 1024) continue;
          if (preview_bytes + candidate.second > kMaxTotalPreviewBytes) continue;
          auto it = raw_paths_.find(lower(candidate.first));
          if (it == raw_paths_.end()) continue;
          preview_bytes += candidate.second;
          preview_names.emplace_back(it->second, candidate.first);
          preview_checks.emplace_back(root_ / candidate.first, candidate.second);
        }
        if (!preview_names.empty()) {
          auto listfile = root_ / ".native-7z-list.txt";
          {
            std::ofstream out(listfile, std::ios::binary);
            for (const auto& name : preview_names) out << name.first << "\n";
            require(bool(out), "Cannot write 7z preview list");
          }
          sevenzip_read({"x", "-y", "-bd", "-spd", "-scsUTF-8", "-sccUTF-8",
                         "-o" + root_.string(), "-i@" + listfile.string(), "--", input},
                        64 * 1024 * 1024, cancel);
          fs::remove(listfile);
          // 7z writes the archive spelling. Stage files use the normalized path.
          for (const auto& name : preview_names) {
            std::string raw_rel;
            if (!safe_package_path(name.first, raw_rel)) continue;
            auto written = root_ / raw_rel;
            auto staged = root_ / name.second;
            if (written != staged) {
              std::error_code ec;
              fs::rename(written, staged, ec);
            }
          }
          for (const auto& check : preview_checks) {
            std::error_code ec;
            if (!fs::is_regular_file(check.first, ec) || fs::file_size(check.first, ec) != check.second) {
              fs::remove(check.first, ec);
            }
          }
        }
      }
    } else if (selected && !raw_paths_.empty() && lower(fs::path(input).extension().string()) == ".7z") {
      auto listfile = root_ / ".native-7z-list.txt";
      {
        std::ofstream out(listfile, std::ios::binary);
        for (const auto& norm : *selected) {
          auto it = raw_paths_.find(norm);
          require(it != raw_paths_.end(), "Selected package file is missing");
          out << it->second << "\n";
          ++count;
        }
        require(bool(out), "Cannot write 7z extraction list");
      }
      sevenzip_read({"x", "-y", "-bd", "-spd", "-scsUTF-8", "-sccUTF-8",
                     "-o" + root_.string(), "-i@" + listfile.string(), "--", input},
                    128 * 1024 * 1024, cancel);
      fs::remove(listfile);
      for (const auto& norm : *selected) {
        auto it = raw_paths_.find(norm);
        std::string rel;
        require(it != raw_paths_.end() && safe_package_path(it->second, rel), "Selected package file is missing");
        auto extracted_file = root_ / rel;
        std::error_code ec;
        require(fs::is_regular_file(extracted_file, ec) && !fs::is_symlink(extracted_file, ec),
                "Selected package file is missing");
        account(fs::file_size(extracted_file, ec));
      }
    } else {
      auto ext = lower(fs::path(input).extension().string());
      require(ext == ".zip" || ext == ".7z" || ext == ".rar",
              "Choose a folder, ZIP, 7z or RAR archive");
      a = archive_read_new();
      require(a, "Cannot initialize archive reader");
      archive_read_support_filter_all(a);
      archive_read_support_format_zip(a);
      archive_read_support_format_7zip(a);
      archive_read_support_format_rar(a);
      archive_read_support_format_rar5(a);
      // Treat ZIP metadata as ordinary entries, then exclude transport junk.
      require(archive_read_set_options(a, "zip:!mac-ext") == ARCHIVE_OK,
              "Cannot configure ZIP metadata handling");
      require(archive_read_open_filename(a, input.c_str(), 65536) == ARCHIVE_OK,
              "Cannot open archive");
      struct archive_entry *entry;
      int status;
      while ((status = archive_read_next_header(a, &entry)) == ARCHIVE_OK) {
        const char *raw = archive_entry_pathname_utf8(entry);
        if (!raw)
          raw = archive_entry_pathname(entry);
        require(raw, "Archive contains an invalid filename");
        require(!archive_entry_is_encrypted(entry) &&
                    !archive_entry_symlink(entry) &&
                    !archive_entry_hardlink(entry),
                "Encrypted archives and package links are unsupported");
        auto type = archive_entry_filetype(entry);
        require(type == AE_IFREG || type == AE_IFDIR,
                "Archive contains a special file");
        std::string rawpath = raw;
        if (rawpath == "." || rawpath == "./")
          continue;
        if (type == AE_IFREG) {
          require(archive_entry_size_is_set(entry) && archive_entry_size(entry) >= 0,
                  "Archive contains an unknown expanded file size");
          account_declared(archive_entry_size(entry));
        }
        auto dst = target(rawpath, type == AE_IFDIR);
        if (dst.empty() || type == AE_IFDIR) {
          archive_read_data_skip(a);
          continue;
        }
        auto rel = dst.lexically_relative(root_).generic_string();
        bool descriptor = choices_only && key(fs::path(rel)).size() >= 22 &&
            key(fs::path(rel)).substr(key(fs::path(rel)).size() - 22) == "fomod/moduleconfig.xml";
        bool keep = needed(rel);
        if (!keep && choices_only && archive_entry_size(entry) <= 32 * 1024 * 1024)
          preview_candidates.emplace_back(rel, (uint64_t)archive_entry_size(entry));
        if (!keep) {
          if (choices_only) {
            int fd = ::open(dst.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
            require(fd >= 0, "Cannot index package file");
            close(fd);
          }
          require(archive_read_data_skip(a) == ARCHIVE_OK, "Cannot skip archive payload");
          continue;
        }
        std::ofstream out(dst, std::ios::binary);
        require(bool(out), "Cannot create staged file");
        const void *buff = nullptr;
        size_t size = 0;
        la_int64_t offset = 0;
        int status_data = ARCHIVE_OK;
        while ((status_data = archive_read_data_block(a, &buff, &size, &offset)) == ARCHIVE_OK) {
          account(size);
          out.seekp(offset);
          out.write(static_cast<const char *>(buff), size);
          require(bool(out), "Cannot write staged file");
          if (descriptor && fomod_xml.size() < 2 * 1024 * 1024) {
            size_t take = std::min(size, static_cast<size_t>(2 * 1024 * 1024 - fomod_xml.size()));
            fomod_xml.append(static_cast<const char *>(buff), take);
          }
        }
        require(status_data == ARCHIVE_EOF, "Corrupt or unsupported archive data");
        if (descriptor) fomod_rel = rel;
      }
      if (choices_only && !fomod_xml.empty())
        note_fomod_images(fomod_xml, fomod_rel, choice_previews);
      require(status == ARCHIVE_EOF,
              "Corrupt, multipart or unsupported archive");
      archive_read_free(a);
      a = nullptr;
      if (choices_only && !choice_previews.empty() && !preview_candidates.empty()) {
        a = archive_read_new();
        require(a && archive_read_support_filter_all(a) == ARCHIVE_OK, "Cannot initialize archive reader");
        archive_read_support_format_zip(a);
        archive_read_support_format_7zip(a);
        archive_read_support_format_rar(a);
        archive_read_support_format_rar5(a);
        require(archive_read_set_options(a, "zip:!mac-ext") == ARCHIVE_OK &&
                    archive_read_open_filename(a, input.c_str(), 65536) == ARCHIVE_OK,
                "Cannot reopen archive for installer previews");
        while ((status = archive_read_next_header(a, &entry)) == ARCHIVE_OK) {
          const char *raw = archive_entry_pathname_utf8(entry);
          if (!raw) raw = archive_entry_pathname(entry);
          std::string rel;
          auto preview = raw && safe_package_path(raw, rel) ? choice_previews.find(lower(rel)) : choice_previews.end();
          if (preview == choice_previews.end()) {
            archive_read_data_skip(a);
            continue;
          }
          auto dst = root_ / preview->second;
          std::error_code ec;
          if (fs::is_regular_file(dst, ec) && fs::file_size(dst, ec) != 0) {
            archive_read_data_skip(a);
            continue;
          }
          std::ofstream out(dst, std::ios::binary);
          require(bool(out), "Cannot create staged preview: " + preview->second);
          const void *buff = nullptr;
          size_t size = 0;
          la_int64_t offset = 0;
          int status_data = ARCHIVE_OK;
          while ((status_data = archive_read_data_block(a, &buff, &size, &offset)) == ARCHIVE_OK) {
            account(size);
            out.seekp(offset);
            out.write(static_cast<const char *>(buff), size);
            require(bool(out), "Cannot write staged preview");
          }
          require(status_data == ARCHIVE_EOF, "Corrupt or unsupported archive data");
        }
        require(status == ARCHIVE_EOF, "Corrupt, multipart or unsupported archive");
        archive_read_free(a);
        a = nullptr;
      }
    }
    require(count > 0, "Package has no content");
    error.clear();
    return true;
  } catch (const std::exception &e) {
    if (a)
      archive_read_free(a);
    if (!root_.empty()) {
      std::error_code ec;
      fs::remove_all(root_, ec);
      root_.clear();
    }
    error = e.what();
    return false;
  }
}
Layout inspect_layout(const fs::path &root) {
  Layout result;
  std::vector<fs::path> roots;
  for (fs::recursive_directory_iterator i(root), end; i != end; ++i) {
    if (i.depth() > 5) {
      i.disable_recursion_pending();
      continue;
    }
    if (i->is_directory() && excluded(i->path().lexically_relative(root))) {
      i.disable_recursion_pending();
      continue;
    }
    if (i->is_regular_file()) {
      auto rel = i->path().lexically_relative(root);
      auto k = key(rel);
      if (lower(i->path().filename().string()) == "wizard.txt")
        result.wizard = true;
      if (k.size() >= 22 &&
          k.substr(k.size() - 22) == "fomod/moduleconfig.xml") {
        require(result.fomod.empty(),
                "Multiple FOMOD installers; choose a prepared package");
        result.fomod = rel.generic_string();
      }
    }
    if (i->is_directory()) {
      auto name = lower(i->path().filename().string());
      if (name == "gamedata" || name == "db") {
        i.disable_recursion_pending();
        continue;
      }
      if (content(i->path()))
        roots.push_back(i->path());
    }
  }
  if (content(root) && roots.empty())
    result.simple_root = ".";
  else if (!content(root) && roots.size() == 1)
    result.simple_root = roots[0].lexically_relative(root).generic_string();
  if (content(root) && !roots.empty())
    result.subpackages.push_back(".");
  for (auto &r : roots)
    result.subpackages.push_back(r.lexically_relative(root).generic_string());
  std::sort(result.subpackages.begin(), result.subpackages.end());
  return result;
}
std::map<std::string, std::string>
map_subpackages(const fs::path &root, const std::vector<std::string> &selected,
                std::string &error) {
  std::map<std::string, std::string> result;
  try {
    for (auto &s : selected) {
      std::string rel;
      require(s == "." || safe_package_path(s, rel), "Invalid subpackage root");
      auto dir = s == "." ? root : root / rel;
      require(fs::is_directory(dir), "Subpackage folder missing");
      for (auto &e : fs::recursive_directory_iterator(dir)) {
        if (!e.is_regular_file())
          continue;
        auto local = e.path().lexically_relative(dir);
        if (excluded(local))
          continue;
        auto first = lower(local.begin()->string());
        bool metadata = std::distance(local.begin(), local.end()) == 1 &&
                        (first == "meta.ini" || first == "readme" ||
                         first.rfind("readme.", 0) == 0 || first == "license" ||
                         first.rfind("license.", 0) == 0);
        if (first != "gamedata" && first != "db" && !metadata)
          continue;
        std::string dest = local.generic_string(),
                    src = e.path().lexically_relative(root).generic_string();
        // Later selected subpackages override earlier ones, matching BAIN
        // subpackage order.
        auto k = lower(dest);
        for (auto i = result.begin(); i != result.end();)
          if (lower(i->first) == k)
            i = result.erase(i);
          else
            ++i;
        result[dest] = src;
      }
    }
    require(!result.empty(), "Selection has no gamedata/db files");
    error.clear();
    return result;
  } catch (const std::exception &e) {
    error = e.what();
    return {};
  }
}
bool PackageStage::publish(const std::string &name,
                           const std::map<std::string, std::string> &mapping,
                           const std::string &mods, std::atomic_bool &cancel,
                           std::string &error) {
  fs::path output;
  try {
    require(!deferred_, "Extract selected package files before publishing");
    std::string valid;
    require(safe_package_path(name, valid) && valid == name &&
                name.find('/') == std::string::npos && name.front() != '.',
            "Invalid mod name");
    require(!mapping.empty(), "No install files selected");
    for (auto &e : fs::directory_iterator(mods))
      require(lower(e.path().filename().string()) != lower(name),
              "A mod with that name already exists");
    output = root_ / ".native-output";
    require(!fs::exists(output), "Staging output already exists");
    fs::create_directory(output);
    std::unordered_set<std::string> keys, created_dirs;
    std::unordered_map<std::string, std::unordered_map<std::string, fs::path>> dir_cache;
    auto resolve_case = [&](const fs::path &rel) -> fs::path {
      fs::path p = root_;
      std::error_code ec;
      for (const auto &c : rel) {
        auto k = p.string();
        auto found = dir_cache.find(k);
        if (found == dir_cache.end()) {
          std::unordered_map<std::string, fs::path> entries;
          for (fs::directory_iterator i(p, ec), end; !ec && i != end; i.increment(ec))
            entries.emplace(lower(i->path().filename().string()), i->path());
          found = dir_cache.emplace(std::move(k), std::move(entries)).first;
        }
        auto child = found->second.find(lower(c.string()));
        if (child == found->second.end())
          return {};
        p = child->second;
      }
      return p;
    };
    for (auto &pair : mapping) {
      require(!cancel, "Installation cancelled");
      std::string dst, src;
      require(safe_package_path(pair.first, dst) &&
                  safe_package_path(pair.second, src),
              "Unsafe install mapping");
      require(keys.insert(lower(dst)).second, "Duplicate install destination");
      auto source = resolve_case(src);
      require(!source.empty() && fs::is_regular_file(source) &&
                  !fs::is_symlink(source),
              "Mapped source file missing: " + src);
      auto target = output / dst;
      auto parent = target.parent_path();
      if (created_dirs.insert(parent.generic_string()).second)
        fs::create_directories(parent);
      stage_file_copy(source, target);
    }
    require(!cancel, "Installation cancelled");
    // Darwin's exclusive rename prevents another installer/name race from
    // replacing a mod.
    require(renamex_np(output.c_str(), (fs::path(mods) / name).c_str(),
                       RENAME_EXCL) == 0,
            "Cannot publish mod (name exists or directory not writable)");
    output.clear();
    error.clear();
    return true;
  } catch (const std::exception &e) {
    if (!output.empty()) {
      std::error_code ec;
      fs::remove_all(output, ec);
    }
    error = e.what();
    return false;
  }
}
namespace {
ConflictInventory::Layer layer_inventory(const std::string &path, bool metadata,
                                         std::atomic_bool &cancel,
                                         ConflictInventory &store) {
  auto *cache = &store;
  if (path.empty())
    return {};
  auto cacheKey = path + (metadata ? "/mod" : "/base");
  {
    std::lock_guard<std::mutex> guard(cache->mutex);
    auto found = cache->layers.find(cacheKey);
    if (found != cache->layers.end())
      return found->second;
  }
  ConflictInventory::Layer layer;
  std::set<std::string> seen;
  try {
    for (fs::recursive_directory_iterator i(path), end; i != end; ++i) {
      if (cancel)
        return {};
      auto rel = i->path().lexically_relative(path);
      auto k = key(rel);
      bool skip = false;
      for (const auto &component : rel) {
        auto c = lower(component.string());
        if (c == ".git" || c.rfind(".native-", 0) == 0 || c.rfind(".meta.ini.native-", 0) == 0 ||
            (c.size() >= 9 && c.substr(c.size() - 9) == ".mohidden"))
          skip = true;
      }
      if (skip || (metadata && k == "meta.ini") ||
          (!metadata && (k == "appdata" || k == "appdata_darwin"))) {
        if (i->is_directory())
          i.disable_recursion_pending();
        continue;
      }
      if (i->is_symlink()) {
        if (i->is_directory())
          i.disable_recursion_pending();
        layer.warning = "Symlink content not scanned";
        continue;
      }
      if (!seen.insert(k).second) {
        layer.warning = "Ambiguous case-colliding paths";
        continue;
      }
      if (i->is_directory() || i->is_regular_file())
        layer.entries.push_back({k, i->is_directory()});
    }
  } catch (const std::exception &e) {
    layer.warning = e.what();
  }
  if (!cancel) {
    std::lock_guard<std::mutex> guard(cache->mutex);
    cache->layers[cacheKey] = layer;
  }
  return layer;
  }
} // namespace
bool game_loaded(const std::string &key) {
  auto top = key.substr(0, key.find('/'));
  return top == "gamedata" || top == "db" || top == "appdata";
}
static bool matches_mod_ignore(const std::string &key,
                               const std::vector<std::string> &ignore) {
  if (ignore.empty())
    return false;
  auto name = key.substr(key.find_last_of('/') + 1);
  for (auto &pattern : ignore) {
    if (pattern.empty())
      continue;
    auto &subject = pattern.find('/') == std::string::npos ? name : key;
    if (!fnmatch(pattern.c_str(), subject.c_str(), FNM_CASEFOLD))
      return true;
  }
  return false;
}
bool conflict_ignored(const std::string &key,
                      const std::vector<std::string> &ignore) {
  return !game_loaded(key) || matches_mod_ignore(key, ignore);
}
std::vector<ConflictStatus>
scan_conflicts(const std::vector<ConflictLayer> &layers,
               const std::string &overwrite, const std::string &base,
               std::atomic_bool &cancel,
               std::shared_ptr<ConflictInventory> cache,
               const std::vector<std::string> &ignore) {
  std::vector<ConflictStatus> result(layers.size());
  if (!cache)
    cache = std::make_shared<ConflictInventory>();
  auto inventory = [&](const std::string &path, bool metadata) {
    return layer_inventory(path, metadata, cancel, *cache);
  };
  try {
    std::map<std::string, std::vector<size_t>> files, dirs;
    std::vector<std::set<std::string>> neighbors(layers.size());
    for (size_t n = 0; n < layers.size(); ++n) {
      if (cancel)
        return {};
      if (!layers[n].enabled)
        continue;
      auto layer = inventory(layers[n].path, true);
      result[n].warning = layer.warning;
      for (auto &e : layer.entries)
        if (!conflict_ignored(e.key, ignore)) {
          if (!e.directory)
            ++result[n].eligible_files;
          (e.directory ? dirs : files)[e.key].push_back(n);
        }
    }
    // Read overwrite inventory once, rather than repeatedly enumerating it per
    // path.
    std::error_code overwriteError;
    bool overwriteExists =
        !overwrite.empty() && fs::exists(overwrite, overwriteError);
    auto overwriteFiles = (overwriteExists || overwriteError)
                              ? inventory(overwrite, true)
                              : ConflictInventory::Layer{};
    std::set<std::string> shadowed, overwriteDirs;
    for (auto &e : overwriteFiles.entries)
      if (!conflict_ignored(e.key, ignore))
        (e.directory ? overwriteDirs : shadowed).insert(e.key);
    // Only probe game paths supplied by mods. Cache directory spellings within
    // this scan.
    std::map<std::string, std::map<std::string, fs::path>> baseDirectories;
    auto basePath = [&](const std::string &relative) {
      fs::path current = base;
      if (base.empty())
        return fs::path{};
      for (const auto &part : fs::path(relative)) {
        auto k = current.string();
        auto found = baseDirectories.find(k);
        if (found == baseDirectories.end()) {
          std::map<std::string, fs::path> entries;
          std::error_code ec;
          for (fs::directory_iterator i(current, ec), end; !ec && i != end;
               i.increment(ec))
            entries.emplace(lower(i->path().filename().string()), i->path());
          if (ec)
            throw std::runtime_error(
                "Cannot inspect original game directory: " + current.string());
          found = baseDirectories.emplace(k, std::move(entries)).first;
        }
        auto child = found->second.find(lower(part.string()));
        if (child == found->second.end())
          return fs::path{};
        current = child->second;
      }
      return current;
    };
    for (auto &pair : files) {
      if (cancel)
        return {};
      auto &owners = pair.second;
      bool shape = dirs.count(pair.first) || overwriteDirs.count(pair.first);
      if (shape) {
        for (auto owner : owners)
          result[owner].warning = "File/directory collision";
        for (auto owner : dirs[pair.first])
          result[owner].warning = "File/directory collision";
      }
      bool shadow = shadowed.count(pair.first);
      auto original = basePath(pair.first);
      bool baseFile = !original.empty() && fs::is_regular_file(original);
      if (!original.empty() && fs::is_directory(original))
        for (auto owner : owners)
          result[owner].warning = "File/directory collision with original game";
      if (!overwriteFiles.warning.empty())
        for (auto owner : owners)
          result[owner].warning = overwriteFiles.warning;
      if (!shadow && !owners.empty()) {
        size_t winner = owners.back();
        ++result[winner].surviving_files;
      }
      if (owners.size() < 2 && !shadow && !baseFile)
        continue;
      for (size_t n : owners) {
        if (!shadow && n == owners.back())
          ++result[n].wins;
        else
          ++result[n].losses;
        auto &peers = neighbors[n];
        if (shadow)
          peers.insert("Overwrite");
        if (baseFile)
          peers.insert("Original game");
        for (auto other : owners)
          if (other != n)
            peers.insert(layers[other].name);
      }
    }
    for (size_t n = 0; n < layers.size(); ++n) {
      result[n].peers.assign(neighbors[n].begin(), neighbors[n].end());
      if (layers[n].enabled && result[n].eligible_files > 0 &&
          result[n].surviving_files == 0 && result[n].warning.empty()) {
        result[n].fully_shadowed = true;
      }
    }
  } catch (const std::exception &e) {
    for (auto &status : result)
      status.warning = e.what();
  }
  return result;
}
namespace {
fs::path find_path(const std::string &root, const std::string &relative) {
  if (root.empty())
    return {};
  try {
    return case_path(root, relative);
  } catch (const std::exception &) {
    return {};
  }
}
bool read_up_to(int fd, char *buffer, size_t wanted, size_t &got) {
  got = 0;
  while (got < wanted) {
    ssize_t n = read(fd, buffer + got, wanted - got);
    if (n < 0) {
      if (errno == EINTR)
        continue;
      return false;
    }
    if (n == 0)
      break;
    got += static_cast<size_t>(n);
  }
  return true;
}
bool files_identical(const fs::path &a, const fs::path &b, std::atomic_bool &cancel) {
  struct stat sa{}, sb{};
  if (stat(a.c_str(), &sa) != 0 || stat(b.c_str(), &sb) != 0)
    return false;
  if (!S_ISREG(sa.st_mode) || !S_ISREG(sb.st_mode) || sa.st_size != sb.st_size)
    return false;
  if (sa.st_size == 0)
    return true;
  if (sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino)
    return true;
  struct ScopedFd {
    int fd;
    explicit ScopedFd(const char *p) : fd(open(p, O_RDONLY)) {}
    ~ScopedFd() {
      if (fd >= 0)
        close(fd);
    }
  } fa(a.c_str()), fb(b.c_str());
  if (fa.fd < 0 || fb.fd < 0)
    return false;
  std::vector<char> ba(65536), bb(65536);
  uint64_t remaining = static_cast<uint64_t>(sa.st_size);
  while (remaining > 0) {
    if (cancel.load(std::memory_order_relaxed))
      return false;
    size_t chunk = static_cast<size_t>(std::min<uint64_t>(remaining, ba.size()));
    size_t ga = 0, gb = 0;
    if (!read_up_to(fa.fd, ba.data(), chunk, ga) ||
        !read_up_to(fb.fd, bb.data(), chunk, gb) ||
        ga != chunk || gb != chunk)
      return false;
    if (std::memcmp(ba.data(), bb.data(), chunk) != 0)
      return false;
    remaining -= chunk;
  }
  return true;
}
const char *const vanilla_scripts[] = {
#include "mod_vanilla_scripts.inc"
};
// Blanks comments and string literals, keeping line structure.
std::string strip_lua(const std::string &in) {
  std::string out = in;
  auto blank = [&](size_t from, size_t to) {
    for (size_t k = from; k < to && k < out.size(); ++k)
      if (out[k] != '\n')
        out[k] = ' ';
  };
  auto long_close = [&](size_t open, size_t &level) -> bool {
    // open points at '['; long brackets are [[ or [=*[
    size_t k = open + 1;
    level = 0;
    while (k < in.size() && in[k] == '=')
      ++level, ++k;
    return k < in.size() && in[k] == '[';
  };
  for (size_t i = 0; i < in.size();) {
    size_t level;
    if (in.compare(i, 2, "--") == 0) {
      if (i + 2 < in.size() && in[i + 2] == '[' && long_close(i + 2, level)) {
        auto close = "]" + std::string(level, '=') + "]";
        auto end = in.find(close, i);
        end = end == std::string::npos ? in.size() : end + close.size();
        blank(i, end);
        i = end;
      } else {
        auto end = in.find('\n', i);
        end = end == std::string::npos ? in.size() : end;
        blank(i, end);
        i = end;
      }
    } else if (in[i] == '"' || in[i] == '\'') {
      char q = in[i];
      size_t k = i + 1;
      while (k < in.size() && in[k] != q && in[k] != '\n')
        k += in[k] == '\\' ? 2 : 1;
      blank(i, k + 1);
      i = k + 1;
    } else if (in[i] == '[' && long_close(i, level)) {
      auto close = "]" + std::string(level, '=') + "]";
      auto end = in.find(close, i);
      end = end == std::string::npos ? in.size() : end + close.size();
      blank(i, end);
      i = end;
    } else
      ++i;
  }
  return out;
}
bool ident_start(char c) { return std::isalpha((unsigned char)c) || c == '_'; }
bool ident_char(char c) { return std::isalnum((unsigned char)c) || c == '_'; }
std::string ident(const std::string &line, size_t &k) {
  size_t from = k;
  if (k >= line.size() || !ident_start(line[k]))
    return {};
  while (k < line.size() && ident_char(line[k]))
    ++k;
  return line.substr(from, k - from);
}
void spaces(const std::string &line, size_t &k) {
  while (k < line.size() && (line[k] == ' ' || line[k] == '\t' || line[k] == '\r'))
    ++k;
}
// Returns "module.member" for a patch statement at the start of a line.
std::string patch_target(const std::string &line) {
  size_t k = 0;
  spaces(line, k);
  bool function = line.compare(k, 8, "function") == 0 && k + 8 < line.size() &&
                  (line[k + 8] == ' ' || line[k + 8] == '\t');
  if (function) {
    k += 8;
    spaces(line, k);
  }
  auto module = ident(line, k);
  if (module.empty() || k >= line.size() || line[k] != '.')
    return {};
  ++k;
  auto member = ident(line, k);
  if (member.empty())
    return {};
  spaces(line, k);
  if (function ? (k < line.size() && line[k] == '(')
               : (k < line.size() && line[k] == '=' &&
                  (k + 1 >= line.size() || line[k + 1] != '=')))
    return module + "." + member;
  return {};
}
uint16_t read_le16(const unsigned char* bytes) {
  return uint16_t(bytes[0]) | (uint16_t(bytes[1]) << 8);
}
uint32_t read_le32(const unsigned char* bytes) {
  return uint32_t(bytes[0]) | (uint32_t(bytes[1]) << 8) |
         (uint32_t(bytes[2]) << 16) | (uint32_t(bytes[3]) << 24);
}
bool archive_script_name(std::string name, std::string& module) {
  std::replace(name.begin(), name.end(), '\\', '/');
  name = lower(std::move(name));
  while (!name.empty() && name.front() == '/') name.erase(name.begin());
  constexpr std::string_view scriptRoot = "scripts/";
  constexpr std::string_view gameScriptRoot = "gamedata/scripts/";
  if (name.rfind(gameScriptRoot, 0) == 0)
    name.erase(0, gameScriptRoot.size());
  else if (name.rfind(scriptRoot, 0) == 0)
    name.erase(0, scriptRoot.size());
  else
    return false;
  fs::path relative(name);
  if (relative.empty() || relative.extension() != ".script") return false;
  module = lower(relative.stem().string());
  return !module.empty();
}
void scan_script_text(ConflictInventory::Scripts& scanned, const std::string& own,
                      const std::string& source, const std::string& provider = {}) {
  scanned.modules.insert(own);
  auto text = strip_lua(source);
  for (size_t p = 0; p < text.size();) {
    auto end = text.find('\n', p);
    if (end == std::string::npos) end = text.size();
    auto target = patch_target(text.substr(p, end - p));
    auto dot = target.find('.');
    if (!target.empty()) {
      auto module = lower(target.substr(0, dot));
      if (module != own) {
        auto normalized = module + target.substr(dot);
        scanned.targets.insert(normalized);
        if (!provider.empty()) scanned.target_sources[normalized].insert(provider);
      }
    }
    p = end + 1;
  }
}
// X-Ray db archives contain ordinary chunks. Chunk 1 is the file catalog; its
// records point at raw or LZO-compressed payloads elsewhere in the same file.
void scan_archive_scripts(const fs::path& archive, std::atomic_bool& cancel,
                          ConflictInventory::Scripts& scanned,
                          const std::string& provider) {
  constexpr uint32_t compressedChunk = 1u << 31;
  constexpr uint32_t catalogChunk = 1;
  constexpr uint64_t maxScriptSize = 8ull * 1024 * 1024;
  std::error_code ec;
  uint64_t archiveSize = fs::file_size(archive, ec);
  if (ec || archiveSize < 8) return;
  std::ifstream in(archive, std::ios::binary);
  if (!in) return;
  uint64_t nextChunk = 0;
  while (!cancel && nextChunk + 8 <= archiveSize) {
    in.clear();
    in.seekg(static_cast<std::streamoff>(nextChunk));
    unsigned char header[8];
    if (!in.read(reinterpret_cast<char*>(header), sizeof header)) return;
    uint32_t id = read_le32(header), size = read_le32(header + 4);
    uint64_t data = nextChunk + 8, end = data + size;
    if (end < data || end > archiveSize) return;
    nextChunk = end;
    if ((id & ~compressedChunk) != catalogChunk) continue;
    std::vector<unsigned char> catalog;
    uint64_t catalogBegin = data;
    uint64_t catalogEnd = end;
    if (id & compressedChunk) {
      if (size < 5) return;
      in.clear();
      in.seekg(static_cast<std::streamoff>(data));
      std::vector<unsigned char> compressed(size);
      if (!in.read(reinterpret_cast<char*>(compressed.data()), compressed.size())) return;
      uint32_t declaredSize = read_le32(compressed.data());
      if (!declaredSize || declaredSize > 64 * 1024 * 1024) return;
      catalog.resize(declaredSize);
      if (!xr_launcher_lzhuf_decompress(compressed.data(), unsigned(compressed.size()),
                                        catalog.data(), declaredSize)) return;
      catalogBegin = 0;
      catalogEnd = catalog.size();
    }
    uint64_t cursor = catalogBegin;
    while (!cancel && cursor + 2 <= catalogEnd) {
      in.clear();
      unsigned char length[2];
      if (catalog.empty()) {
        in.seekg(static_cast<std::streamoff>(cursor));
        if (!in.read(reinterpret_cast<char*>(length), sizeof length)) return;
      } else {
        std::memcpy(length, catalog.data() + cursor, sizeof length);
      }
      uint16_t recordSize = read_le16(length);
      cursor += 2;
      if (recordSize < 16 || recordSize > 4096 || cursor + recordSize > catalogEnd) return;
      std::vector<unsigned char> record(recordSize);
      if (catalog.empty()) {
        if (!in.read(reinterpret_cast<char*>(record.data()), record.size())) return;
      } else {
        std::copy_n(catalog.data() + cursor, record.size(), record.data());
      }
      cursor += recordSize;
      uint32_t realSize = read_le32(record.data());
      uint32_t packedSize = read_le32(record.data() + 4);
      size_t nameSize = record.size() - 16;
      std::string name(reinterpret_cast<const char*>(record.data() + 12), nameSize);
      uint32_t offset = read_le32(record.data() + 12 + nameSize);
      std::string module;
      if (!archive_script_name(std::move(name), module)) continue;
      scanned.modules.insert(module);
      if (!realSize || realSize > maxScriptSize || !packedSize ||
          uint64_t(offset) + packedSize > archiveSize) continue;
      auto catalogPosition = in.tellg();
      std::vector<unsigned char> packed(packedSize);
      in.clear();
      in.seekg(offset);
      if (!in.read(reinterpret_cast<char*>(packed.data()), packed.size())) return;
      std::string script;
      if (realSize == packedSize)
        script.assign(reinterpret_cast<const char*>(packed.data()), packed.size());
      else {
        script.resize(realSize);
        lzo_uint decoded = realSize;
        int result = xr_launcher_lzo1x_decompress_safe(
            packed.data(), packed.size(), reinterpret_cast<lzo_bytep>(script.data()), &decoded, nullptr);
        if (result != LZO_E_OK || decoded != realSize) script.clear();
      }
      if (!script.empty()) scan_script_text(scanned, module, script, provider);
      if (catalog.empty()) {
        in.clear();
        in.seekg(catalogPosition);
      }
    }
    return;
  }
}
void scan_mod_archives(const std::string& root, std::atomic_bool& cancel,
                       ConflictInventory::Scripts& scanned, bool base) {
  std::error_code ec;
  std::vector<fs::path> roots;
  for (const char* relative : {"db", "gamedata/db"}) {
    auto db = find_path(root, relative);
    if (!db.empty() && fs::is_directory(db, ec)) roots.push_back(std::move(db));
  }
  if (roots.empty()) return;
  std::vector<fs::path> archives;
  for (const auto& db : roots) {
    for (fs::recursive_directory_iterator it(db, fs::directory_options::skip_permission_denied, ec), end;
         !cancel && !ec && it != end; it.increment(ec)) {
      if (it->is_symlink(ec)) { if (it->is_directory(ec)) it.disable_recursion_pending(); continue; }
      if (!it->is_regular_file(ec)) continue;
      auto extension = lower(it->path().extension().string());
      if (extension.rfind(".db", 0) == 0 || extension.rfind(".xdb", 0) == 0)
        archives.push_back(it->path());
    }
  }
  std::sort(archives.begin(), archives.end());
  for (const auto& archive : archives) {
    if (cancel) return;
    auto provider = base ? "anomaly - " + archive.filename().string() : std::string{};
    scan_archive_scripts(archive, cancel, scanned, provider);
  }
}
} // namespace
std::vector<ConflictFile>
conflict_details(const std::vector<ConflictLayer> &layers, size_t index,
                 const std::string &overwrite, const std::string &base,
                 std::atomic_bool &cancel,
                 std::shared_ptr<ConflictInventory> cache,
                 const std::vector<std::string> &ignore) {
  std::vector<ConflictFile> out;
  if (index >= layers.size() || !layers[index].enabled)
    return out;
  if (!cache)
    cache = std::make_shared<ConflictInventory>();
  std::map<std::string, std::vector<size_t>> owners;
  for (auto &e : layer_inventory(layers[index].path, true, cancel, *cache).entries)
    if (!e.directory && !conflict_ignored(e.key, ignore))
      owners[e.key];
  for (size_t n = 0; n < layers.size(); ++n) {
    if (cancel)
      return {};
    if (!layers[n].enabled)
      continue;
    for (auto &e : layer_inventory(layers[n].path, true, cancel, *cache).entries) {
      auto found = owners.find(e.key);
      if (!e.directory && found != owners.end())
        found->second.push_back(n);
    }
  }
  std::set<std::string> shadowed;
  std::error_code ec;
  if (!overwrite.empty() && fs::exists(overwrite, ec))
    for (auto &e : layer_inventory(overwrite, true, cancel, *cache).entries)
      if (!e.directory)
        shadowed.insert(e.key);
  const std::string cleanOwnRoot = fs::path(layers[index].path).lexically_normal().string();
  for (auto &pair : owners) {
    if (cancel)
      return {};
    bool shadow = shadowed.count(pair.first);
    auto original = find_path(base, pair.first);
    bool baseFile = !original.empty() && fs::is_regular_file(original, ec);
    if (pair.second.size() < 2 && !shadow && !baseFile)
      continue;
    ConflictFile file;
    file.key = pair.first;
    fs::path ownPath = find_path(cleanOwnRoot, pair.first);
    file.path = ownPath.string();
    if (!ownPath.empty()) {
      auto rel = ownPath.lexically_relative(cleanOwnRoot).generic_string();
      if (!rel.empty() && rel != "." && rel.rfind("..", 0) != 0)
        file.relative = std::move(rel);
    }
    if (file.relative.empty())
      file.relative = pair.first;
    file.wins = !shadow && pair.second.back() == index;
    if (!file.wins) {
      file.winner = shadow ? "Overwrite" : layers[pair.second.back()].name;
      fs::path winnerPath = find_path(shadow ? overwrite : layers[pair.second.back()].path, pair.first);
      file.identical_to_winner = !ownPath.empty() && !winnerPath.empty() &&
                                 files_identical(ownPath, winnerPath, cancel);
      if (cancel)
        return {};
    }
    if (baseFile) {
      file.others.push_back("Original game");
      if (file.wins && !ownPath.empty() && files_identical(ownPath, original, cancel))
        file.identical_others.insert("Original game");
      if (cancel)
        return {};
    }
    for (auto n : pair.second)
      if (n != index) {
        file.others.push_back(layers[n].name);
        if (file.wins && !ownPath.empty()) {
          fs::path otherPath = find_path(layers[n].path, pair.first);
          if (!otherPath.empty() && files_identical(ownPath, otherPath, cancel))
            file.identical_others.insert(layers[n].name);
          if (cancel)
            return {};
        }
      }
    if (shadow)
      file.others.push_back("Overwrite");
    out.push_back(std::move(file));
  }
  return out;
}
ScriptPatches scan_script_patches(const std::vector<ConflictLayer> &layers,
                                  const std::string &base,
                                  std::atomic_bool &cancel,
                                  std::shared_ptr<ConflictInventory> cache) {
  if (!cache) cache = std::make_shared<ConflictInventory>();
  ScriptPatches result;
  result.shared.assign(layers.size(), 0);
  std::set<std::string> modules;
  for (auto *name : vanilla_scripts)
    modules.insert(name);
  auto scripts = [&](const std::string &root) {
    std::vector<fs::path> files;
    auto dir = find_path(root, "gamedata/scripts");
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(dir, ec))
      return files;
    for (fs::directory_iterator i(dir, ec), end; !ec && i != end; i.increment(ec)) {
      auto name = lower(i->path().filename().string());
      if (name.size() > 7 && name.substr(name.size() - 7) == ".script" &&
          i->is_regular_file(ec))
        files.push_back(i->path());
    }
    return files;
  };
  auto inventory = [&](const std::string &root, bool mod) {
    auto cacheKey = root + (mod ? "/mod" : "/base");
    {
      std::lock_guard<std::mutex> guard(cache->mutex);
      auto found = cache->scripts.find(cacheKey);
      if (found != cache->scripts.end()) return found->second;
    }
    ConflictInventory::Scripts scanned;
    for (auto &file : scripts(root)) {
      if (cancel) return ConflictInventory::Scripts{};
      auto own = lower(file.stem().string());
      if (!mod) { scanned.modules.insert(own); continue; }
      std::error_code ec;
      if (fs::file_size(file, ec) > 8 * 1024 * 1024 || ec) {
        scanned.modules.insert(own); continue;
      }
      std::ifstream in(file, std::ios::binary);
      scan_script_text(scanned, own, {std::istreambuf_iterator<char>(in), {}});
    }
    // The base game also ships script modules in compressed db archives (for
    // example anomaly/db/mods/00_modded_exes_gamedata.db0). Include those
    // modules so patches from enabled mods can be matched against them.
    scan_mod_archives(root, cancel, scanned, !mod);
    if (!cancel) {
      std::lock_guard<std::mutex> guard(cache->mutex);
      cache->scripts[cacheKey] = scanned;
    }
    return scanned;
  };
  auto original = inventory(base, false);
  modules.insert(original.modules.begin(), original.modules.end());
  for (const auto& item : original.target_sources)
    result.base_providers[item.first] = {item.second.begin(), item.second.end()};
  std::vector<ConflictInventory::Scripts> provided;
  for (auto &layer : layers) {
    if (cancel) return {};
    provided.push_back(inventory(layer.path, true));
    modules.insert(provided.back().modules.begin(), provided.back().modules.end());
  }
  for (size_t n = 0; n < layers.size(); ++n) {
    if (cancel) return {};
    if (!layers[n].enabled) continue;
    for (auto &target : provided[n].targets)
      if (modules.count(target.substr(0, target.find('.'))))
        result.targets[target].push_back(n);
  }
  for (auto &pair : result.targets)
    if (pair.second.size() > 1 || result.base_providers.count(pair.first))
      for (auto n : pair.second)
        ++result.shared[n];
  return result;
}
} // namespace xr_mod

namespace xr_mod {
ModContent classify_mod_content(const std::string& path, std::atomic_bool& cancel,
                                std::shared_ptr<ConflictInventory> cache) {
  if (!cache) cache = std::make_shared<ConflictInventory>();
  auto layer = layer_inventory(path, true, cancel, *cache);
  ModContent result; result.warning = layer.warning;
  for (const auto& entry : layer.entries) {
    if (entry.directory) continue;
    auto extension = std::filesystem::path(entry.key).extension().string();
    if (extension.rfind(".db", 0) == 0 || extension.rfind(".xdb", 0) == 0) {
      result.types.insert("Contains .db"); continue;
    }
    if (entry.key.rfind("gamedata/", 0) != 0) continue;
    bool interface = entry.key.rfind("gamedata/textures/ui/", 0) == 0 ||
                     entry.key.rfind("gamedata/configs/ui/", 0) == 0;
    if (extension == ".dds" || extension == ".thm") result.types.insert("Textures");
    else if (extension == ".omf" || extension == ".ogf") result.types.insert("Meshes");
    else if (extension == ".script") {
      result.types.insert("Scripts");
      auto name = std::filesystem::path(entry.key).filename().string();
      const std::string suffix = "_mcm.script";
      if (name.size() >= suffix.size() && name.compare(name.size()-suffix.size(), suffix.size(), suffix) == 0)
        result.types.insert("MCM");
    } else if (extension == ".ogg") result.types.insert("Sounds");
    else if (extension == ".ltx" || extension == ".xml") result.types.insert("Configs");
    if (interface && (extension == ".dds" || extension == ".thm" || extension == ".ltx" || extension == ".xml"))
      result.types.insert("Interface");
  }
  return result;
}
std::vector<ModFile> browse_mod_files(const std::string& root, std::atomic_bool& cancel,
                                     const std::vector<std::string>& ignore) {
  namespace fs = std::filesystem;
  std::vector<ModFile> result;
  std::error_code ec;
  for (fs::recursive_directory_iterator i(root, ec), end; !ec && i != end; i.increment(ec)) {
    if (cancel) return {};
    auto relative = i->path().lexically_relative(root).generic_string();
    auto name = i->path().filename().string();
    if (name == ".git" || name.rfind(".native-", 0) == 0 || name.rfind(".meta.ini.native-", 0) == 0 ||
        matches_mod_ignore(relative, ignore)) {
      i.disable_recursion_pending(); continue;
    }
    auto status = i->symlink_status(ec);
    if (ec) break;
    result.push_back({relative, fs::is_directory(status), fs::is_symlink(status)});
  }
  if (ec) throw std::runtime_error("Cannot completely read mod files: " + ec.message());
  std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.relative < b.relative; });
  return result;
}
namespace {
bool editable_component(const std::string& name) {
  std::string normalized;
  const auto key = lower(name);
  return safe_package_path(name, normalized) && normalized == name &&
         name.find('/') == std::string::npos && key != ".git" &&
         key.rfind(".native-", 0) != 0 && key.rfind(".meta.ini.native-", 0) != 0;
}

struct FileDirectory {
  int fd;
  explicit FileDirectory(int descriptor) : fd(descriptor) {}
  ~FileDirectory() { if (fd >= 0) close(fd); }
  FileDirectory(const FileDirectory&) = delete;
  FileDirectory& operator=(const FileDirectory&) = delete;
};

bool edit_mod_file(const std::string& root, const std::string& relative,
                   const std::function<void(int, int, const std::string&)>& edit,
                   std::string& error) {
  try {
    std::string normalized;
    require(safe_package_path(relative, normalized) && normalized == relative, "Invalid relative file path");
    FileDirectory mod(open(root.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW));
    require(mod.fd >= 0, "Linked mods cannot be modified");
    FileDirectory parent(dup(mod.fd));
    require(parent.fd >= 0, "Cannot access mod folder");
    fs::path path(relative);
    for (const auto& component : path.parent_path()) {
      auto name = component.string();
      require(editable_component(name), "Internal files cannot be modified");
      int next = openat(parent.fd, name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
      require(next >= 0, "Cannot modify through a symlink or missing folder");
      close(parent.fd);
      parent.fd = next;
    }
    auto name = path.filename().string();
    require(editable_component(name), "Internal files cannot be modified");
    struct stat status;
    require(fstatat(parent.fd, name.c_str(), &status, AT_SYMLINK_NOFOLLOW) == 0 &&
            (S_ISREG(status.st_mode) || S_ISDIR(status.st_mode)), "Links and special files cannot be modified");
    edit(mod.fd, parent.fd, name);
    error.clear();
    return true;
  } catch (const std::exception& e) {
    error = e.what();
    return false;
  }
}

void rename_file_in_parent(int parent, const std::string& name, const std::string& destination) {
  require(editable_component(destination), "Enter a valid file or folder name");
  if (name == destination) return;
  int listing_fd = dup(parent);
  require(listing_fd >= 0, "Cannot inspect rename destination");
  DIR* listing = fdopendir(listing_fd);
  if (!listing) close(listing_fd);
  require(listing, "Cannot inspect rename destination");
  bool collision = false;
  const auto key = lower(destination);
  while (auto entry = readdir(listing)) {
    if (lower(entry->d_name) == key && name != entry->d_name) {
      collision = true;
      break;
    }
  }
  closedir(listing);
  require(!collision, "Rename destination already exists (case-insensitive match)");
  require(renameatx_np(parent, name.c_str(), parent, destination.c_str(), RENAME_EXCL) == 0,
          "Cannot rename file: destination exists or folder is not writable");
}
} // namespace

bool set_mod_file_hidden(const std::string& root, const std::string& relative,
                         bool hidden, std::string& error) {
  return edit_mod_file(root, relative, [&](int, int parent, const std::string& name) {
    constexpr std::string_view suffix = ".mohidden";
    bool already = name.size() >= suffix.size() && lower(name.substr(name.size() - suffix.size())) == suffix;
    require(hidden != already, "File visibility already changed; refresh first");
    auto destination = hidden ? name + std::string(suffix) : name.substr(0, name.size() - suffix.size());
    rename_file_in_parent(parent, name, destination);
  }, error);
}

bool rename_mod_file(const std::string& root, const std::string& relative,
                     const std::string& destination, std::string& error) {
  return edit_mod_file(root, relative, [&](int, int parent, const std::string& name) {
    rename_file_in_parent(parent, name, destination);
  }, error);
}

bool trash_mod_file(const std::string& root, const std::string& relative,
                    const std::function<bool(const std::string&)>& trash, std::string& error) {
  return edit_mod_file(root, relative, [&](int mod, int parent, const std::string& name) {
    char root_path[PATH_MAX];
    require(fcntl(mod, F_GETPATH, root_path) == 0, "Cannot locate mod folder for Trash");
    auto path = (fs::path(root_path) / ".native-trash-XXXXXX").string();
    require(mkdtemp(path.data()), "Cannot stage item for Trash");
    const auto folder = fs::path(path).filename().string();
    FileDirectory staging(openat(mod, folder.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW));
    if (staging.fd < 0 || renameatx_np(parent, name.c_str(), staging.fd, name.c_str(), RENAME_EXCL) != 0) {
      unlinkat(mod, folder.c_str(), AT_REMOVEDIR);
      throw std::runtime_error("Cannot move selected item to Trash staging");
    }
    const auto staged = fs::path(path) / name;
    if (!trash(staged.string())) {
      require(renameatx_np(staging.fd, name.c_str(), parent, name.c_str(), RENAME_EXCL) == 0,
              "Trash failed and the original path is occupied. Recover the item from " + staged.string());
      unlinkat(mod, folder.c_str(), AT_REMOVEDIR);
      throw std::runtime_error("Could not move the item to Trash. It was restored to its original path.");
    }
    unlinkat(mod, folder.c_str(), AT_REMOVEDIR);
  }, error);
}
} // namespace xr_mod

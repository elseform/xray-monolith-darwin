#include "mo2_profile_document.h"
#include "mod_install.h"
#include "mod_overlay.h"
#include "../xrCore/rt_lzo1x.h"
#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <fstream>
#include <iostream>
#include <fcntl.h>
#include <tuple>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
namespace fs = std::filesystem;
extern "C" int xr_test_lzo1x_1_compress(const lzo_bytep, lzo_uint,
                                         lzo_bytep, lzo_uintp, lzo_voidp);
extern "C" unsigned char* xr_launcher_lzhuf_compress(const unsigned char*, unsigned, unsigned*);
int failures = 0;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      std::cerr << __LINE__ << ": " << #x << "\n";                             \
      ++failures;                                                              \
    }                                                                          \
  } while (0)
void write(const fs::path &p, const std::string &text) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << text;
}
std::string read(const fs::path &p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
void archive(const fs::path &p,
             const std::vector<std::pair<std::string, std::string>> &files,
             bool seven = false) {
  auto a = archive_write_new();
  CHECK((seven ? archive_write_set_format_7zip(a)
               : archive_write_set_format_zip(a)) == ARCHIVE_OK);
  CHECK(archive_write_open_filename(a, p.c_str()) == ARCHIVE_OK);
  for (auto &file : files) {
    auto e = archive_entry_new();
    archive_entry_set_pathname(e, file.first.c_str());
    archive_entry_set_size(e, file.second.size());
    archive_entry_set_filetype(e, AE_IFREG);
    archive_entry_set_perm(e, 0644);
    archive_entry_set_mtime(e, 1700000000, 0);
    CHECK(archive_write_header(a, e) == ARCHIVE_OK);
    CHECK(archive_write_data(a, file.second.data(), file.second.size()) ==
          (la_ssize_t)file.second.size());
    archive_entry_free(e);
  }
  CHECK(archive_write_close(a) == ARCHIVE_OK);
  archive_write_free(a);
}
void append_u16(std::string& bytes, uint16_t value) {
  bytes.push_back(char(value)); bytes.push_back(char(value >> 8));
}
void append_u32(std::string& bytes, uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) bytes.push_back(char(value >> shift));
}
void xray_chunk(std::string& bytes, uint32_t id, const std::string& data) {
  append_u32(bytes, id); append_u32(bytes, uint32_t(data.size())); bytes += data;
}
void xray_db(const fs::path& path,
             const std::vector<std::tuple<std::string, std::string, bool>>& files,
             bool compressedCatalog = false) {
  fs::create_directories(path.parent_path());
  std::string bytes, header = "[header]\nauto_load=true\nentry_point=$fs_root$\\gamedata\\\n";
  header.push_back('\0');
  xray_chunk(bytes, 666, header);
  struct Packed { std::string name, raw, data; };
  std::vector<Packed> packed;
  for (const auto& [name, raw, compress] : files) {
    Packed file{name, raw, raw};
    if (compress) {
      file.data.resize(raw.size() * 2 + 64);
      std::vector<unsigned char> work(LZO1X_1_MEM_COMPRESS);
      lzo_uint size = file.data.size();
      CHECK(xr_test_lzo1x_1_compress(reinterpret_cast<const lzo_byte*>(raw.data()), raw.size(),
                                    reinterpret_cast<lzo_bytep>(file.data.data()), &size,
                                    work.data()) == LZO_E_OK);
      file.data.resize(size);
    }
    packed.push_back(std::move(file));
  }
  std::string payload, catalog;
  uint32_t offset = uint32_t(bytes.size() + 8);
  for (const auto& file : packed) {
    append_u16(catalog, uint16_t(file.name.size() + 16));
    append_u32(catalog, uint32_t(file.raw.size()));
    append_u32(catalog, uint32_t(file.data.size()));
    append_u32(catalog, 0);
    catalog += file.name;
    append_u32(catalog, offset);
    payload += file.data;
    offset += uint32_t(file.data.size());
  }
  xray_chunk(bytes, 0, payload);
  if (compressedCatalog) {
    unsigned char* compressed = nullptr;
    unsigned compressedSize = 0;
    compressed = xr_launcher_lzhuf_compress(
        reinterpret_cast<const unsigned char*>(catalog.data()), unsigned(catalog.size()), &compressedSize);
    xray_chunk(bytes, 1u << 31 | 1,
               std::string(reinterpret_cast<char*>(compressed), compressedSize));
    std::free(compressed);
  } else {
    xray_chunk(bytes, 1, catalog);
  }
  write(path, bytes);
}
int main(int argc, char **argv) {
  char pattern[] = "/tmp/mod-management-XXXXXX";
  fs::path root = mkdtemp(pattern), instance = root / "MO2",
           game = root / "game";
  std::string error;
  std::atomic_bool cancel{false};
  if (argc > 1) {
    fs::create_directories(instance / "mods");
    xr_mod::PackageStage package;
    bool ok =
        package.unpack(argv[1], (instance / "mods").string(), cancel, error);
    if (!ok)
      std::cerr << error << "\n";
    CHECK(ok);
    if (ok)
      std::cout << "Real package reader passed: "
                << fs::path(argv[1]).filename() << "\n";
    fs::remove_all(root);
    return failures ? 1 : 0;
  }
  // A native library needs only the portable directory/profile layout. It
  // adopts existing content, creates a blank profile, and never invents MO2
  // application state.
  {
    const auto library = root / "native-library";
    fs::create_directories(library / "mods/Existing/gamedata");
    fs::create_directories(library / "profiles/Default"); // Occupied but invalid.
    write(library / "settings.json", "keep");
    const auto shared_downloads = root / "shared-downloads";
    fs::create_directories(shared_downloads);
    fs::create_directory_symlink(shared_downloads, library / "downloads");
    bool pending = false; std::string selected;
    CHECK(xr_mod::inspect_mod_library(library.string(), pending, selected, error));
    CHECK(pending && selected.empty());
    CHECK(xr_mod::initialize_mod_library(library.string(), selected, error));
    CHECK(selected == "Default 2");
    CHECK(!fs::exists(library / "ModOrganizer.ini"));
    CHECK(fs::is_symlink(library / "downloads"));
    CHECK(fs::is_directory(library / "mods") && fs::is_directory(library / "overwrite"));
    CHECK(fs::is_regular_file(library / "profiles/Default 2/modlist.txt"));
    CHECK(read(library / "settings.json") == "keep");
    xr_mod::ProfileDocument native;
    CHECK(native.open(library.string(), selected, error));
    CHECK(native.unlisted_mods() == std::vector<std::string>{"Existing"});
    CHECK(native.register_discovered(native.unlisted_mods(), error) == 1);
    CHECK(native.save(error));
    CHECK(native.rows().size() == 1 && native.rows()[0].name == "Existing" && !native.rows()[0].enabled);
    std::string selectedAgain;
    CHECK(xr_mod::initialize_mod_library(library.string(), selectedAgain, error));
    CHECK(selectedAgain == "Default 2");

    const auto adopted = root / "adopted-library";
    write(adopted / "profiles/Zed/modlist.txt", "");
    write(adopted / "profiles/Alpha/modlist.txt", "");
    fs::create_directories(adopted / "mods");
    fs::create_directories(adopted / "overwrite");
    fs::create_directories(adopted / "downloads");
    CHECK(xr_mod::initialize_mod_library(adopted.string(), selected, error));
    CHECK(selected == "Alpha");
    CHECK(!fs::exists(adopted / "ModOrganizer.ini"));

    const auto conflict = root / "conflicting-library";
    fs::create_directories(conflict);
    write(conflict / "mods", "not a directory");
    CHECK(!xr_mod::initialize_mod_library(conflict.string(), selected, error));
    CHECK(!fs::exists(conflict / "profiles") && !fs::exists(conflict / "overwrite") &&
          !fs::exists(conflict / "downloads"));

    const auto lockedLibrary = root / "locked-library";
    fs::create_directories(lockedLibrary);
    const auto lockPath = lockedLibrary / ".native-library.lock";
    int lock = ::open(lockPath.c_str(), O_CREAT | O_RDWR, 0600);
    CHECK(lock >= 0 && flock(lock, LOCK_EX | LOCK_NB) == 0);
    CHECK(!xr_mod::initialize_mod_library(lockedLibrary.string(), selected, error));
    CHECK(fs::exists(lockPath) && !fs::exists(lockedLibrary / "mods"));
    close(lock);
  }
  write(instance / "ModOrganizer.ini",
        "[General]\nselected_profile=@ByteArray(Default)\n");
  // Profile creation respects configured paths, including an instance with no profiles yet.
  {
    const auto base = root / "profile-actions";
    const auto profiles = base / "custom-profiles";
    const std::string ini = "[General]\nselected_profile=Original\n[Settings]\nprofiles_directory=custom-profiles\nmods_directory=shared-mods\n";
    write(base / "ModOrganizer.ini", ini);
    write(base / "shared-mods/A/gamedata/a.ltx", "a");
    write(base / "shared-mods/B/gamedata/a.ltx", "b");
    CHECK(xr_mod::create_mo2_profile(base.string(), "Original", nullptr, error));
    CHECK(fs::is_regular_file(profiles / "Original/modlist.txt"));
    CHECK(read(profiles / "Original/modlist.txt").empty());
    const std::string bytes = "\xef\xbb\xbf# header\r\n+B\r\n-Section_separator\r\n-A\r\n*opaque";
    write(profiles / "Original/modlist.txt", bytes);
    write(profiles / "Original/settings.ini", "[General]\nlocal_saves=false\n");
    write(profiles / "Original/nested/extra.bin", std::string("x\0y", 3));
    fs::create_symlink("settings.ini", profiles / "Original/settings-link");
    xr_mod::ProfileDocument source;
    CHECK(source.open(base.string(), "", error)); // Follow MO2 resolves Original.
    CHECK(xr_mod::create_mo2_profile(base.string(), "Original copy", &source, error));
    CHECK(read(profiles / "Original copy/modlist.txt") == bytes);
    CHECK(read(profiles / "Original copy/settings.ini") == read(profiles / "Original/settings.ini"));
    CHECK(read(profiles / "Original copy/nested/extra.bin") == std::string("x\0y", 3));
    CHECK(fs::read_symlink(profiles / "Original copy/settings-link") == "settings.ini");
    write(profiles / "Original copy/settings.ini", "independent");
    CHECK(read(profiles / "Original/settings.ini") != "independent");
    CHECK(read(base / "ModOrganizer.ini") == ini);
    for (const std::string name : {"", ".", "..", "../escape", "a/b", "a\\b", "a:b", " leading", "trailing ", ".hidden", "line\nbreak", "original", "ORIGINAL COPY"})
      CHECK(!xr_mod::create_mo2_profile(base.string(), name, nullptr, error));
    CHECK(read(profiles / "Original/modlist.txt") == bytes);
    int locked = ::open((base / "shared-mods/.native-management.lock").c_str(), O_RDWR);
    CHECK(locked >= 0 && flock(locked, LOCK_EX | LOCK_NB) == 0);
    CHECK(!xr_mod::create_mo2_profile(base.string(), "Locked new", nullptr, error));
    CHECK(!xr_mod::create_mo2_profile(base.string(), "Locked copy", &source, error));
    close(locked);
    CHECK(source.toggle(0, error));
    CHECK(!xr_mod::create_mo2_profile(base.string(), "Dirty copy", &source, error));
    CHECK(source.open(base.string(), "", error));
    write(profiles / "Original/modlist.txt", bytes + "\r\n# external");
    CHECK(!xr_mod::create_mo2_profile(base.string(), "Stale copy", &source, error));
    write(profiles / "Original/modlist.txt", bytes);
    // Unsupported file types fail before publication and leave no partial profile.
    CHECK(!mkfifo((profiles / "Original/pipe").c_str(), 0600));
    CHECK(!xr_mod::create_mo2_profile(base.string(), "Failed copy", &source, error));
    CHECK(!fs::exists(profiles / "Failed copy"));
    fs::remove(profiles / "Original/pipe");
    for (const auto& entry : fs::directory_iterator(profiles))
      CHECK(entry.path().filename().string().find(".native-profile-") != 0);
    write(profiles / ".native-profile-unfinished/modlist.txt", "");
    xr_mod::MO2Installation parsed;
    CHECK(xr_mod::read_mo2_installation(base.string(), parsed, error));
    CHECK(parsed.profiles == (std::vector<std::string>{"Original", "Original copy"}));
    CHECK(xr_mod::create_mo2_profile(base.string(), "Blank", nullptr, error));
    xr_mod::ProfileDocument blank;
    CHECK(blank.open(base.string(), "Blank", error));
    CHECK(blank.unlisted_mods() == (std::vector<std::string>{"A", "B"}));
    CHECK(blank.register_discovered(blank.unlisted_mods(), error) == 2);
    CHECK(blank.save(error));
    CHECK(blank.rows().size() == 2 && blank.rows()[0].name == "A" && blank.rows()[1].name == "B");
    CHECK(!blank.rows()[0].enabled && !blank.rows()[1].enabled);
  }
  auto modlist = instance / "profiles/Default/modlist.txt";
  const std::string original =
      "\xef\xbb\xbf# MO2 "
      "header\r\n+High\r\n*Unmanaged\r\n-UI_separator\r\n-Low\r\n# tail\r\n";
  write(modlist, original);
  write(instance / "mods/High/gamedata/configs/same.ltx", "high");
  write(instance / "mods/Low/gamedata/configs/same.ltx", "low");
  fs::create_directories(instance / "overwrite");
  fs::create_directories(game);
  xr_mod::ProfileDocument doc;
  CHECK(doc.open(instance.string(), "", error));
  CHECK(!doc.dirty());
  CHECK(doc.serialize() == original);
  CHECK(doc.rows().size() == 3);
  CHECK(doc.rows()[0].name == "Low");
  CHECK(doc.rows()[1].separator);
  CHECK(!doc.toggle(1, error));
  CHECK(doc.toggle(0, error));
  CHECK(doc.rows()[0].enabled);
  CHECK(doc.move(0, 2, error));
  CHECK(doc.rows()[2].name == "Low");
  CHECK(doc.serialize().find("*Unmanaged\r\n") != std::string::npos);
  CHECK(doc.save(error));
  CHECK(read(modlist).compare(0, 3, "\xef\xbb\xbf") == 0);
  xr_mod::ModOverlay overlay;
  CHECK(overlay.load_mo2(instance.string(), "", game.string(), error));
  CHECK(read(overlay.resolve((game / "gamedata/configs/same.ltx").string())) ==
        "low");
  CHECK(doc.toggle(2, error));
  auto external = read(modlist) + "# external\r\n";
  write(modlist, external);
  CHECK(!doc.save(error));
  CHECK(read(modlist) == external);
  CHECK(doc.open(instance.string(), "", error));
  CHECK(!doc.add_disabled("../bad", error));
  CHECK(!doc.add_disabled("HIGH", error));
  CHECK(doc.add_disabled("New", error));
  CHECK(doc.save(error));
  CHECK(doc.rows().back().name == "New" && !doc.rows().back().enabled);
  write(instance / "profiles/NoEnd/modlist.txt", "+High\n-Low");
  CHECK(doc.open(instance.string(), "NoEnd", error));
  CHECK(doc.move(0, 1, error));
  CHECK(doc.save(error));
  CHECK(read(instance / "profiles/NoEnd/modlist.txt").find("+High") !=
        std::string::npos);
  write(instance / "profiles/Duplicate/modlist.txt", "+High\n-high\n");
  CHECK(!doc.open(instance.string(), "Duplicate", error));
  write(instance / "profiles/Missing/modlist.txt", "+Missing\n");
  CHECK(doc.open(instance.string(), "Missing", error));
  CHECK(doc.toggle(0, error));
  CHECK(!doc.toggle(0, error));
  CHECK(doc.save(error));
  // No-op edits must preserve an unterminated final record byte-for-byte.
  CHECK(doc.open(instance.string(), "NoEnd", error));
  auto noOp = doc.serialize();
  CHECK(doc.move(0, 0, error));
  CHECK(doc.serialize() == noOp);
  write(instance / "profiles/CR/modlist.txt", "+High\r");
  CHECK(doc.open(instance.string(), "CR", error));
  CHECK(doc.rows().size() == 1);
  CHECK(!doc.add_disabled("High", error));
  write(instance / "profiles/Nul/modlist.txt", std::string("+High\0bad\n", 10));
  CHECK(!doc.open(instance.string(), "Nul", error));
  CHECK(doc.open(instance.string(), "Default", error));
  auto currentRows = doc.rows();
  size_t highRow = 0;
  while (highRow < currentRows.size() && currentRows[highRow].name != "High")
    ++highRow;
  CHECK(doc.toggle(highRow, error));
  // The pinned profile protects its modlist; unrelated MO2 selection text is
  // no longer part of the launcher's mutation inputs.
  auto beforeFailedSave = read(modlist) + "# changed\n";
  write(modlist, beforeFailedSave);
  CHECK(!doc.save(error));
  CHECK(read(modlist) == beforeFailedSave);
  // Plain-folder copy retains root metadata and leaves the source in place.
  write(root / "plain/gamedata/a", "plain");
  write(root / "plain/meta.ini", "metadata");
  write(root / "plain/README.md", "readme");
  {
    xr_mod::PackageStage package;
    CHECK(package.unpack((root / "plain").string(),
                         (instance / "mods").string(), cancel, error));
    auto mapping = xr_mod::map_subpackages(package.root(), {"."}, error);
    CHECK(mapping.size() == 3);
    CHECK(package.publish("Plain", mapping, (instance / "mods").string(),
                          cancel, error));
    CHECK(read(root / "plain/gamedata/a") == "plain");
    CHECK(read(instance / "mods/Plain/meta.ini") == "metadata");
  }
  auto archivePath = root / "ready.zip";
  archive(archivePath, {{"Wrapper/gamedata/configs/new.ltx", "new"},
                        {"__MACOSX/junk", "junk"}});
  {
    xr_mod::PackageStage package;
    CHECK(package.unpack(archivePath.string(), (instance / "mods").string(),
                         cancel, error));
    auto layout = xr_mod::inspect_layout(package.root());
    CHECK(layout.simple_root == "Wrapper");
    auto mapping =
        xr_mod::map_subpackages(package.root(), {layout.simple_root}, error);
    CHECK(mapping.size() == 1);
    CHECK(!fs::exists(instance / "mods/Installed"));
    CHECK(package.publish("Installed", mapping, (instance / "mods").string(),
                          cancel, error));
    CHECK(read(instance / "mods/Installed/gamedata/configs/new.ltx") == "new");
    CHECK(!package.publish("Installed", mapping, (instance / "mods").string(),
                           cancel, error));
  }
  CHECK(fs::is_directory(instance / "mods/Installed"));
  // Choice preparation indexes payload without extracting it; only selected files
  // become publishable after confirmation. Exercise ZIP, solid 7z and folders.
  for (const auto& extension : {".zip", ".7z", "/"}) {
    auto source = root / (std::string("deferred") + extension);
    const std::vector<std::pair<std::string, std::string>> entries{
        {"fomod/ModuleConfig.xml",
         "<config><moduleImage path = \"portraits\\cover.png\"/><installSteps><installStep name=\"A\">"
         "<optionalFileGroups><group name=\"G\" type=\"SelectAny\"><plugins>"
         "<plugin name=\"P\"><image path=\"portraits\\one&amp;two.png\"/></plugin>"
         "</plugins></group></optionalFileGroups></installStep></installSteps></config>"},
        {"fomod/images/preview.png", "preview"},
        {"portraits/cover.png", "cover"},
        {"portraits/one&two.png", "one"},
        {"portraits/unused.png", "unused"},
        {"gamedata/chosen", "chosen payload"},
        {"gamedata/unselected", "unselected payload"}};
    if (std::string(extension) == "/")
      for (const auto& entry : entries) write(source / entry.first, entry.second);
    else archive(source, entries, std::string(extension) == ".7z");
    xr_mod::PackageStage package;
    CHECK(package.prepare(source.string(), (instance / "mods").string(), cancel, error));
    CHECK(read(package.root() / "fomod/ModuleConfig.xml").find("<moduleImage") != std::string::npos);
    CHECK(read(package.root() / "fomod/images/preview.png") == "preview");
    CHECK(read(package.root() / "portraits/cover.png") == "cover");
    CHECK(read(package.root() / "portraits/one&two.png") == "one");
    CHECK(fs::file_size(package.root() / "portraits/unused.png") == 0);
    CHECK(fs::file_size(package.root() / "gamedata/chosen") == 0);
    CHECK(fs::file_size(package.root() / "gamedata/unselected") == 0);
    const std::map<std::string, std::string> mapping{{"gamedata/chosen", "gamedata/chosen"}};
    CHECK(!package.publish("Premature", mapping, (instance / "mods").string(), cancel, error));
    CHECK(!fs::exists(instance / "mods/Premature"));
    cancel = true;
    CHECK(!package.materialize(mapping, cancel, error)); cancel = false;
    CHECK(package.materialize(mapping, cancel, error));
    CHECK(read(package.root() / "gamedata/chosen") == "chosen payload");
    CHECK(!fs::exists(package.root() / "gamedata/unselected"));
    CHECK(package.publish("Selected", mapping, (instance / "mods").string(), cancel, error));
    CHECK(read(instance / "mods/Selected/gamedata/chosen") == "chosen payload");
    fs::remove_all(instance / "mods/Selected");
  }
  {
    xr_mod::PackageStage package;
    CHECK(package.prepare(archivePath.string(), (instance / "mods").string(), cancel, error));
    write(archivePath, "changed archive");
    CHECK(!package.materialize({{"gamedata/a", "Wrapper/gamedata/configs/new.ltx"}}, cancel, error));
  }
  {
    auto seven = root / "ready.7z";
    archive(seven, {{"gamedata/configs/a.ltx", "7z"}}, true);
    xr_mod::PackageStage package;
    CHECK(package.unpack(seven.string(), (instance / "mods").string(), cancel,
                         error));
    CHECK(xr_mod::inspect_layout(package.root()).simple_root == ".");
  }
  {
    archive(root / "traversal.zip", {{"../outside", "evil"}});
    xr_mod::PackageStage package;
    CHECK(!package.unpack((root / "traversal.zip").string(),
                          (instance / "mods").string(), cancel, error));
    CHECK(!fs::exists(root / "outside"));
  }
  {
    archive(root / "duplicate.zip",
            {{"gamedata/A", "one"}, {"gamedata/a", "two"}});
    xr_mod::PackageStage package;
    CHECK(!package.unpack((root / "duplicate.zip").string(),
                          (instance / "mods").string(), cancel, error));
  }
  {
    xr_mod::PackageStage package;
    cancel = true;
    CHECK(!package.unpack(archivePath.string(), (instance / "mods").string(),
                          cancel, error));
    cancel = false;
  }
  {
    xr_mod::PackageStage package;
    xr_mod::InstallLimits limits;
    limits.bytes = 2;
    CHECK(!package.unpack(archivePath.string(), (instance / "mods").string(),
                          cancel, error, limits));
  }
  {
    write(root / "folder/gamedata/a", "a");
    fs::create_symlink(root / "folder/gamedata/a",
                       root / "folder/gamedata/link");
    xr_mod::PackageStage package;
    CHECK(!package.unpack((root / "folder").string(),
                          (instance / "mods").string(), cancel, error));
  }
  {
    write(root / "bain/00 Main/gamedata/x", "main");
    write(root / "bain/01 Optional/gamedata/x", "optional");
    write(root / "bain/wizard.txt", "not executed");
    auto layout = xr_mod::inspect_layout(root / "bain");
    CHECK(layout.subpackages.size() == 2 && layout.simple_root.empty() &&
          layout.wizard);
    auto map =
        xr_mod::map_subpackages(root / "bain", layout.subpackages, error);
    CHECK(map.size() == 1);
    CHECK(read(root / "bain" / map.begin()->second) == "optional");
  }
  {
    write(root / "fomod/Wrapper/gamedata/x", "x");
    write(root / "fomod/Wrapper/fomod/ModuleConfig.xml", "<config/>");
    auto layout = xr_mod::inspect_layout(root / "fomod");
    CHECK(!layout.fomod.empty());
  }
  {
    std::vector<xr_mod::ConflictLayer> layers = {
        {"Low", (instance / "mods/Low").string(), true},
        {"High", (instance / "mods/High").string(), true}};
    auto statuses = xr_mod::scan_conflicts(
        layers, (instance / "overwrite").string(), game.string(), cancel);
    CHECK(statuses.size() == 2 && statuses[0].losses == 1 &&
          statuses[1].wins == 1);
    auto optionalOverwrite = xr_mod::scan_conflicts(
        layers, (root / "not-created-overwrite").string(), game.string(),
        cancel);
    CHECK(optionalOverwrite[0].warning.empty() &&
          optionalOverwrite[1].warning.empty());
    write(instance / "overwrite/gamedata/configs/same.ltx", "overwrite");
    statuses = xr_mod::scan_conflicts(layers, (instance / "overwrite").string(),
                                      game.string(), cancel);
    CHECK(statuses[0].losses == 1 && statuses[1].losses == 1);
    layers[1].enabled = false;
    statuses = xr_mod::scan_conflicts(layers, "", game.string(), cancel);
    CHECK(statuses[0].losses == 0 && statuses[1].losses == 0);
    layers[1].enabled = true;
    write(instance / "mods/High/gamedata/shape", "file");
    write(instance / "mods/Low/gamedata/shape/child", "child");
    statuses = xr_mod::scan_conflicts(layers, "", game.string(), cancel);
    CHECK(!statuses[0].warning.empty() && !statuses[1].warning.empty());
  }
  // Inventory caching handles more providers than the inspected installation.
  {
    std::vector<xr_mod::ConflictLayer> layers;
    for (size_t n = 0; n < 900; ++n) {
      auto path = root / "scale" / std::to_string(n);
      write(path / "gamedata/shared", std::to_string(n));
      layers.push_back({std::to_string(n), path.string(), true});
    }
    auto cache = std::make_shared<xr_mod::ConflictInventory>();
    auto status = xr_mod::scan_conflicts(layers, "", "", cancel, cache);
    CHECK(status.size() == 900 && status.front().losses == 1 &&
          status.back().wins == 1);
    CHECK(cache->layers.size() == 900);
    std::reverse(layers.begin(), layers.end());
    status = xr_mod::scan_conflicts(layers, "", "", cancel, cache);
    CHECK(status.front().losses == 1 && status.back().wins == 1);
  }
  {
    // Manual discovery: disabled visual-bottom registration, alphabetical batch,
    // idempotence, preserved metadata/header and external-change protection.
    auto mo = root / "Discover";
    write(mo / "ModOrganizer.ini", "[General]\nselected_profile=P\n");
    auto list = mo / "profiles/P/modlist.txt";
    write(list, "\xef\xbb\xbf# header\r\n+Top\r\n-Bottom\r\n");
    write(mo / "mods/Top/gamedata/a", "a");
    write(mo / "mods/Bottom/gamedata/a", "a");
    write(mo / "mods/zeta/gamedata/a", "a");
    write(mo / "mods/Alpha/meta.ini", "[General]\nversion=7\n");
    fs::create_directories(mo / "mods/Group_separator");
    fs::create_directories(mo / "mods/.hidden");
    fs::create_directories(mo / "overwrite");
    xr_mod::ProfileDocument d;
    CHECK(d.open(mo.string(), "", error));
    auto names = d.unlisted_mods();
    CHECK((names == std::vector<std::string>{"Alpha", "zeta"}));
    for (auto &n : names)
      CHECK(xr_mod::ensure_mod_metadata((mo / "mods" / n).string(), error));
    CHECK(read(mo / "mods/Alpha/meta.ini") == "[General]\nversion=7\n");
    CHECK(read(mo / "mods/zeta/meta.ini").rfind("[General]\nmodid=0\n", 0) == 0);
    CHECK(xr_mod::ensure_mod_metadata((mo / "mods/zeta").string(), error));
    CHECK(d.register_discovered(names, error) == 2);
    CHECK(d.register_discovered(names, error) == 0);
    CHECK(d.unlisted_mods().empty());
    CHECK(d.save(error));
    CHECK(read(list) == "\xef\xbb\xbf# header\r\n-zeta\r\n-Alpha\r\n+Top\r\n-Bottom\r\n");
    auto rows = d.rows();
    CHECK(rows.size() == 4 && rows[2].name == "Alpha" && rows[3].name == "zeta" &&
          !rows[2].enabled && !rows[3].enabled && rows[1].enabled);
    CHECK(d.open(mo.string(), "", error) && !d.dirty());
    write(mo / "mods/Late/gamedata/a", "a");
    CHECK(d.register_discovered(d.unlisted_mods(), error) == 1);
    auto external = read(list) + "-Other\r\n";
    write(list, external);
    CHECK(!d.save(error));
    CHECK(read(list) == external);
  }
  {
    // Profile removal keeps opaque records and an unterminated final record.
    auto mo = root / "Remove";
    write(mo / "ModOrganizer.ini", "[General]\nselected_profile=P\n");
    auto list = mo / "profiles/P/modlist.txt";
    write(list, "# header\r\n+A\r\n*Opaque\r\n-S_separator\r\n+B");
    fs::create_directories(mo / "mods/A");
    fs::create_directories(mo / "overwrite");
    xr_mod::ProfileDocument d;
    CHECK(d.open(mo.string(), "", error));
    CHECK(d.remove(0, error));  // B, the unterminated last record
    CHECK(d.serialize() == "# header\r\n+A\r\n*Opaque\r\n-S_separator");
    CHECK(d.remove(1, error)); // A
    CHECK(d.serialize() == "# header\r\n*Opaque\r\n-S_separator");
    CHECK(d.remove(0, error)); // Imported separator, retaining the opaque record.
    CHECK(d.serialize() == "# header\r\n*Opaque");
    CHECK(!d.remove(5, error));
  }
  {
    // Details, ignore globs and script patch overlaps.
    auto mods = root / "Details";
    auto base = root / "DetailsGame";
    xray_db(base / "db/mods/base_scripts.db0", {
        {"scripts\\packed_base.script",
         "base_module.marker = true\nui_inventory.BaseDBPatch = base_patch\n", false}}, true);
    write(base / "gamedata/configs/base.ltx", "base");
    write(base / "gamedata/scripts/loose_base.script", "");
    write(mods / "Low/gamedata/configs/same.ltx", "low");
    write(mods / "Low/gamedata/configs/base.ltx", "low");
    write(mods / "Low/gamedata/configs/identical.ltx", "same bytes");
    write(mods / "Low/readme.txt", "low");
    write(mods / "High/gamedata/configs/Same.ltx", "high");
    write(mods / "High/gamedata/configs/Identical.ltx", "same bytes");
    write(mods / "High/readme.txt", "high");
    write(mods / "High/fomod/info.xml", "high");
    write(mods / "Low/fomod/info.xml", "low");
    write(mods / "Low/gamedata/scripts/low_patch.script",
          "local orig = ui_inventory.GUI\n"
          "ui_inventory.GUI = function() end\n"
          "function utils_ui.sort_info(a) end\n"
          "-- ui_mcm.fake = 1\n"
          "local s = \"zzz_other.f = 1\"\n"
          "low_patch.self = 1\n"
          "loose_base.x = 2\n"
          "if ui_inventory.GUI == nil then end\n"
          "--[[\nui_options.y = 1\n]]\n");
    write(mods / "High/gamedata/scripts/high_patch.script",
          "  ui_inventory.GUI = new_gui\nfunction loose_base.x() end\n");
    write(mods / "Off/gamedata/scripts/off.script", "ui_inventory.GUI = 1\n");
    xray_db(mods / "Low/db/mods/packed_low.db0", {
        {"scripts\\packed_low.script", "ui_inventory.DBPatch = function() end\n", true},
        {"configs\\not_a_script.script", "utils_ui.not_loaded = 1\n", false}});
    xray_db(mods / "High/gamedata/db/mods/packed_high.db0", {
        {"gamedata\\scripts\\packed_high.script", "ui_inventory.DBPatch = new_db_patch\n", false}},
        true);
    std::vector<xr_mod::ConflictLayer> layers{
        {"Low", (mods / "Low").string(), true},
        {"High", (mods / "High").string(), true},
        {"Off", (mods / "Off").string(), false}};
    std::atomic_bool stop{false};
    auto files = xr_mod::conflict_details(layers, 0, "", base.string(), stop);
    CHECK(files.size() == 3); // mod-root readme/fomod files never reach the game
    CHECK(xr_mod::game_loaded("gamedata/a") && xr_mod::game_loaded("db/mods/x.db0") &&
          xr_mod::game_loaded("appdata/user.ltx") && !xr_mod::game_loaded("readme.txt") &&
          !xr_mod::game_loaded("fomod/info.xml") && !xr_mod::game_loaded("gamedata_old/a"));
    for (auto &f : files) {
      if (f.key == "gamedata/configs/same.ltx")
        CHECK(!f.wins && f.winner == "High" && f.others == std::vector<std::string>{"High"} &&
              f.path == (mods / "Low/gamedata/configs/same.ltx").string() &&
              f.relative == "gamedata/configs/same.ltx");
      if (f.key == "gamedata/configs/identical.ltx")
        CHECK(!f.wins && f.winner == "High" && f.identical_to_winner &&
              f.relative == "gamedata/configs/identical.ltx");
      if (f.key == "gamedata/configs/base.ltx")
        CHECK(f.wins && f.others == std::vector<std::string>{"Original game"});
    }
    std::vector<std::string> ignore{"BASE*", "gamedata/textures/*"};
    CHECK(xr_mod::conflict_ignored("gamedata/configs/base.ltx", ignore));
    CHECK(xr_mod::conflict_ignored("gamedata/textures/a.dds", ignore));
    CHECK(!xr_mod::conflict_ignored("gamedata/configs/same.ltx", ignore));
    CHECK(xr_mod::conflict_details(layers, 0, "", base.string(), stop, {}, ignore).size() == 2);
    auto statuses = xr_mod::scan_conflicts(layers, "", base.string(), stop, {}, ignore);
    CHECK(statuses[1].wins == 2 && statuses[1].losses == 0);
    CHECK(xr_mod::conflict_details(layers, 2, "", base.string(), stop).empty());
    auto patches = xr_mod::scan_script_patches(layers, base.string(), stop);
    CHECK(patches.targets.count("ui_inventory.GUI") &&
          patches.targets["ui_inventory.GUI"] == (std::vector<size_t>{0, 1}));
    CHECK(patches.targets.count("utils_ui.sort_info") == 1);
    CHECK(patches.targets.count("loose_base.x") &&
          patches.targets["loose_base.x"].size() == 2);
    CHECK(patches.targets.count("ui_inventory.DBPatch") &&
          patches.targets["ui_inventory.DBPatch"] == (std::vector<size_t>{0, 1}));
    write(mods / "High/gamedata/scripts/base_patch.script",
          "packed_base.marker = patched\nui_inventory.BaseDBPatch = mod_patch\n");
    patches = xr_mod::scan_script_patches(layers, base.string(), stop);
    CHECK(patches.targets.count("packed_base.marker") &&
          patches.targets["packed_base.marker"] == (std::vector<size_t>{1}));
    CHECK(patches.base_providers["ui_inventory.BaseDBPatch"] ==
              (std::vector<std::string>{"anomaly - base_scripts.db0"}) &&
          patches.targets["ui_inventory.BaseDBPatch"] == (std::vector<size_t>{1}) &&
          patches.shared[1] == 4);
    CHECK(!patches.targets.count("ui_mcm.fake") && !patches.targets.count("zzz_other.f") &&
          !patches.targets.count("low_patch.self") && !patches.targets.count("ui_options.y") &&
          !patches.targets.count("utils_ui.not_loaded"));
    CHECK(patches.shared[0] == 3 && patches.shared[1] == 4 && patches.shared[2] == 0);
    // Cached per-mod script inventories give the same result after toggles and reorders.
    auto cache = std::make_shared<xr_mod::ConflictInventory>();
    CHECK(xr_mod::scan_script_patches(layers, base.string(), stop, cache).targets == patches.targets);
    CHECK(xr_mod::scan_script_patches(layers, base.string(), stop, cache).targets == patches.targets);
    auto changed = layers;
    changed[0].enabled = false;
    std::swap(changed[1], changed[2]);
    CHECK(xr_mod::scan_script_patches(changed, base.string(), stop, cache).targets ==
          xr_mod::scan_script_patches(changed, base.string(), stop).targets);
  }
  {
    auto files = root / "inspection";
    write(files / "readme.txt", "unique");
    write(files / "nested/hidden.script.mohidden", "hidden");
    write(files / ".git/config", "internal");
    write(files / ".native-state/entry", "internal");
    fs::create_directory_symlink(files / "nested", files / "link");
    auto entries = xr_mod::browse_mod_files(files.string(), cancel);
    CHECK(entries.size() == 4); // readme, nested, hidden file, link itself
    CHECK(xr_mod::set_mod_file_hidden(files.string(), "nested", true, error));
    CHECK(fs::exists(files / "nested.mohidden/hidden.script.mohidden"));
    CHECK(xr_mod::set_mod_file_hidden(files.string(), "nested.mohidden", false, error));
    write(files / "readme.txt.mohidden", "collision");
    CHECK(!xr_mod::set_mod_file_hidden(files.string(), "readme.txt", true, error));
    CHECK(read(files / "readme.txt") == "unique");
    CHECK(!xr_mod::set_mod_file_hidden(files.string(), "../inspection/readme.txt", true, error));
    CHECK(!xr_mod::set_mod_file_hidden(files.string(), "link/hidden.script.mohidden", false, error));
    CHECK(!xr_mod::rename_mod_file(files.string(), "readme.txt", "nested", error));
    CHECK(!xr_mod::rename_mod_file(files.string(), "readme.txt", "../outside", error));
    CHECK(xr_mod::rename_mod_file(files.string(), "readme.txt", "README-new.txt", error));
    CHECK(read(files / "README-new.txt") == "unique");
    CHECK(!xr_mod::trash_mod_file(files.string(), "README-new.txt", [&](const std::string& path) {
      CHECK(!fs::exists(files / "README-new.txt") && read(path) == "unique");
      return false; // Failed system Trash must restore the original.
    }, error));
    CHECK(read(files / "README-new.txt") == "unique");

    fs::create_directory_symlink(files, root / "linked-mod");
    CHECK(!xr_mod::browse_mod_files((root / "linked-mod").string(), cancel).empty());
    CHECK(!xr_mod::set_mod_file_hidden((root / "linked-mod").string(), "readme.txt", true, error));
  }
  {
    auto content = root / "content-types";
    write(content / "gamedata/textures/ui/icon.dds", "texture");
    write(content / "gamedata/textures/map.thm", "thumbnail");
    write(content / "gamedata/configs/ui/window.xml", "interface");
    write(content / "gamedata/configs/items.ltx", "configs");
    write(content / "gamedata/scripts/options_mcm.script", "mcm");
    write(content / "gamedata/meshes/actor.ogf", "mesh");
    write(content / "gamedata/meshes/actor.omf", "animation");
    write(content / "gamedata/sounds/test.ogg", "audio");
    write(content / "db/archive.db0", "packed");
    write(content / "fomod/ModuleConfig.xml", "internal metadata");
    write(content / "gamedata/scripts.mohidden/ignored.script", "hidden");
    write(content / "gamedata/.native-state/ignored.script", "internal");
    auto types = xr_mod::classify_mod_content(content.string(), cancel);
    CHECK(types.types == (std::set<std::string>{"Interface", "Textures", "Meshes", "Scripts", "Sounds", "MCM", "Configs", "Contains .db"}));
    auto packed = root / "packed-only";
    write(packed / "db/configs.db0", "archive");
    write(packed / "fomod/ModuleConfig.xml", "internal metadata");
    write(packed / "gamedata/scripts/hidden.script.mohidden", "hidden");
    auto cached = std::make_shared<xr_mod::ConflictInventory>();
    CHECK(xr_mod::classify_mod_content(packed.string(), cancel, cached).types == (std::set<std::string>{"Contains .db"}));
    CHECK(xr_mod::classify_mod_content(packed.string(), cancel, cached).types == (std::set<std::string>{"Contains .db"}));
  }
  fs::remove_all(root);
  if (!failures)
    std::cout << "Profile transactions, package containment, ZIP/7z, BAIN "
                 "mapping and loose conflicts passed\n";
  return failures ? 1 : 0;
}

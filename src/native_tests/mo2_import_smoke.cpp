#include "../xrCore/darwin/mo2_import.h"
#include "../xrCore/darwin/mod_overlay.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>
namespace fs = std::filesystem;
static int failures;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; ++failures; } } while (0)
static void write(const fs::path& p, const std::string& text) { fs::create_directories(p.parent_path()); std::ofstream(p) << text; }
static std::string contents(const fs::path& p) { std::ifstream input(p); return {std::istreambuf_iterator<char>(input), {}}; }
int main() {
    char pattern[] = "/tmp/mod-import-XXXXXX";
    const char* directory = mkdtemp(pattern); if (!directory) return 2;
    const fs::path root(directory), instance=root/"MO2", game=root/"Game";
    fs::create_directories(game);
    const std::string ini = "[General]\nselected_profile=@ByteArray(Default)\n[Settings]\nbase_directory=%BASE_DIR%/Data\nprofiles_directory=%BASE_DIR%/Profiles\nmod_directory=%BASE_DIR%/Packages\noverwrite_directory=%BASE_DIR%/Output\n";
    const std::string default_list = "\xef\xbb\xbf# imported\r\n+High\r\n-Disabled\r\n+Group_separator\r\n+Low\r\n";
    write(instance/"ModOrganizer.ini", ini);
    write(instance/"Data/Profiles/Default/modlist.txt", default_list);
    write(instance/"Data/Profiles/Other/modlist.txt", "+Low\n+High\n");
    fs::create_directories(instance/"Data/Profiles/Empty");
    write(instance/"Data/Profiles/ZValid/modlist.txt", "+High\n");
    write(instance/"Data/Packages/High/gamedata/configs/example.ltx", "high");
    write(instance/"Data/Packages/Low/gamedata/configs/example.ltx", "low");
    xr_mod::MO2Installation imported; xr_mod::ModList list; std::string error;
    CHECK(xr_mod::read_mo2_installation(instance.string(), imported, error));
    CHECK(imported.organizer_ini);
    CHECK(imported.selected_profile == "Default");
    CHECK(imported.profiles == std::vector<std::string>({"Default", "Other", "ZValid"}));
    CHECK(imported.profiles_directory == (instance/"Data/Profiles").string());
    CHECK(imported.overwrite_directory == (instance/"Data/Output").string());
    CHECK(xr_mod::read_mo2_modlist(imported, "", list, error));
    CHECK(list.entries.size() == 3);
    if(list.entries.size()==3) {
        CHECK(list.entries[0].name=="Low" && list.entries[0].priority==1 && list.entries[0].enabled);
        CHECK(list.entries[1].name=="Disabled" && !list.entries[1].enabled && list.entries[1].priority==0);
        CHECK(list.entries[2].name=="High" && list.entries[2].priority==2 && list.entries[2].enabled);
    }
    CHECK(xr_mod::read_mo2_modlist(imported, "Other", list, error));
    CHECK(list.entries.size()==2);
    if(list.entries.size()==2) {
        CHECK(list.entries[0].name=="High" && list.entries[0].priority==1);
        CHECK(list.entries[1].name=="Low" && list.entries[1].priority==2);
    }
    xr_mod::ModOverlay overlay;
    CHECK(overlay.load_mo2(instance.string(), "", game.string(), error));
    CHECK(contents(overlay.resolve((game/"gamedata/configs/example.ltx").string()))=="high");
    CHECK(overlay.load_mo2(instance.string(), "Other", game.string(), error));
    CHECK(overlay.profile()=="Other");
    CHECK(contents(overlay.resolve((game/"gamedata/configs/example.ltx").string()))=="low");
    CHECK(!xr_mod::read_mo2_modlist(imported, "Missing", list, error));
    CHECK(!xr_mod::read_mo2_modlist(imported, "../Other", list, error));
    write(instance/"Data/Profiles/Invalid/modlist.txt", "+../escape\n");
    CHECK(!xr_mod::read_mo2_modlist(imported, "Invalid", list, error));
    write(instance/"Data/Profiles/Invalid/modlist.txt", "+Missing\n");
    CHECK(!xr_mod::read_mo2_modlist(imported, "Invalid", list, error));
    CHECK(xr_mod::read_mo2_modlist(imported, "Invalid", list, error, false));
    CHECK(list.entries.size()==1 && list.entries[0].enabled && !list.entries[0].available);
    CHECK(!overlay.load_mo2(instance.string(), "Invalid", game.string(), error));
    CHECK(contents(instance/"ModOrganizer.ini")==ini);
    CHECK(contents(instance/"Data/Profiles/Default/modlist.txt")==default_list);
    const fs::path native = root/"Native";
    write(native/"profiles/Fresh/modlist.txt", "-High\n");
    fs::create_directories(native/"mods/High");
    fs::create_directories(native/"overwrite");
    fs::create_directories(native/"downloads");
    xr_mod::MO2Installation nativeImported;
    CHECK(xr_mod::read_mo2_installation(native.string(), nativeImported, error));
    CHECK(!nativeImported.organizer_ini && nativeImported.selected_profile.empty());
    CHECK(nativeImported.profiles == std::vector<std::string>{"Fresh"});
    CHECK(xr_mod::read_mo2_modlist(nativeImported, "Fresh", list, error));
    fs::remove_all(root);
    if (!failures) std::cout << "MO2 import and explicit profile override passed\n";
    return failures ? 1 : 0;
}

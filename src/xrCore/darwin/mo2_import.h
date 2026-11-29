#pragma once
#include "../modlist.h"
#include <string>
#include <vector>

namespace xr_mod {
struct MO2Installation {
    std::string instance;
    // True for an imported Mod Organizer instance. Native mod libraries use
    // the same directory/profile formats without requiring ModOrganizer.ini.
    bool organizer_ini = false;
    std::string selected_profile;
    std::string mods_directory;
    std::string profiles_directory;
    std::string overwrite_directory;
    // ModOrganizer.ini download_directory, or <instance>/downloads for a
    // native library.
    std::string download_directory;
    // gamePath translated from Wine's Z: drive; empty when absent or on another drive.
    std::string game_directory;
    std::vector<std::string> profiles;
};
bool read_mo2_installation(const std::string& instance, MO2Installation& result, std::string& error);
bool read_mo2_modlist(const MO2Installation& installation, const std::string& profile, ModList& result, std::string& error, bool validate_directories = true);
}

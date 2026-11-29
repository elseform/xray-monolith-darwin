#pragma once
#include "../../../xrCore/darwin/mo2_import.h"
#include <string>
#include <vector>
namespace xr_mod {
class ProfileDocument;
// Guards folder publication and the profile save together across cooperating launchers.
class ProfileMutationLock {
  int mods_ = -1, profile_ = -1;
  std::string path_;
public:
  explicit ProfileMutationLock(const ProfileDocument&, std::string& error);
  ~ProfileMutationLock();
  void release();
  ProfileMutationLock(const ProfileMutationLock&) = delete;
  ProfileMutationLock& operator=(const ProfileMutationLock&) = delete;
  bool owns(const ProfileDocument&) const;
};
struct ProfileRow {
  std::string name;
  bool enabled = false, separator = false, available = false;
};
// Lossless records in on-disk order. Opaque records never become runtime
// providers.
class ProfileDocument {
  struct Record {
    std::string bytes, ending, name;
    bool managed = false, separator = false;
  };
  std::vector<Record> records_;
  std::string original_, ini_, instance_, requested_, path_, newline_ = "\n",
                                                             bom_;
  MO2Installation installation_;
  std::string canonical_profile_, canonical_mods_;

public:
  bool open(const std::string &instance, const std::string &requested,
            std::string &error);
  std::vector<ProfileRow> rows() const;
  bool toggle(size_t row, std::string &error);
  bool move(size_t from, size_t to, std::string &error);
  // Original visual insertion boundary, 0..row count; retain source order.
  bool move_many(const std::vector<size_t>& from, size_t before, std::string& error);
  bool add_disabled(const std::string &name, std::string &error);
  // Immediate folder/profile transactions; caller holds the active mutation lock.
  bool create_separator(const std::string &title, size_t before,
                        const ProfileMutationLock&, std::string &error);
  bool install_symlink(const std::string &name, const std::string &target_path,
                       size_t before, bool enabled,
                       const ProfileMutationLock &guard, std::string &error);
  bool rename_mod(const std::string &name, const std::string &replacement,
                  const ProfileMutationLock&, std::string &error);
  // Removes a managed mod record (not a separator); other records stay intact.
  bool remove(size_t row, std::string &error);
  // Installed mod folders the profile omits, sorted for deterministic placement.
  std::vector<std::string> unlisted_mods() const;
  // Adds each unlisted folder disabled at the visual bottom; returns the count.
  size_t register_discovered(const std::vector<std::string> &names,
                             std::string &error);
  // Remove absent disabled mods only; require a clean locked profile and a complete directory scan.
  bool prune_missing_disabled(const ProfileMutationLock&, size_t& removed, std::string& error);
  std::string serialize() const;
  bool dirty() const { return serialize() != original_; }
  bool unchanged(std::string &error) const;
  bool save(std::string &error, const ProfileMutationLock* held = nullptr);
  const MO2Installation &installation() const { return installation_; }
  const std::string &path() const { return path_; }
  const std::string &requested() const { return requested_; }
};
// Publish a new empty profile, or an independent copy of a clean source profile.
// Uses the installation's configured profile directory; never changes selected_profile.
bool create_mo2_profile(const std::string& instance, const std::string& name,
                        const ProfileDocument* source, std::string& error);
// Read-only classification used by setup before the user commits a choice.
// A directory without ModOrganizer.ini is initializable when every existing
// standard entry is a usable directory.
bool inspect_mod_library(const std::string& instance, bool& needs_initialization,
                         std::string& profile, std::string& error);
// Adopt or initialize an explicitly selected mod library. Existing MO2
// instances keep their configured paths; native libraries use the standard
// downloads/mods/overwrite/profiles layout and never require ModOrganizer.ini.
// Returns the profile that should be selected, creating a blank one when none
// exists.
bool initialize_mod_library(const std::string& instance, std::string& profile,
                            std::string& error);
// Creates a minimal MO2 meta.ini when absent; existing files are never touched.
bool ensure_mod_metadata(const std::string &mod_directory, std::string &error);
// Sets [General] installationFile= in meta.ini, creating the file when absent.
bool set_mod_installation_file(const std::string &mod_directory, const std::string &filename,
                               std::string &error);
// Sets [General] version= in meta.ini, creating the file when absent.
// Rejects an empty value or a value containing a line break. Other keys stay.
bool set_mod_version(const std::string &mod_directory, const std::string &version,
                     std::string &error);
// Sets or removes [General] color= in meta.ini, creating the file when absent.
bool set_mod_meta_color(const std::string &mod_directory, const std::string &color_value,
                        std::string &error);
} // namespace xr_mod

#pragma once
#include "mod_install.h"
#include "mo2_profile_document.h"
namespace xr_mod {
// Compare only immediate folder names (case-insensitive); never inspect mod content.
std::vector<std::string> find_update_candidates(
    const std::string& proposed, const std::string& mods, std::atomic_bool& cancel);
// Complete byte-verified copy; throws without publishing on failure.
void copy_mod_tree_verified(const std::string& source, const std::string& destination,
                            std::atomic_bool& cancel, bool allow_links = false);
// Caller holds the mutation guard. Recovery is idempotent after interrupted swaps.
bool recover_mod_updates(ProfileDocument&, const ProfileMutationLock&, std::string& error);
bool has_previous_mod_version(const std::string& mods, const std::string& name);
bool restore_mod_version(const std::string& name, ProfileDocument&, const ProfileMutationLock&,
                         std::atomic_bool& cancel, std::string& error);
// Copy the payload and register the duplicate disabled directly below its source.
bool duplicate_mod(const std::string& source_name, const std::string& name,
                   ProfileDocument&, const ProfileMutationLock&,
                   std::atomic_bool& cancel, std::string& error);
enum class ModUpdateMode { Replace, Merge };
// Retains one verified complete previous version until publication succeeds.
bool replace_mod(PackageStage&, const std::map<std::string, std::string>& mapping,
                 const std::string& name, ProfileDocument&, const ProfileMutationLock&,
                 std::atomic_bool& cancel, std::string& error,
                 const std::string& version = {}, const std::string& source = {},
                 ModUpdateMode mode = ModUpdateMode::Replace);
} // namespace xr_mod

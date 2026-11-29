#pragma once
#include "mod_install.h"
#include <cstdint>
#include <set>
#include <string>
#include <vector>

// Persisted mod-list listings. The game-start launch index is a separate walk.
namespace xr_scan_cache {
struct Installation {
    std::string mods, overwrite, game;
};
struct Replay {
    bool persistCursor = false;
    uint64_t eventId = 0;
};

void clear_installation(const Installation& installation);
void drop_listing(const Installation& installation, xr_mod::ConflictInventory& inventory,
                  const std::string& path, bool asMod);
// Replays file events once. A missing cursor, purged history, or a dropped
// event buffer removes every stored listing. Symlink targets are not watched.
Replay reconcile(const Installation& installation);
void load_listings(const Installation& installation, xr_mod::ConflictInventory& inventory,
                   const std::vector<std::string>& enabledMods);
void store_listings(const Installation& installation, xr_mod::ConflictInventory& inventory,
                    const std::set<std::string>& hadLayers, const std::set<std::string>& hadScripts);
void store_cursor(const Installation& installation, uint64_t eventId);
}

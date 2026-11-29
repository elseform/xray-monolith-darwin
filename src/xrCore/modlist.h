#pragma once
#include <string>
#include <vector>

namespace xr_mod {
struct ModListEntry {
    std::string name;
    std::string directory;
    bool enabled = false;
    bool available = false;
    unsigned priority = 0; // One-based MO2 priority (higher overrides lower); zero when disabled.
};
struct ModList {
    std::vector<ModListEntry> entries; // Ordered top-to-bottom like MO2 (lowest priority first).
};
}

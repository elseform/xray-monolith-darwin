#pragma once

#include <string>
#include "../xr_startup_result.h"

// Returns false when selection is cancelled or the installation cannot be used.
// Loose executables and explicit -fsltx launches keep their existing behavior.
bool xr_prepare_bundle_launch(int& argc, char**& argv);
xr_startup::Result xr_prepare_bundle_launch_result(int& argc, char**& argv, bool choose = false);

namespace xr_bundle_launch
{
using Picker = std::string (*)(const std::string& previous_path);

// The bundle entry point supplies its stable preference domain and setup window.
// Tests supply a private domain and a picker to check startup without user input.
xr_startup::Result prepare_result(int& argc, char**& argv, const char* preference_domain,
    Picker picker, const char* manifest_path = nullptr, bool choose = false);
bool prepare(int& argc, char**& argv, const char* preference_domain, Picker picker, const char* manifest_path = nullptr);
}

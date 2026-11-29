#pragma once

#include "../../../xrCore/darwin/mod_runtime.h"

// Call before Core._initialize. Selects fsgame.ltx when that file is in the
// working directory and, in that case, requires --output-mod.
bool editor_prepare_filesystem(int argc, char** argv, const char*& fs_name, std::string& error);

// Call after Core._initialize, before the editor UI. Appends editor aliases
// that fsgame.ltx does not define.
void editor_append_output_aliases();

bool editor_save_and_quit();

// When an output mod is active, rewrite an editor-owned path onto that mod
// and create its parent. Game-content reads stay on the logical path.
void editor_map_write_path(char* path, size_t capacity);

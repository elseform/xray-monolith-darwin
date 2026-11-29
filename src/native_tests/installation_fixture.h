#pragma once
#include <filesystem>
#include <fstream>

// Small, disposable Anomaly-shaped installation; no real game content or user state.
inline void installation_fixture(const std::filesystem::path& base)
{
    std::filesystem::create_directories(base / "gamedata");
    std::filesystem::create_directories(base / "db/configs");
    std::filesystem::create_directories(base / "db/mods");
    std::ofstream(base / "fsgame.ltx") <<
        "$app_data_root$ = true | false | $fs_root$ | appdata/\n"
        "$arch_dir$ = false | false | $fs_root$ | db/\n"
        "$arch_dir_resource$ = false | false | $arch_dir$ | mods/\n"
        "$game_data$ = true | true | $fs_root$ | gamedata/\n";
    for (const char* file : {"db/files.db0", "db/shaders.db0", "db/configs/configs.db0", "db/configs/scripts.db0"})
        std::ofstream(base / file) << "base-fixture";
    std::ofstream(base / "db/mods/00_modded_exes_gamedata.db0") << "engine-db-fixture";
}
inline void installation_manifest_fixture(const std::filesystem::path& path)
{
    std::filesystem::create_directories(path.parent_path() / "EngineDB");
    std::ofstream(path.parent_path() / "EngineDB/00_modded_exes_gamedata.db0") << "engine-db-fixture";
    std::ofstream(path) << R"({"engine_db":{"volumes":{"00_modded_exes_gamedata.db0":"c8a7b94e2f26295e6483be8dd803b5a76936d6a471c7075443e5369c7f69fb4d"}}})";
}
